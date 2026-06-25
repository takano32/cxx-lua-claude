// interpreter.hpp — tree-walking evaluator.
#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "lua/ast.hpp"
#include "lua/value.hpp"

namespace lua {

// A lexical scope.  Variables are boxed in shared_ptr<Value> cells so that
// closures capturing a variable share (and can mutate) the same storage.
struct Environment {
    std::shared_ptr<Environment> parent;
    std::unordered_map<std::string, std::shared_ptr<Value>> vars;

    explicit Environment(std::shared_ptr<Environment> p = nullptr)
        : parent(std::move(p)) {}

    void define(const std::string& name, const Value& v) {
        vars[name] = std::make_shared<Value>(v);
    }
    // Find the cell for `name` walking the scope chain; null if unbound.
    std::shared_ptr<Value> resolve(const std::string& name) {
        for (Environment* e = this; e; e = e->parent.get()) {
            auto it = e->vars.find(name);
            if (it != e->vars.end()) return it->second;
        }
        return nullptr;
    }
};
using EnvPtr = std::shared_ptr<Environment>;

// A Lua function value: shares the body block + parameter info and captures
// the defining environment.  Self-contained so it outlives the AST node.
struct Closure {
    std::shared_ptr<Block> body;
    std::vector<std::string> params;
    bool is_vararg = false;
    std::string name;
    std::string chunk_name;  // short source id for error locations
    EnvPtr env;
};

// Compute Lua's "short source" id (luaO_chunkid): file names ("@path") longer
// than LUA_IDSIZE are shown as "...<tail>"; "=name" is literal; anything else
// is wrapped as [string "..."].  Used in error-message locations.
std::string short_source(const std::string& source);

// A Lua error carried as a C++ exception (caught by pcall and the top level).
struct LuaError {
    Value value;
};

struct Coroutine;  // defined in lib_coroutine.cpp (stackful, via ucontext)

// Control-flow signal returned from statement execution.
struct Signal {
    enum class Kind { Normal, Break, Return, Goto, TailCall } kind = Kind::Normal;
    std::vector<Value> ret;     // Return values, or TailCall arguments
    std::string label;          // Goto target, or TailCall callee descriptor
    Value tail_fn;              // TailCall: the function to call
    static Signal normal() { return {}; }
};

struct Interpreter {
    TableRef globals;          // _G
    TableRef string_metatable; // metatable shared by all string values
    std::string chunk_name;
    int current_line = 0;
    int call_depth = 0;
    std::vector<std::shared_ptr<Block>> retained_chunks;  // keep loaded ASTs alive

    // One entry per active call; used to reconstruct error locations.
    struct CallFrame {
        bool is_c;
        int call_line;            // line in the caller where this was invoked
        const std::string* cname; // the callable's (qualified) name
    };
    std::vector<CallFrame> frames_;

    // The registered name of the C function currently executing (e.g.
    // "math.fmod"), used to format argument errors; empty if none.
    const std::string& current_cfunc_name() const;

    // ---- coroutine support ------------------------------------------------
    // The per-activation execution state, swapped on each coroutine switch so
    // that suspended coroutines keep their own call stacks intact.
    struct ExecState {
        std::vector<CallFrame> frames;
        std::vector<std::vector<Value>> varargs;
        int call_depth = 0;
        int current_line = 0;
    };
    ExecState save_exec();          // move execution state out of the interpreter
    void restore_exec(ExecState s); // move execution state back in

    Coroutine* current_coro = nullptr;  // null while the main coroutine runs

    Interpreter();

    // Run a parsed chunk as the main program.
    void run(std::shared_ptr<Block> chunk, const std::string& name,
             std::vector<Value> args = {});

    // Call a value with arguments, returning all results.  `desc` is an
    // already-formatted name suffix like " (global 'f')" used in error text.
    std::vector<Value> call(const Value& fn, std::vector<Value> args,
                            const std::string& desc = "");

    // ---- value services used by libraries ---------------------------------
    Value index(const Value& obj, const Value& key, const std::string& desc = "");
    void set_index(const Value& obj, const Value& key, const Value& val,
                   const std::string& desc = "");
    std::string tostring(const Value& v);
    bool to_number(const Value& v, Value& out);   // coerce (incl. strings)
    bool to_integer(const Value& v, std::int64_t& out);
    std::string type_name(const Value& v) { return v.type_name(); }
    TableRef get_metatable(const Value& v);
    Value get_metamethod(const Value& v, const char* event);

    [[noreturn]] void raise(const std::string& msg);
    [[noreturn]] void raise_value(Value v);
    [[noreturn]] void type_error(const Value& v, const char* op);
    // luaL_error-style: prefix the message with the source location of the
    // Lua code `level` frames above the running C function (empty if that
    // frame is itself a C function, as when called directly through pcall).
    [[noreturn]] void raise_lib(const std::string& msg);
    std::string lib_where(int level = 1);

    // Helper to register a builtin function into a table.
    void set_global(const std::string& name, const Value& v);
    Value make_function(const std::string& name, CFunctionFn fn);
    TableRef new_table() { return std::make_shared<Table>(); }

    // compile a source string into a callable chunk (for load/dofile).
    Value compile(const std::string& source, const std::string& name);

private:
    // statements.  exec_block takes env by reference: a `local` declaration
    // threads in a fresh child scope so that its name is only visible to
    // subsequent statements (and closures created earlier capture the prior
    // binding), matching Lua's lexical scoping.
    Signal exec_block(const Block& block, EnvPtr& env);
    Signal exec_stat(const Stat* s, EnvPtr& env);
    Signal exec_numeric_for(const NumericForStat* s, EnvPtr env);
    Signal exec_generic_for(const GenericForStat* s, EnvPtr env);

    // expressions
    Value eval(const Expr* e, EnvPtr& env);
    std::vector<Value> eval_multi(const Expr* e, EnvPtr& env);
    void eval_expr_list(const std::vector<ExprPtr>& exprs, EnvPtr& env,
                        std::vector<Value>& out);
    Value eval_binary(const BinaryExpr* e, EnvPtr& env);
    Value eval_unary(const UnaryExpr* e, EnvPtr& env);
    Value eval_table(const TableExpr* e, EnvPtr& env);
    Value make_closure(const FunctionExpr* fe, EnvPtr env);
    void assign_to(const Expr* target, const Value& v, EnvPtr& env);
    std::string describe_expr(const Expr* e, Environment* env);

    // operators
    Value arith(BinOp op, const Value& a, const Value& b, const Expr* where);
    Value do_concat(const Value& a, const Value& b);
    bool value_equals(const Value& a, const Value& b);
    bool value_less(const Value& a, const Value& b, bool or_equal);
    Value do_len(const Value& a);

    // varargs storage per closure activation lives in the environment under a
    // special key; we keep a stack instead for cleanliness.
    std::vector<std::vector<Value>> vararg_stack_;
};

}  // namespace lua
