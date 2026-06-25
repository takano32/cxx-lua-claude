// interpreter.cpp — tree-walking evaluator implementation.
#include "lua/interpreter.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "lua/lexer.hpp"
#include "lua/numparse.hpp"
#include "lua/parser.hpp"

namespace lua {

namespace {

// Maximum nested (non-tail) call depth before a graceful "stack overflow"
// error.  The interpreter runs on a thread with a large stack (see main.cpp)
// so this can be high enough to match real Lua's deep-recursion tolerance;
// tail calls are optimized and do not count toward this limit.
constexpr int kMaxCallDepth = 220000;

std::int64_t iadd(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) +
                                     static_cast<std::uint64_t>(b));
}
std::int64_t isub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) -
                                     static_cast<std::uint64_t>(b));
}
std::int64_t imul(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) *
                                     static_cast<std::uint64_t>(b));
}

std::int64_t ifloordiv(std::int64_t a, std::int64_t b, bool& div_zero) {
    div_zero = false;
    if (b == 0) {
        div_zero = true;
        return 0;
    }
    if (a == INT64_MIN && b == -1) return INT64_MIN;  // wrap
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

std::int64_t imod(std::int64_t a, std::int64_t b, bool& div_zero) {
    div_zero = false;
    if (b == 0) {
        div_zero = true;
        return 0;
    }
    if (a == INT64_MIN && b == -1) return 0;
    std::int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}

double fmod_lua(double a, double b) {
    double m = std::fmod(a, b);
    if (m != 0.0 && ((m < 0) != (b < 0))) m += b;
    return m;
}

std::int64_t shift_left(std::int64_t a, std::int64_t n) {
    if (n <= -64 || n >= 64) return 0;
    if (n >= 0)
        return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) << n);
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) >> (-n));
}

const char* arith_event(BinOp op) {
    switch (op) {
        case BinOp::Add: return "__add";
        case BinOp::Sub: return "__sub";
        case BinOp::Mul: return "__mul";
        case BinOp::Div: return "__div";
        case BinOp::Mod: return "__mod";
        case BinOp::Pow: return "__pow";
        case BinOp::IDiv: return "__idiv";
        case BinOp::BAnd: return "__band";
        case BinOp::BOr: return "__bor";
        case BinOp::BXor: return "__bxor";
        case BinOp::Shl: return "__shl";
        case BinOp::Shr: return "__shr";
        default: return "";
    }
}

bool is_bitwise(BinOp op) {
    switch (op) {
        case BinOp::BAnd:
        case BinOp::BOr:
        case BinOp::BXor:
        case BinOp::Shl:
        case BinOp::Shr:
            return true;
        default:
            return false;
    }
}

Value first_or_nil(std::vector<Value>&& v) {
    return v.empty() ? Value::nil() : std::move(v[0]);
}

// ---- exact integer/float ordering (mirrors Lua's lvm.c) -------------------
constexpr double kTwoPow63 = 9223372036854775808.0;  // 2^63

// Can integer i be converted to double without loss? (|i| <= 2^53)
bool int_fits_float(std::int64_t i) {
    return i >= -9007199254740992LL && i <= 9007199254740992LL;
}
bool flt_floor_to_int(double f, std::int64_t& out) {
    double fl = std::floor(f);
    if (fl >= -kTwoPow63 && fl < kTwoPow63) {
        out = static_cast<std::int64_t>(fl);
        return true;
    }
    return false;
}
bool flt_ceil_to_int(double f, std::int64_t& out) {
    double fl = std::ceil(f);
    if (fl >= -kTwoPow63 && fl < kTwoPow63) {
        out = static_cast<std::int64_t>(fl);
        return true;
    }
    return false;
}
bool lt_int_float(std::int64_t i, double f) {
    if (int_fits_float(i)) return static_cast<double>(i) < f;
    std::int64_t fi;
    if (flt_ceil_to_int(f, fi)) return i < fi;  // i < f  <=>  i < ceil(f)
    return f > 0;  // f is beyond all integers
}
bool le_int_float(std::int64_t i, double f) {
    if (int_fits_float(i)) return static_cast<double>(i) <= f;
    std::int64_t fi;
    if (flt_floor_to_int(f, fi)) return i <= fi;
    return f > 0;
}
bool lt_float_int(double f, std::int64_t i) {
    if (int_fits_float(i)) return f < static_cast<double>(i);
    std::int64_t fi;
    if (flt_floor_to_int(f, fi)) return fi < i;
    return f < 0;
}
bool le_float_int(double f, std::int64_t i) {
    if (int_fits_float(i)) return f <= static_cast<double>(i);
    std::int64_t fi;
    if (flt_ceil_to_int(f, fi)) return fi <= i;
    return f < 0;
}

}  // namespace

std::string short_source(const std::string& source) {
    constexpr std::size_t IDSIZE = 60;
    if (source.empty()) return source;
    char marker = source[0];
    if (marker == '=') {  // literal: use verbatim, truncated
        std::string s = source.substr(1);
        if (s.size() > IDSIZE - 1) s = s.substr(0, IDSIZE - 1);
        return s;
    }
    if (marker == '@') {  // file name: keep the tail, prefixed with "..."
        std::string s = source.substr(1);
        if (s.size() <= IDSIZE - 1) return s;
        return "..." + s.substr(s.size() - (IDSIZE - 4));
    }
    // Generic string source: [string "first line"] with truncation.
    std::size_t nl = source.find('\n');
    std::string first = (nl == std::string::npos) ? source : source.substr(0, nl);
    std::size_t avail = IDSIZE - 9 /*[string "*/ - 3 /*...*/ - 2 /*"]*/ - 1;
    bool truncated = (nl != std::string::npos) || first.size() > avail;
    if (first.size() > avail) first = first.substr(0, avail);
    return "[string \"" + first + (truncated ? "...\"]" : "\"]");
}

