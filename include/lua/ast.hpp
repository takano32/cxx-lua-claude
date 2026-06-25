// ast.hpp — abstract syntax tree node definitions.
//
// Nodes form a tagged class hierarchy: every node carries a `kind` enum so the
// interpreter can switch + static_cast rather than pay for virtual dispatch or
// visitor boilerplate.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lua {

// ---- operators -------------------------------------------------------------
enum class BinOp {
    Add, Sub, Mul, Div, IDiv, Mod, Pow, Concat,
    Eq, Ne, Lt, Le, Gt, Ge,
    And, Or,
    BAnd, BOr, BXor, Shl, Shr,
};

enum class UnOp { Neg, Not, Len, BNot };

// ---- expressions -----------------------------------------------------------
struct Expr {
    enum class Kind {
        Nil, True, False, Vararg, Int, Float, Str, Name,
        Index, Call, MethodCall, Function, Table, Binary, Unary, Paren,
    };
    Kind kind;
    int line = 0;
    explicit Expr(Kind k) : kind(k) {}
    virtual ~Expr() = default;
};
using ExprPtr = std::unique_ptr<Expr>;

struct Stat {
    enum class Kind {
        Local, Assign, Call, Do, While, Repeat, If, NumericFor, GenericFor,
        LocalFunction, Return, Break, Goto, Label,
    };
    Kind kind;
    int line = 0;
    explicit Stat(Kind k) : kind(k) {}
    virtual ~Stat() = default;
};
using StatPtr = std::unique_ptr<Stat>;

struct Block {
    std::vector<StatPtr> stats;
};

// --- expression nodes ---
struct NilExpr : Expr { NilExpr() : Expr(Kind::Nil) {} };
struct TrueExpr : Expr { TrueExpr() : Expr(Kind::True) {} };
struct FalseExpr : Expr { FalseExpr() : Expr(Kind::False) {} };
struct VarargExpr : Expr { VarargExpr() : Expr(Kind::Vararg) {} };

struct IntExpr : Expr {
    std::int64_t value;
    explicit IntExpr(std::int64_t v) : Expr(Kind::Int), value(v) {}
};
struct FloatExpr : Expr {
    double value;
    explicit FloatExpr(double v) : Expr(Kind::Float), value(v) {}
};
struct StrExpr : Expr {
    std::string value;
    explicit StrExpr(std::string v) : Expr(Kind::Str), value(std::move(v)) {}
};
struct NameExpr : Expr {
    std::string name;
    explicit NameExpr(std::string n) : Expr(Kind::Name), name(std::move(n)) {}
};
struct IndexExpr : Expr {
    ExprPtr object;
    ExprPtr key;
    IndexExpr() : Expr(Kind::Index) {}
};
struct CallExpr : Expr {
    ExprPtr callee;
    std::vector<ExprPtr> args;
    CallExpr() : Expr(Kind::Call) {}
};
struct MethodCallExpr : Expr {
    ExprPtr object;
    std::string method;
    std::vector<ExprPtr> args;
    MethodCallExpr() : Expr(Kind::MethodCall) {}
};
struct FunctionExpr : Expr {
    std::vector<std::string> params;
    bool is_vararg = false;
    std::shared_ptr<Block> body;  // shared so closures can reference it
    std::string name;             // for diagnostics
    FunctionExpr() : Expr(Kind::Function) {}
};
struct TableExpr : Expr {
    struct Field {
        // If key is null => array/positional item.  Otherwise keyed item.
        ExprPtr key;
        ExprPtr value;
    };
    std::vector<Field> fields;
    TableExpr() : Expr(Kind::Table) {}
};
struct BinaryExpr : Expr {
    BinOp op;
    ExprPtr lhs, rhs;
    explicit BinaryExpr(BinOp o) : Expr(Kind::Binary), op(o) {}
};
struct UnaryExpr : Expr {
    UnOp op;
    ExprPtr operand;
    explicit UnaryExpr(UnOp o) : Expr(Kind::Unary), op(o) {}
};
struct ParenExpr : Expr {
    // Parentheses truncate multi-values to a single value.
    ExprPtr inner;
    ParenExpr() : Expr(Kind::Paren) {}
};

// --- statement nodes ---
struct LocalStat : Stat {
    std::vector<std::string> names;
    std::vector<std::string> attribs;  // <const>, <close>; empty string = none
    std::vector<ExprPtr> exprs;
    LocalStat() : Stat(Kind::Local) {}
};
struct AssignStat : Stat {
    std::vector<ExprPtr> targets;  // NameExpr or IndexExpr
    std::vector<ExprPtr> exprs;
    AssignStat() : Stat(Kind::Assign) {}
};
struct CallStat : Stat {
    ExprPtr call;  // CallExpr or MethodCallExpr
    CallStat() : Stat(Kind::Call) {}
};
struct DoStat : Stat {
    Block body;
    DoStat() : Stat(Kind::Do) {}
};
struct WhileStat : Stat {
    ExprPtr cond;
    Block body;
    WhileStat() : Stat(Kind::While) {}
};
struct RepeatStat : Stat {
    Block body;
    ExprPtr cond;
    RepeatStat() : Stat(Kind::Repeat) {}
};
struct IfStat : Stat {
    struct Clause {
        ExprPtr cond;
        Block body;
    };
    std::vector<Clause> clauses;  // first is `if`, rest are `elseif`
    bool has_else = false;
    Block else_body;
    IfStat() : Stat(Kind::If) {}
};
struct NumericForStat : Stat {
    std::string var;
    ExprPtr start, stop, step;  // step may be null (defaults to 1)
    Block body;
    NumericForStat() : Stat(Kind::NumericFor) {}
};
struct GenericForStat : Stat {
    std::vector<std::string> names;
    std::vector<ExprPtr> exprs;
    Block body;
    GenericForStat() : Stat(Kind::GenericFor) {}
};
struct LocalFunctionStat : Stat {
    std::string name;
    ExprPtr func;  // FunctionExpr
    LocalFunctionStat() : Stat(Kind::LocalFunction) {}
};
struct ReturnStat : Stat {
    std::vector<ExprPtr> exprs;
    ReturnStat() : Stat(Kind::Return) {}
};
struct BreakStat : Stat { BreakStat() : Stat(Kind::Break) {} };
struct GotoStat : Stat {
    std::string label;
    GotoStat() : Stat(Kind::Goto) {}
};
struct LabelStat : Stat {
    std::string name;
    LabelStat() : Stat(Kind::Label) {}
};

}  // namespace lua