Interpreter::Interpreter() {
    globals = std::make_shared<Table>();
    string_metatable = nullptr;
}

// --- error helpers ----------------------------------------------------------
void Interpreter::raise(const std::string& msg) {
    std::string full =
        chunk_name + ":" + std::to_string(current_line) + ": " + msg;
    throw LuaError{Value::str(full)};
}
void Interpreter::raise_value(Value v) { throw LuaError{std::move(v)}; }
void Interpreter::type_error(const Value& v, const char* op) {
    raise(std::string("attempt to ") + op + " a " + v.type_name() + " value");
}

std::string Interpreter::lib_where(int level) {
    // frames_.back() is the running C function.  Report the location of the
    // frame `level` activations above it, using the call line recorded by the
    // frame it invoked.  Only Lua frames carry a source location.
    int n = static_cast<int>(frames_.size());
    int target = n - 1 - level;
    if (target < 0 || target + 1 >= n) return "";
    if (frames_[target].is_c) return "";
    return chunk_name + ":" + std::to_string(frames_[target + 1].call_line) +
           ": ";
}

void Interpreter::raise_lib(const std::string& msg) {
    throw LuaError{Value::str(lib_where(1) + msg)};
}

const std::string& Interpreter::current_cfunc_name() const {
    static const std::string empty;
    if (!frames_.empty() && frames_.back().is_c && frames_.back().cname)
        return *frames_.back().cname;
    return empty;
}

Interpreter::ExecState Interpreter::save_exec() {
    ExecState s;
    s.frames = std::move(frames_);
    s.varargs = std::move(vararg_stack_);
    s.call_depth = call_depth;
    s.current_line = current_line;
    frames_.clear();
    vararg_stack_.clear();
    return s;
}

void Interpreter::restore_exec(ExecState s) {
    frames_ = std::move(s.frames);
    vararg_stack_ = std::move(s.varargs);
    call_depth = s.call_depth;
    current_line = s.current_line;
}

// --- metatables -------------------------------------------------------------
TableRef Interpreter::get_metatable(const Value& v) {
    if (v.is_table()) return v.as_table()->metatable;
    if (v.is_string()) return string_metatable;
    return nullptr;
}

Value Interpreter::get_metamethod(const Value& v, const char* event) {
    TableRef mt = get_metatable(v);
    if (!mt) return Value::nil();
    return mt->get(Value::str(std::string(event)));
}

// --- number / string coercion ----------------------------------------------
bool Interpreter::to_number(const Value& v, Value& out) {
    if (v.is_number()) {
        out = v;
        return true;
    }
    if (v.is_string()) return str_to_number(v.as_string(), out);
    return false;
}

bool Interpreter::to_integer(const Value& v, std::int64_t& out) {
    if (v.is_integer()) {
        out = v.as_integer();
        return true;
    }
    if (v.is_float()) {
        double d = v.as_float();
        double fl = std::floor(d);
        if (fl == d && d >= -9.2233720368547758e18 &&
            d < 9.2233720368547758e18) {
            out = static_cast<std::int64_t>(d);
            return true;
        }
        return false;
    }
    if (v.is_string()) {
        Value n;
        if (str_to_number(v.as_string(), n)) return to_integer(n, out);
    }
    return false;
}

// --- tostring ---------------------------------------------------------------
static std::string num_to_string(const Value& v) {
    if (v.is_integer()) return std::to_string(v.as_integer());
    // Match Lua 5.5 (luaconf.h): format with LUA_NUMBER_FMT "%.15g"; if it does
    // not read back to the same double, fall back to LUA_NUMBER_FMT_N "%.17g".
    double d = v.as_float();
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.15g", d);
    if (std::strtod(buf, nullptr) != d)
        std::snprintf(buf, sizeof(buf), "%.17g", d);
    std::string s = buf;
    if (s.find_first_of(".eEni") == std::string::npos) s += ".0";
    return s;
}

static std::string ptr_string(const char* kind, const void* p) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s: %p", kind, p);
    return buf;
}

std::string Interpreter::tostring(const Value& v) {
    Value mm = get_metamethod(v, "__tostring");
    if (!mm.is_nil()) {
        std::vector<Value> r = call(mm, {v});
        Value res = r.empty() ? Value::nil() : r[0];
        if (!res.is_string()) raise("'__tostring' must return a string");
        return res.as_string();
    }
    switch (v.type()) {
        case Type::Nil: return "nil";
        case Type::Boolean: return v.as_boolean() ? "true" : "false";
        case Type::Integer:
        case Type::Float: return num_to_string(v);
        case Type::String: return v.as_string();
        case Type::Table: {
            TableRef mt = v.as_table()->metatable;
            if (mt) {
                Value name = mt->get(Value::str(std::string("__name")));
                if (name.is_string())
                    return ptr_string(name.as_string().c_str(),
                                      v.as_table().get());
            }
            return ptr_string("table", v.as_table().get());
        }
        case Type::Function:
            return ptr_string("function", v.as_callable().get());
        case Type::Thread:
            return ptr_string("thread", v.as_coroutine().get());
    }
    return "?";
}

// --- indexing ---------------------------------------------------------------
Value Interpreter::index(const Value& obj, const Value& key,
                         const std::string& desc) {
    Value cur = obj;
    for (int loop = 0; loop < 2000; ++loop) {
        if (cur.is_table()) {
            Value raw = cur.as_table()->get(key);
            if (!raw.is_nil()) return raw;
            TableRef mt = cur.as_table()->metatable;
            if (!mt) return Value::nil();
            Value h = mt->get(Value::str(std::string("__index")));
            if (h.is_nil()) return Value::nil();
            if (h.is_function())
                return first_or_nil(call(h, {cur, key}));
            cur = h;
        } else {
            Value h = get_metamethod(cur, "__index");
            if (h.is_nil())
                raise(std::string("attempt to index a ") + cur.type_name() +
                      " value" + desc);
            if (h.is_function())
                return first_or_nil(call(h, {cur, key}));
            cur = h;
        }
    }
    raise("'__index' chain too long; possible loop");
}

void Interpreter::set_index(const Value& obj, const Value& key,
                            const Value& val, const std::string& desc) {
    Value cur = obj;
    for (int loop = 0; loop < 2000; ++loop) {
        if (cur.is_table()) {
            Table* t = cur.as_table().get();
            Value raw = t->get(key);
            if (!raw.is_nil()) {
                t->set(key, val);
                return;
            }
            TableRef mt = t->metatable;
            Value h = mt ? mt->get(Value::str(std::string("__newindex")))
                         : Value::nil();
            if (h.is_nil()) {
                if (key.is_nil()) raise("table index is nil");
                if (key.is_float() && std::isnan(key.as_float()))
                    raise("table index is NaN");
                t->set(key, val);
                return;
            }
            if (h.is_function()) {
                call(h, {cur, key, val});
                return;
            }
            cur = h;
        } else {
            Value h = get_metamethod(cur, "__newindex");
            if (h.is_nil())
                raise(std::string("attempt to index a ") + cur.type_name() +
                      " value" + desc);
            if (h.is_function()) {
                call(h, {cur, key, val});
                return;
            }
            cur = h;
        }
    }
    raise("'__newindex' chain too long; possible loop");
}

// Build a Lua-style name suffix like " (local 'x')" / " (global 'x')" /
// " (field 'x')" describing how an expression was referenced, for error text.
std::string Interpreter::describe_expr(const Expr* e, Environment* env) {
    if (!e) return "";
    if (e->kind == Expr::Kind::Name) {
        const auto* ne = static_cast<const NameExpr*>(e);
        bool local = env && env->resolve(ne->name) != nullptr;
        return " (" + std::string(local ? "local" : "global") + " '" +
               ne->name + "')";
    }
    if (e->kind == Expr::Kind::Index) {
        const auto* ie = static_cast<const IndexExpr*>(e);
        if (ie->key && ie->key->kind == Expr::Kind::Str)
            return " (field '" +
                   static_cast<const StrExpr*>(ie->key.get())->value + "')";
    }
    return "";
}

// --- arithmetic -------------------------------------------------------------
Value Interpreter::arith(BinOp op, const Value& a, const Value& b,
                         const Expr*) {
    if (is_bitwise(op)) {
        // Bitwise operators do NOT coerce strings (unlike arithmetic); only a
        // number with an exact integer value is accepted.
        auto num_to_int = [&](const Value& v, std::int64_t& out) -> int {
            if (v.is_integer()) {
                out = v.as_integer();
                return 1;
            }
            if (v.is_float()) return to_integer(v, out) ? 1 : 0;
            return -1;  // not a number at all
        };
        std::int64_t ia, ib;
        int ra = num_to_int(a, ia), rb = num_to_int(b, ib);
        if (ra == 1 && rb == 1) {
            switch (op) {
                case BinOp::BAnd: return Value::integer(ia & ib);
                case BinOp::BOr: return Value::integer(ia | ib);
                case BinOp::BXor: return Value::integer(ia ^ ib);
                case BinOp::Shl: return Value::integer(shift_left(ia, ib));
                case BinOp::Shr: return Value::integer(shift_left(ia, -ib));
                default: break;
            }
        }
        Value mm = get_metamethod(a, arith_event(op));
        if (mm.is_nil()) mm = get_metamethod(b, arith_event(op));
        if (!mm.is_nil()) return first_or_nil(call(mm, {a, b}));
        if (ra == 0 || rb == 0)
            raise("number has no integer representation");
        const Value& bad = (ra == -1) ? a : b;
        raise(std::string("attempt to perform bitwise operation on a ") +
              bad.type_name() + " value");
    }

    Value na, nb;
    bool an = to_number(a, na), bn = to_number(b, nb);
    if (an && bn) {
        bool both_int = na.is_integer() && nb.is_integer();
        switch (op) {
            case BinOp::Add:
                if (both_int)
                    return Value::integer(iadd(na.as_integer(), nb.as_integer()));
                return Value::number(na.to_number_double() + nb.to_number_double());
            case BinOp::Sub:
                if (both_int)
                    return Value::integer(isub(na.as_integer(), nb.as_integer()));
                return Value::number(na.to_number_double() - nb.to_number_double());
            case BinOp::Mul:
                if (both_int)
                    return Value::integer(imul(na.as_integer(), nb.as_integer()));
                return Value::number(na.to_number_double() * nb.to_number_double());
            case BinOp::Div:
                return Value::number(na.to_number_double() / nb.to_number_double());
            case BinOp::Pow:
                return Value::number(
                    std::pow(na.to_number_double(), nb.to_number_double()));
            case BinOp::IDiv:
                if (both_int) {
                    bool dz;
                    std::int64_t q = ifloordiv(na.as_integer(), nb.as_integer(), dz);
                    if (dz) raise("attempt to perform 'n//0'");
                    return Value::integer(q);
                }
                return Value::number(
                    std::floor(na.to_number_double() / nb.to_number_double()));
            case BinOp::Mod:
                if (both_int) {
                    bool dz;
                    std::int64_t r = imod(na.as_integer(), nb.as_integer(), dz);
                    if (dz) raise("attempt to perform 'n%%0'");
                    return Value::integer(r);
                }
                return Value::number(
                    fmod_lua(na.to_number_double(), nb.to_number_double()));
            default:
                break;
        }
    }
    // metamethod fallback
    Value mm = get_metamethod(a, arith_event(op));
    if (mm.is_nil()) mm = get_metamethod(b, arith_event(op));
    if (!mm.is_nil()) return first_or_nil(call(mm, {a, b}));
    const Value& bad = an ? b : a;
    raise(std::string("attempt to perform arithmetic on a ") +
          bad.type_name() + " value");
}

// --- concat -----------------------------------------------------------------
static bool concatable(const Value& v) {
    return v.is_string() || v.is_number();
}

Value Interpreter::do_concat(const Value& a, const Value& b) {
    if (concatable(a) && concatable(b)) {
        std::string sa = a.is_string() ? a.as_string() : num_to_string(a);
        std::string sb = b.is_string() ? b.as_string() : num_to_string(b);
        return Value::str(sa + sb);
    }
    Value mm = get_metamethod(a, "__concat");
    if (mm.is_nil()) mm = get_metamethod(b, "__concat");
    if (!mm.is_nil()) return first_or_nil(call(mm, {a, b}));
    const Value& bad = concatable(a) ? b : a;
    raise(std::string("attempt to concatenate a ") + bad.type_name() + " value");
}

// --- comparisons ------------------------------------------------------------
bool Interpreter::value_equals(const Value& a, const Value& b) {
    if (a.raw_equals(b)) return true;
    // __eq only when both are tables (and not primitively equal).
    if (a.is_table() && b.is_table()) {
        Value mm = get_metamethod(a, "__eq");
        if (mm.is_nil()) mm = get_metamethod(b, "__eq");
        if (!mm.is_nil())
            return first_or_nil(call(mm, {a, b})).truthy();
    }
    return false;
}

bool Interpreter::value_less(const Value& a, const Value& b, bool or_equal) {
    if (a.is_number() && b.is_number()) {
        bool ai = a.is_integer(), bi = b.is_integer();
        if (ai && bi)
            return or_equal ? a.as_integer() <= b.as_integer()
                            : a.as_integer() < b.as_integer();
        if (!ai && !bi) {
            double x = a.as_float(), y = b.as_float();
            return or_equal ? x <= y : x < y;
        }
        // Mixed int/float: compare exactly (no precision loss).
        if (ai)
            return or_equal ? le_int_float(a.as_integer(), b.as_float())
                            : lt_int_float(a.as_integer(), b.as_float());
        return or_equal ? le_float_int(a.as_float(), b.as_integer())
                        : lt_float_int(a.as_float(), b.as_integer());
    }
    if (a.is_string() && b.is_string()) {
        int c = a.as_string().compare(b.as_string());
        return or_equal ? c <= 0 : c < 0;
    }
    const char* event = or_equal ? "__le" : "__lt";
    Value mm = get_metamethod(a, event);
    if (mm.is_nil()) mm = get_metamethod(b, event);
    if (!mm.is_nil()) return first_or_nil(call(mm, {a, b})).truthy();
    // error
    std::string ta = a.type_name(), tb = b.type_name();
    if (ta == tb)
        raise("attempt to compare two " + ta + " values");
    raise("attempt to compare " + ta + " with " + tb);
}

// --- length -----------------------------------------------------------------
Value Interpreter::do_len(const Value& a) {
    if (a.is_string())
        return Value::integer(static_cast<std::int64_t>(a.as_string().size()));
    Value mm = get_metamethod(a, "__len");
    if (!mm.is_nil()) return first_or_nil(call(mm, {a}));
    if (a.is_table())
        return Value::integer(a.as_table()->length());
    type_error(a, "get length of");
}

// --- expression evaluation --------------------------------------------------
Value Interpreter::make_closure(const FunctionExpr* fe, EnvPtr env) {
    auto clos = std::make_shared<Closure>();
    clos->body = fe->body;
    clos->params = fe->params;
    clos->is_vararg = fe->is_vararg;
    clos->name = fe->name;
    clos->chunk_name = chunk_name;  // inherit the enclosing chunk's id
    clos->env = std::move(env);
    auto callable = std::make_shared<Callable>();
    callable->closure = clos;
    callable->name = fe->name;
    return Value::func(callable);
}

Value Interpreter::eval(const Expr* e, EnvPtr& env) {
    current_line = e->line;
    switch (e->kind) {
        case Expr::Kind::Nil: return Value::nil();
        case Expr::Kind::True: return Value::boolean(true);
        case Expr::Kind::False: return Value::boolean(false);
        case Expr::Kind::Int:
            return Value::integer(static_cast<const IntExpr*>(e)->value);
        case Expr::Kind::Float:
            return Value::number(static_cast<const FloatExpr*>(e)->value);
        case Expr::Kind::Str:
            return Value::str(static_cast<const StrExpr*>(e)->value);
        case Expr::Kind::Name: {
            const auto* ne = static_cast<const NameExpr*>(e);
            std::shared_ptr<Value> cell = env->resolve(ne->name);
            if (cell) return *cell;
            return index(Value::table(globals), Value::str(ne->name));
        }
        case Expr::Kind::Index: {
            const auto* ie = static_cast<const IndexExpr*>(e);
            Value obj = eval(ie->object.get(), env);
            Value key = eval(ie->key.get(), env);
            current_line = e->line;
            return index(obj, key, describe_expr(ie->object.get(), env.get()));
        }
        case Expr::Kind::Paren:
            return eval(static_cast<const ParenExpr*>(e)->inner.get(), env);
        case Expr::Kind::Function:
            return make_closure(static_cast<const FunctionExpr*>(e), env);
        case Expr::Kind::Table:
            return eval_table(static_cast<const TableExpr*>(e), env);
        case Expr::Kind::Binary:
            return eval_binary(static_cast<const BinaryExpr*>(e), env);
        case Expr::Kind::Unary:
            return eval_unary(static_cast<const UnaryExpr*>(e), env);
        case Expr::Kind::Call:
        case Expr::Kind::MethodCall:
        case Expr::Kind::Vararg:
            return first_or_nil(eval_multi(e, env));
    }
    return Value::nil();
}

std::vector<Value> Interpreter::eval_multi(const Expr* e, EnvPtr& env) {
    switch (e->kind) {
        case Expr::Kind::Vararg:
            if (vararg_stack_.empty()) return {};
            return vararg_stack_.back();
        case Expr::Kind::Call: {
            const auto* ce = static_cast<const CallExpr*>(e);
            Value fn = eval(ce->callee.get(), env);
            std::vector<Value> args;
            eval_expr_list(ce->args, env, args);
            current_line = e->line;
            return call(fn, std::move(args),
                        describe_expr(ce->callee.get(), env.get()));
        }
        case Expr::Kind::MethodCall: {
            const auto* mc = static_cast<const MethodCallExpr*>(e);
            Value obj = eval(mc->object.get(), env);
            current_line = e->line;
            Value fn = index(obj, Value::str(mc->method),
                             describe_expr(mc->object.get(), env.get()));
            std::vector<Value> args;
            args.push_back(obj);  // self
            eval_expr_list(mc->args, env, args);
            current_line = e->line;
            return call(fn, std::move(args), " (method '" + mc->method + "')");
        }
        default:
            return {eval(e, env)};
    }
}

void Interpreter::eval_expr_list(const std::vector<ExprPtr>& exprs,
                                 EnvPtr& env, std::vector<Value>& out) {
    for (std::size_t i = 0; i < exprs.size(); ++i) {
        if (i + 1 == exprs.size()) {
            // Last expression expands to all its values.
            std::vector<Value> vs = eval_multi(exprs[i].get(), env);
            for (auto& v : vs) out.push_back(std::move(v));
        } else {
            out.push_back(eval(exprs[i].get(), env));
        }
    }
}

Value Interpreter::eval_binary(const BinaryExpr* e, EnvPtr& env) {
    // Short-circuit logical operators.
    if (e->op == BinOp::And) {
        Value l = eval(e->lhs.get(), env);
        if (!l.truthy()) return l;
        return eval(e->rhs.get(), env);
    }
    if (e->op == BinOp::Or) {
        Value l = eval(e->lhs.get(), env);
        if (l.truthy()) return l;
        return eval(e->rhs.get(), env);
    }
    Value a = eval(e->lhs.get(), env);
    Value b = eval(e->rhs.get(), env);
    current_line = e->line;
    switch (e->op) {
        case BinOp::Concat: return do_concat(a, b);
        case BinOp::Eq: return Value::boolean(value_equals(a, b));
        case BinOp::Ne: return Value::boolean(!value_equals(a, b));
        case BinOp::Lt: return Value::boolean(value_less(a, b, false));
        case BinOp::Le: return Value::boolean(value_less(a, b, true));
        case BinOp::Gt: return Value::boolean(value_less(b, a, false));
        case BinOp::Ge: return Value::boolean(value_less(b, a, true));
        default: return arith(e->op, a, b, e);
    }
}

Value Interpreter::eval_unary(const UnaryExpr* e, EnvPtr& env) {
    Value v = eval(e->operand.get(), env);
    current_line = e->line;
    switch (e->op) {
        case UnOp::Not:
            return Value::boolean(!v.truthy());
        case UnOp::Len:
            return do_len(v);
        case UnOp::Neg: {
            Value n;
            if (to_number(v, n)) {
                if (n.is_integer())
                    return Value::integer(isub(0, n.as_integer()));
                return Value::number(-n.as_float());
            }
            Value mm = get_metamethod(v, "__unm");
            if (!mm.is_nil()) return first_or_nil(call(mm, {v, v}));
            raise(std::string("attempt to perform arithmetic on a ") +
                  v.type_name() + " value");
        }
        case UnOp::BNot: {
            std::int64_t i;
            // Like binary bitwise ops, unary ~ does not coerce strings.
            if (v.is_number() && to_integer(v, i)) return Value::integer(~i);
            Value mm = get_metamethod(v, "__bnot");
            if (!mm.is_nil()) return first_or_nil(call(mm, {v, v}));
            if (v.is_number()) raise("number has no integer representation");
            raise(std::string("attempt to perform bitwise operation on a ") +
                  v.type_name() + " value");
        }
    }
    return Value::nil();
}

Value Interpreter::eval_table(const TableExpr* e, EnvPtr& env) {
    auto t = std::make_shared<Table>();
    std::int64_t array_index = 1;
    for (std::size_t i = 0; i < e->fields.size(); ++i) {
        const auto& f = e->fields[i];
        if (f.key) {
            Value k = eval(f.key.get(), env);
            Value v = eval(f.value.get(), env);
            if (k.is_nil()) raise("table index is nil");
            if (k.is_float() && std::isnan(k.as_float()))
                raise("table index is NaN");
            t->set(k, v);
        } else {
            // Positional; last positional field expands to multiple values.
            if (i + 1 == e->fields.size()) {
                std::vector<Value> vs = eval_multi(f.value.get(), env);
                for (auto& v : vs)
                    t->set(Value::integer(array_index++), v);
            } else {
                Value v = eval(f.value.get(), env);
                t->set(Value::integer(array_index++), v);
            }
        }
    }
    return Value::table(t);
}

// --- function calls ---------------------------------------------------------
std::vector<Value> Interpreter::call(const Value& fn_in,
                                     std::vector<Value> args,
                                     const std::string& desc_in) {
    // Depth is counted once per call() activation; tail calls reuse this same
    // activation (and C++ stack frame), so a long tail-call chain costs O(1)
    // stack — matching Lua's guaranteed tail-call optimization.
    if (++call_depth > kMaxCallDepth) {
        --call_depth;
        raise("stack overflow");
    }
    struct DepthGuard {
        int& d;
        ~DepthGuard() { --d; }
    } dguard{call_depth};

    // Restore the caller's chunk id when this activation returns.  Within the
    // tail-call loop chunk_name tracks whichever closure is currently running,
    // so a not-callable error blames the chunk that made the (tail) call.
    std::string entry_chunk = chunk_name;
    struct ChunkGuard {
        std::string& cur;
        std::string& saved;
        ~ChunkGuard() { cur = saved; }
    } cguard{chunk_name, entry_chunk};

    Value fn = fn_in;
    std::string desc = desc_in;

    for (;;) {
        if (!fn.is_function()) {
            Value mm = get_metamethod(fn, "__call");
            if (!mm.is_nil()) {
                args.insert(args.begin(), fn);
                fn = mm;
                continue;
            }
            raise(std::string("attempt to call a ") + fn.type_name() +
                  " value" + desc);
        }
        const Callable* c = fn.as_callable().get();

        frames_.push_back({c->is_c(), current_line, &c->name});
        struct FrameGuard {
            std::vector<CallFrame>& f;
            ~FrameGuard() { f.pop_back(); }
        } fguard{frames_};

        if (c->is_c()) {
            return c->cfunction(*this, args);
        }

        const Closure* clos = c->closure.get();
        // Switch the active chunk id to this closure's for correct error
        // locations; the entry guard restores the caller's on return.
        chunk_name = clos->chunk_name;

        EnvPtr env = std::make_shared<Environment>(clos->env);
        std::size_t np = clos->params.size();
        for (std::size_t i = 0; i < np; ++i)
            env->define(clos->params[i],
                        i < args.size() ? args[i] : Value::nil());

        std::vector<Value> varargs;
        if (clos->is_vararg && args.size() > np)
            varargs.assign(args.begin() + np, args.end());

        vararg_stack_.push_back(std::move(varargs));
        struct VarargGuard {
            std::vector<std::vector<Value>>& s;
            ~VarargGuard() { s.pop_back(); }
        } vguard{vararg_stack_};

        Signal sig = exec_block(*clos->body, env);
        if (sig.kind == Signal::Kind::Return) return std::move(sig.ret);
        if (sig.kind == Signal::Kind::TailCall) {
            fn = sig.tail_fn;
            args = std::move(sig.ret);
            desc = std::move(sig.label);
            continue;  // FrameGuard/VarargGuard pop here, then we loop
        }
        return {};
    }
}

// --- statement execution ----------------------------------------------------
Signal Interpreter::exec_block(const Block& block, EnvPtr& env) {
    std::size_t i = 0;
    const auto& stats = block.stats;
    while (i < stats.size()) {
        Signal sig = exec_stat(stats[i].get(), env);
        if (sig.kind == Signal::Kind::Goto) {
            // Resolve goto to a label in this block if present.
            int found = -1;
            for (std::size_t j = 0; j < stats.size(); ++j) {
                if (stats[j]->kind == Stat::Kind::Label &&
                    static_cast<const LabelStat*>(stats[j].get())->name ==
                        sig.label) {
                    found = static_cast<int>(j);
                    break;
                }
            }
            if (found >= 0) {
                i = static_cast<std::size_t>(found) + 1;
                continue;
            }
            return sig;  // propagate to enclosing block
        }
        if (sig.kind != Signal::Kind::Normal) return sig;
        ++i;
    }
    return Signal::normal();
}

void Interpreter::assign_to(const Expr* target, const Value& v, EnvPtr& env) {
    if (target->kind == Expr::Kind::Name) {
        const auto* ne = static_cast<const NameExpr*>(target);
        std::shared_ptr<Value> cell = env->resolve(ne->name);
        if (cell) {
            *cell = v;
        } else {
            set_index(Value::table(globals), Value::str(ne->name), v);
        }
    } else {  // IndexExpr
        const auto* ie = static_cast<const IndexExpr*>(target);
        Value obj = eval(ie->object.get(), env);
        Value key = eval(ie->key.get(), env);
        set_index(obj, key, v, describe_expr(ie->object.get(), env.get()));
    }
}

Signal Interpreter::exec_stat(const Stat* s, EnvPtr& env) {
    current_line = s->line;
    switch (s->kind) {
        case Stat::Kind::Local: {
            const auto* ls = static_cast<const LocalStat*>(s);
            std::vector<Value> vals;
            eval_expr_list(ls->exprs, env, vals);  // RHS sees prior scope
            // The new locals live in a fresh child scope, so closures created
            // while evaluating the RHS keep referring to the previous bindings.
            EnvPtr child = std::make_shared<Environment>(env);
            for (std::size_t i = 0; i < ls->names.size(); ++i)
                child->define(ls->names[i],
                              i < vals.size() ? vals[i] : Value::nil());
            env = child;
            return Signal::normal();
        }
        case Stat::Kind::Assign: {
            const auto* as = static_cast<const AssignStat*>(s);
            // Pre-evaluate the table/key of indexed targets so later
            // assignments in the same statement don't perturb them (Lua
            // evaluates LHS sub-expressions before doing the assignments).
            struct Target {
                const Expr* e;
                Value obj, key;
                bool indexed;
                std::string desc;
            };
            std::vector<Target> targets;
            targets.reserve(as->targets.size());
            for (auto& t : as->targets) {
                Target tg;
                tg.e = t.get();
                tg.indexed = (t->kind == Expr::Kind::Index);
                if (tg.indexed) {
                    const auto* ie = static_cast<const IndexExpr*>(t.get());
                    tg.obj = eval(ie->object.get(), env);
                    tg.key = eval(ie->key.get(), env);
                    tg.desc = describe_expr(ie->object.get(), env.get());
                }
                targets.push_back(std::move(tg));
            }
            std::vector<Value> vals;
            eval_expr_list(as->exprs, env, vals);
            for (std::size_t i = 0; i < targets.size(); ++i) {
                Value v = i < vals.size() ? vals[i] : Value::nil();
                if (targets[i].indexed) {
                    set_index(targets[i].obj, targets[i].key, v,
                              targets[i].desc);
                } else {
                    const auto* ne = static_cast<const NameExpr*>(targets[i].e);
                    std::shared_ptr<Value> cell = env->resolve(ne->name);
                    if (cell)
                        *cell = v;
                    else
                        set_index(Value::table(globals), Value::str(ne->name), v);
                }
            }
            return Signal::normal();
        }
        case Stat::Kind::Call: {
            const auto* cs = static_cast<const CallStat*>(s);
            eval_multi(cs->call.get(), env);
            return Signal::normal();
        }
        case Stat::Kind::Do: {
            const auto* ds = static_cast<const DoStat*>(s);
            EnvPtr child = std::make_shared<Environment>(env);
            return exec_block(ds->body, child);
        }
        case Stat::Kind::While: {
            const auto* ws = static_cast<const WhileStat*>(s);
            while (eval(ws->cond.get(), env).truthy()) {
                EnvPtr child = std::make_shared<Environment>(env);
                Signal sig = exec_block(ws->body, child);
                if (sig.kind == Signal::Kind::Break) break;
                if (sig.kind != Signal::Kind::Normal)
                    return sig;
            }
            return Signal::normal();
        }
        case Stat::Kind::Repeat: {
            const auto* rs = static_cast<const RepeatStat*>(s);
            for (;;) {
                EnvPtr child = std::make_shared<Environment>(env);
                Signal sig = exec_block(rs->body, child);
                if (sig.kind == Signal::Kind::Break) break;
                if (sig.kind != Signal::Kind::Normal)
                    return sig;
                // until-condition sees the body's locals (child scope)
                if (eval(rs->cond.get(), child).truthy()) break;
            }
            return Signal::normal();
        }
        case Stat::Kind::If: {
            const auto* is = static_cast<const IfStat*>(s);
            for (const auto& clause : is->clauses) {
                if (eval(clause.cond.get(), env).truthy()) {
                    EnvPtr child = std::make_shared<Environment>(env);
                    return exec_block(clause.body, child);
                }
            }
            if (is->has_else) {
                EnvPtr child = std::make_shared<Environment>(env);
                return exec_block(is->else_body, child);
            }
            return Signal::normal();
        }
        case Stat::Kind::NumericFor:
            return exec_numeric_for(static_cast<const NumericForStat*>(s), env);
        case Stat::Kind::GenericFor:
            return exec_generic_for(static_cast<const GenericForStat*>(s), env);
        case Stat::Kind::LocalFunction: {
            const auto* lf = static_cast<const LocalFunctionStat*>(s);
            // The name is in scope inside its own body (for recursion), so it
            // is declared in the new child scope the closure captures.
            EnvPtr child = std::make_shared<Environment>(env);
            child->define(lf->name, Value::nil());
            Value fn = make_closure(
                static_cast<const FunctionExpr*>(lf->func.get()), child);
            *child->resolve(lf->name) = fn;
            env = child;
            return Signal::normal();
        }
        case Stat::Kind::Return: {
            const auto* rs = static_cast<const ReturnStat*>(s);
            // `return f(args)` is a tail call: evaluate the callee and args but
            // hand them back to call() to invoke without growing the stack.
            if (rs->exprs.size() == 1) {
                const Expr* e = rs->exprs[0].get();
                if (e->kind == Expr::Kind::Call) {
                    const auto* ce = static_cast<const CallExpr*>(e);
                    Signal sig;
                    sig.kind = Signal::Kind::TailCall;
                    sig.tail_fn = eval(ce->callee.get(), env);
                    eval_expr_list(ce->args, env, sig.ret);
                    current_line = e->line;
                    sig.label = describe_expr(ce->callee.get(), env.get());
                    return sig;
                }
                if (e->kind == Expr::Kind::MethodCall) {
                    const auto* mc = static_cast<const MethodCallExpr*>(e);
                    Value obj = eval(mc->object.get(), env);
                    current_line = e->line;
                    Signal sig;
                    sig.kind = Signal::Kind::TailCall;
                    sig.tail_fn = index(obj, Value::str(mc->method),
                                        describe_expr(mc->object.get(), env.get()));
                    sig.ret.push_back(obj);
                    eval_expr_list(mc->args, env, sig.ret);
                    current_line = e->line;
                    sig.label = " (method '" + mc->method + "')";
                    return sig;
                }
            }
            Signal sig;
            sig.kind = Signal::Kind::Return;
            eval_expr_list(rs->exprs, env, sig.ret);
            return sig;
        }
        case Stat::Kind::Break: {
            Signal sig;
            sig.kind = Signal::Kind::Break;
            return sig;
        }
        case Stat::Kind::Goto: {
            Signal sig;
            sig.kind = Signal::Kind::Goto;
            sig.label = static_cast<const GotoStat*>(s)->label;
            return sig;
        }
        case Stat::Kind::Label:
            return Signal::normal();
    }
    return Signal::normal();
}

Signal Interpreter::exec_numeric_for(const NumericForStat* s, EnvPtr env) {
    Value vstart = eval(s->start.get(), env);
    Value vstop = eval(s->stop.get(), env);
    Value vstep = s->step ? eval(s->step.get(), env) : Value::integer(1);
    current_line = s->line;

    Value nstart, nstop, nstep;
    if (!to_number(vstart, nstart))
        raise("'for' initial value must be a number");
    if (!to_number(vstop, nstop)) raise("'for' limit must be a number");
    if (!to_number(vstep, nstep)) raise("'for' step must be a number");

    bool all_int =
        nstart.is_integer() && nstop.is_integer() && nstep.is_integer();

    if (all_int) {
        std::int64_t i = nstart.as_integer();
        std::int64_t limit = nstop.as_integer();
        std::int64_t step = nstep.as_integer();
        if (step == 0) raise("'for' step is zero");
        // Compute the iteration count to avoid overflow at the boundary.
        if (step > 0 ? (i > limit) : (i < limit)) return Signal::normal();
        std::uint64_t count;
        if (step > 0)
            count = (static_cast<std::uint64_t>(limit) -
                     static_cast<std::uint64_t>(i)) /
                    static_cast<std::uint64_t>(step);
        else
            count = (static_cast<std::uint64_t>(i) -
                     static_cast<std::uint64_t>(limit)) /
                    static_cast<std::uint64_t>(-(step + 1) + 1ULL);
        for (;;) {
            EnvPtr child = std::make_shared<Environment>(env);
            child->define(s->var, Value::integer(i));
            Signal sig = exec_block(s->body, child);
            if (sig.kind == Signal::Kind::Break) break;
            if (sig.kind != Signal::Kind::Normal)
                return sig;
            if (count == 0) break;
            --count;
            i = iadd(i, step);
        }
    } else {
        double i = nstart.to_number_double();
        double limit = nstop.to_number_double();
        double step = nstep.to_number_double();
        if (step == 0) raise("'for' step is zero");
        while (step > 0 ? (i <= limit) : (i >= limit)) {
            EnvPtr child = std::make_shared<Environment>(env);
            child->define(s->var, Value::number(i));
            Signal sig = exec_block(s->body, child);
            if (sig.kind == Signal::Kind::Break) break;
            if (sig.kind != Signal::Kind::Normal)
                return sig;
            i += step;
        }
    }
    return Signal::normal();
}

Signal Interpreter::exec_generic_for(const GenericForStat* s, EnvPtr env) {
    std::vector<Value> ctrl;
    eval_expr_list(s->exprs, env, ctrl);
    ctrl.resize(3, Value::nil());
    Value iter = ctrl[0];
    Value state = ctrl[1];
    Value control = ctrl[2];

    for (;;) {
        std::vector<Value> rets = call(iter, {state, control});
        rets.resize(s->names.size() < 1 ? 1 : s->names.size(), Value::nil());
        if (rets[0].is_nil()) break;
        control = rets[0];
        EnvPtr child = std::make_shared<Environment>(env);
        for (std::size_t i = 0; i < s->names.size(); ++i)
            child->define(s->names[i], i < rets.size() ? rets[i] : Value::nil());
        Signal sig = exec_block(s->body, child);
        if (sig.kind == Signal::Kind::Break) break;
        if (sig.kind != Signal::Kind::Normal)
            return sig;
    }
    return Signal::normal();
}

// --- top level --------------------------------------------------------------
void Interpreter::run(std::shared_ptr<Block> chunk, const std::string& name,
                      std::vector<Value> args) {
    chunk_name = name;
    retained_chunks.push_back(chunk);
    EnvPtr env = std::make_shared<Environment>(nullptr);
    vararg_stack_.push_back(std::move(args));
    struct VarargGuard {
        std::vector<std::vector<Value>>& s;
        ~VarargGuard() { s.pop_back(); }
    } vguard{vararg_stack_};
    exec_block(*chunk, env);
}

Value Interpreter::compile(const std::string& source, const std::string& name) {
    std::string id = short_source(name);
    Lexer lexer(source, id);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), id);
    std::shared_ptr<Block> block = parser.parse_chunk();
    retained_chunks.push_back(block);

    auto clos = std::make_shared<Closure>();
    clos->body = block;
    clos->is_vararg = true;
    clos->name = name;
    clos->chunk_name = id;
    clos->env = std::make_shared<Environment>(nullptr);
    auto callable = std::make_shared<Callable>();
    callable->closure = clos;
    callable->name = name;
    return Value::func(callable);
}

// --- global registration helpers --------------------------------------------
void Interpreter::set_global(const std::string& name, const Value& v) {
    globals->set(Value::str(name), v);
}

Value Interpreter::make_function(const std::string& name, CFunctionFn fn) {
    auto callable = std::make_shared<Callable>();
    callable->cfunction = std::move(fn);
    callable->name = name;
    return Value::func(callable);
}

}  // namespace lua
