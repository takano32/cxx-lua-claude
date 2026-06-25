// parser.cpp — recursive-descent parser implementation.
#include "lua/parser.hpp"

namespace lua {

namespace {
struct OpInfo {
    BinOp op;
    int left;
    int right;
    bool valid;
};

// Map a token to binary-operator priority (mirrors lparser.c).
OpInfo binop_info(Tok t) {
    switch (t) {
        case Tok::Plus: return {BinOp::Add, 10, 10, true};
        case Tok::Minus: return {BinOp::Sub, 10, 10, true};
        case Tok::Star: return {BinOp::Mul, 11, 11, true};
        case Tok::Percent: return {BinOp::Mod, 11, 11, true};
        case Tok::Caret: return {BinOp::Pow, 14, 13, true};  // right assoc
        case Tok::Slash: return {BinOp::Div, 11, 11, true};
        case Tok::DSlash: return {BinOp::IDiv, 11, 11, true};
        case Tok::Amp: return {BinOp::BAnd, 6, 6, true};
        case Tok::Pipe: return {BinOp::BOr, 4, 4, true};
        case Tok::Tilde: return {BinOp::BXor, 5, 5, true};
        case Tok::Shl: return {BinOp::Shl, 7, 7, true};
        case Tok::Shr: return {BinOp::Shr, 7, 7, true};
        case Tok::Concat: return {BinOp::Concat, 9, 8, true};  // right assoc
        case Tok::Eq: return {BinOp::Eq, 3, 3, true};
        case Tok::Lt: return {BinOp::Lt, 3, 3, true};
        case Tok::Le: return {BinOp::Le, 3, 3, true};
        case Tok::Ne: return {BinOp::Ne, 3, 3, true};
        case Tok::Gt: return {BinOp::Gt, 3, 3, true};
        case Tok::Ge: return {BinOp::Ge, 3, 3, true};
        case Tok::And: return {BinOp::And, 2, 2, true};
        case Tok::Or: return {BinOp::Or, 1, 1, true};
        default: return {BinOp::Add, 0, 0, false};
    }
}
constexpr int kUnaryPriority = 12;
}  // namespace

Parser::Parser(std::vector<Token> tokens, std::string chunk_name)
    : toks_(std::move(tokens)), chunk_name_(std::move(chunk_name)) {}

const Token& Parser::peek(int off) const {
    std::size_t p = pos_ + off;
    if (p >= toks_.size()) return toks_.back();  // Eof
    return toks_[p];
}

bool Parser::accept(Tok k) {
    if (cur().kind == k) {
        ++pos_;
        return true;
    }
    return false;
}

const Token& Parser::expect(Tok k, const char* what) {
    if (cur().kind != k) {
        error(std::string("'") + tok_name(k) + "' expected" +
              (what ? std::string(" ") + what : ""));
    }
    return toks_[pos_++];
}

void Parser::error(const std::string& msg) const {
    error_at(cur().line, msg);
}

void Parser::error_at(int line, const std::string& msg) const {
    throw ParseError(
        chunk_name_ + ":" + std::to_string(line) + ": " + msg, line);
}

std::shared_ptr<Block> Parser::parse_chunk() {
    auto blk = std::make_shared<Block>(parse_block());
    if (!check(Tok::Eof)) error("'<eof>' expected");
    return blk;
}

bool Parser::block_follow(bool with_until) const {
    switch (cur().kind) {
        case Tok::Eof:
        case Tok::End:
        case Tok::Else:
        case Tok::Elseif:
            return true;
        case Tok::Until:
            return with_until;
        default:
            return false;
    }
}

Block Parser::parse_block() {
    Block block;
    while (!block_follow(true)) {
        if (check(Tok::Return)) {
            block.stats.push_back(parse_return());
            break;  // return must be last statement
        }
        StatPtr s = parse_statement();
        if (s) block.stats.push_back(std::move(s));
    }
    return block;
}

StatPtr Parser::parse_statement() {
    int line = cur().line;
    switch (cur().kind) {
        case Tok::Semicolon:
            ++pos_;
            return nullptr;
        case Tok::If: return parse_if();
        case Tok::While: return parse_while();
        case Tok::Do: {
            ++pos_;
            auto s = std::make_unique<DoStat>();
            s->line = line;
            s->body = parse_block();
            expect(Tok::End, "(to close 'do')");
            return s;
        }
        case Tok::For: return parse_for();
        case Tok::Repeat: return parse_repeat();
        case Tok::Function: return parse_function_stat();
        case Tok::Local: return parse_local();
        case Tok::DColon: {
            ++pos_;
            auto s = std::make_unique<LabelStat>();
            s->line = line;
            s->name = expect(Tok::Name, "").text;
            expect(Tok::DColon, "");
            return s;
        }
        case Tok::Break: {
            ++pos_;
            auto s = std::make_unique<BreakStat>();
            s->line = line;
            return s;
        }
        case Tok::Goto: {
            ++pos_;
            auto s = std::make_unique<GotoStat>();
            s->line = line;
            s->label = expect(Tok::Name, "").text;
            return s;
        }
        default:
            return parse_expr_stat();
    }
}

StatPtr Parser::parse_if() {
    int line = cur().line;
    ++pos_;  // 'if'
    auto s = std::make_unique<IfStat>();
    s->line = line;
    {
        IfStat::Clause c;
        c.cond = parse_expr();
        expect(Tok::Then, "");
        c.body = parse_block();
        s->clauses.push_back(std::move(c));
    }
    while (check(Tok::Elseif)) {
        ++pos_;
        IfStat::Clause c;
        c.cond = parse_expr();
        expect(Tok::Then, "");
        c.body = parse_block();
        s->clauses.push_back(std::move(c));
    }
    if (accept(Tok::Else)) {
        s->has_else = true;
        s->else_body = parse_block();
    }
    expect(Tok::End, "(to close 'if')");
    return s;
}

StatPtr Parser::parse_while() {
    int line = cur().line;
    ++pos_;
    auto s = std::make_unique<WhileStat>();
    s->line = line;
    s->cond = parse_expr();
    expect(Tok::Do, "");
    s->body = parse_block();
    expect(Tok::End, "(to close 'while')");
    return s;
}

StatPtr Parser::parse_repeat() {
    int line = cur().line;
    ++pos_;
    auto s = std::make_unique<RepeatStat>();
    s->line = line;
    s->body = parse_block();
    expect(Tok::Until, "(to close 'repeat')");
    s->cond = parse_expr();
    return s;
}

StatPtr Parser::parse_for() {
    int line = cur().line;
    ++pos_;  // 'for'
    std::string name1 = expect(Tok::Name, "").text;
    if (check(Tok::Assign)) {
        // numeric for
        ++pos_;
        auto s = std::make_unique<NumericForStat>();
        s->line = line;
        s->var = name1;
        s->start = parse_expr();
        expect(Tok::Comma, "");
        s->stop = parse_expr();
        if (accept(Tok::Comma)) s->step = parse_expr();
        expect(Tok::Do, "");
        s->body = parse_block();
        expect(Tok::End, "(to close 'for')");
        return s;
    }
    // generic for
    auto s = std::make_unique<GenericForStat>();
    s->line = line;
    s->names.push_back(name1);
    while (accept(Tok::Comma)) s->names.push_back(expect(Tok::Name, "").text);
    expect(Tok::In, "");
    s->exprs = parse_expr_list();
    expect(Tok::Do, "");
    s->body = parse_block();
    expect(Tok::End, "(to close 'for')");
    return s;
}

StatPtr Parser::parse_function_stat() {
    int line = cur().line;
    ++pos_;  // 'function'
    // funcname: Name {'.' Name} [':' Name]
    std::string full_name = expect(Tok::Name, "").text;
    ExprPtr target = std::make_unique<NameExpr>(full_name);
    target->line = line;
    bool is_method = false;
    while (check(Tok::Dot)) {
        ++pos_;
        std::string field = expect(Tok::Name, "").text;
        full_name += "." + field;
        auto idx = std::make_unique<IndexExpr>();
        idx->line = line;
        idx->object = std::move(target);
        auto key = std::make_unique<StrExpr>(field);
        key->line = line;
        idx->key = std::move(key);
        target = std::move(idx);
    }
    if (accept(Tok::Colon)) {
        std::string field = expect(Tok::Name, "").text;
        full_name += ":" + field;
        is_method = true;
        auto idx = std::make_unique<IndexExpr>();
        idx->line = line;
        idx->object = std::move(target);
        auto key = std::make_unique<StrExpr>(field);
        key->line = line;
        idx->key = std::move(key);
        target = std::move(idx);
    }
    ExprPtr fn = parse_function_body(is_method, full_name);
    auto s = std::make_unique<AssignStat>();
    s->line = line;
    s->targets.push_back(std::move(target));
    s->exprs.push_back(std::move(fn));
    return s;
}

StatPtr Parser::parse_local() {
    int line = cur().line;
    ++pos_;  // 'local'
    if (accept(Tok::Function)) {
        auto s = std::make_unique<LocalFunctionStat>();
        s->line = line;
        s->name = expect(Tok::Name, "").text;
        s->func = parse_function_body(false, s->name);
        return s;
    }
    auto s = std::make_unique<LocalStat>();
    s->line = line;
    do {
        s->names.push_back(expect(Tok::Name, "").text);
        std::string attrib;
        if (accept(Tok::Lt)) {
            attrib = expect(Tok::Name, "").text;
            expect(Tok::Gt, "");
        }
        s->attribs.push_back(attrib);
    } while (accept(Tok::Comma));
    if (accept(Tok::Assign)) s->exprs = parse_expr_list();
    return s;
}

StatPtr Parser::parse_return() {
    int line = cur().line;
    ++pos_;  // 'return'
    auto s = std::make_unique<ReturnStat>();
    s->line = line;
    if (!block_follow(true) && !check(Tok::Semicolon)) {
        s->exprs = parse_expr_list();
    }
    accept(Tok::Semicolon);
    return s;
}

StatPtr Parser::parse_expr_stat() {
    int line = cur().line;
    ExprPtr e = parse_suffixed_expr();
    if (check(Tok::Assign) || check(Tok::Comma)) {
        auto s = std::make_unique<AssignStat>();
        s->line = line;
        s->targets.push_back(std::move(e));
        while (accept(Tok::Comma))
            s->targets.push_back(parse_suffixed_expr());
        expect(Tok::Assign, "");
        s->exprs = parse_expr_list();
        // Validate assignment targets.
        for (auto& t : s->targets) {
            if (t->kind != Expr::Kind::Name && t->kind != Expr::Kind::Index)
                error_at(t->line, "cannot assign to this expression");
        }
        return s;
    }
    if (e->kind != Expr::Kind::Call && e->kind != Expr::Kind::MethodCall)
        error_at(line, "syntax error near unexpected expression");
    auto s = std::make_unique<CallStat>();
    s->line = line;
    s->call = std::move(e);
    return s;
}

std::vector<ExprPtr> Parser::parse_expr_list() {
    std::vector<ExprPtr> list;
    list.push_back(parse_expr());
    while (accept(Tok::Comma)) list.push_back(parse_expr());
    return list;
}

ExprPtr Parser::parse_expr() { return parse_subexpr(0); }

ExprPtr Parser::parse_subexpr(int limit) {
    ExprPtr left;
    int line = cur().line;
    // unary operators
    UnOp uop;
    bool has_unary = true;
    switch (cur().kind) {
        case Tok::Not: uop = UnOp::Not; break;
        case Tok::Minus: uop = UnOp::Neg; break;
        case Tok::Hash: uop = UnOp::Len; break;
        case Tok::Tilde: uop = UnOp::BNot; break;
        default: has_unary = false; break;
    }
    if (has_unary) {
        ++pos_;
        auto u = std::make_unique<UnaryExpr>(uop);
        u->line = line;
        u->operand = parse_subexpr(kUnaryPriority);
        left = std::move(u);
    } else {
        left = parse_simple_expr();
    }
    // binary operators with precedence climbing
    for (;;) {
        OpInfo info = binop_info(cur().kind);
        if (!info.valid || info.left <= limit) break;
        int op_line = cur().line;
        ++pos_;
        ExprPtr right = parse_subexpr(info.right);
        auto bin = std::make_unique<BinaryExpr>(info.op);
        bin->line = op_line;
        bin->lhs = std::move(left);
        bin->rhs = std::move(right);
        left = std::move(bin);
    }
    return left;
}

ExprPtr Parser::parse_simple_expr() {
    int line = cur().line;
    switch (cur().kind) {
        case Tok::Int: {
            auto e = std::make_unique<IntExpr>(cur().int_val);
            e->line = line;
            ++pos_;
            return e;
        }
        case Tok::Float: {
            auto e = std::make_unique<FloatExpr>(cur().float_val);
            e->line = line;
            ++pos_;
            return e;
        }
        case Tok::String: {
            auto e = std::make_unique<StrExpr>(cur().text);
            e->line = line;
            ++pos_;
            return e;
        }
        case Tok::Nil: { ++pos_; auto e = std::make_unique<NilExpr>(); e->line = line; return e; }
        case Tok::True: { ++pos_; auto e = std::make_unique<TrueExpr>(); e->line = line; return e; }
        case Tok::False: { ++pos_; auto e = std::make_unique<FalseExpr>(); e->line = line; return e; }
        case Tok::Ellipsis: { ++pos_; auto e = std::make_unique<VarargExpr>(); e->line = line; return e; }
        case Tok::LBrace: return parse_table();
        case Tok::Function: {
            ++pos_;
            return parse_function_body(false, "");
        }
        default:
            return parse_suffixed_expr();
    }
}

ExprPtr Parser::parse_primary_expr() {
    int line = cur().line;
    switch (cur().kind) {
        case Tok::LParen: {
            ++pos_;
            ExprPtr inner = parse_expr();
            expect(Tok::RParen, "");
            auto p = std::make_unique<ParenExpr>();
            p->line = line;
            p->inner = std::move(inner);
            return p;
        }
        case Tok::Name: {
            auto e = std::make_unique<NameExpr>(cur().text);
            e->line = line;
            ++pos_;
            return e;
        }
        default:
            error("unexpected symbol");
    }
}

ExprPtr Parser::parse_suffixed_expr() {
    ExprPtr e = parse_primary_expr();
    for (;;) {
        int line = cur().line;
        switch (cur().kind) {
            case Tok::Dot: {
                ++pos_;
                std::string field = expect(Tok::Name, "").text;
                auto idx = std::make_unique<IndexExpr>();
                idx->line = line;
                idx->object = std::move(e);
                auto key = std::make_unique<StrExpr>(field);
                key->line = line;
                idx->key = std::move(key);
                e = std::move(idx);
                break;
            }
            case Tok::LBracket: {
                ++pos_;
                auto idx = std::make_unique<IndexExpr>();
                idx->line = line;
                idx->object = std::move(e);
                idx->key = parse_expr();
                expect(Tok::RBracket, "");
                e = std::move(idx);
                break;
            }
            case Tok::Colon: {
                ++pos_;
                std::string method = expect(Tok::Name, "").text;
                auto mc = std::make_unique<MethodCallExpr>();
                mc->line = line;
                mc->object = std::move(e);
                mc->method = method;
                parse_call_args(mc->args);
                e = std::move(mc);
                break;
            }
            case Tok::LParen:
            case Tok::String:
            case Tok::LBrace: {
                auto call = std::make_unique<CallExpr>();
                call->line = line;
                call->callee = std::move(e);
                parse_call_args(call->args);
                e = std::move(call);
                break;
            }
            default:
                return e;
        }
    }
}

void Parser::parse_call_args(std::vector<ExprPtr>& out) {
    if (check(Tok::String)) {
        auto e = std::make_unique<StrExpr>(cur().text);
        e->line = cur().line;
        ++pos_;
        out.push_back(std::move(e));
        return;
    }
    if (check(Tok::LBrace)) {
        out.push_back(parse_table());
        return;
    }
    expect(Tok::LParen, "");
    if (!check(Tok::RParen)) out = parse_expr_list();
    expect(Tok::RParen, "");
}

ExprPtr Parser::parse_table() {
    int line = cur().line;
    expect(Tok::LBrace, "");
    auto t = std::make_unique<TableExpr>();
    t->line = line;
    while (!check(Tok::RBrace)) {
        TableExpr::Field f;
        if (check(Tok::LBracket)) {
            // [expr] = expr
            ++pos_;
            f.key = parse_expr();
            expect(Tok::RBracket, "");
            expect(Tok::Assign, "");
            f.value = parse_expr();
        } else if (check(Tok::Name) && peek(1).kind == Tok::Assign) {
            // Name = expr
            auto key = std::make_unique<StrExpr>(cur().text);
            key->line = cur().line;
            ++pos_;  // Name
            ++pos_;  // '='
            f.key = std::move(key);
            f.value = parse_expr();
        } else {
            // positional
            f.value = parse_expr();
        }
        t->fields.push_back(std::move(f));
        if (!accept(Tok::Comma) && !accept(Tok::Semicolon)) break;
    }
    expect(Tok::RBrace, "(to close '{')");
    return t;
}

std::unique_ptr<FunctionExpr> Parser::parse_function_body(bool is_method,
                                                          std::string name) {
    int line = cur().line;
    auto fn = std::make_unique<FunctionExpr>();
    fn->line = line;
    fn->name = std::move(name);
    expect(Tok::LParen, "");
    if (is_method) fn->params.push_back("self");
    if (!check(Tok::RParen)) {
        do {
            if (check(Tok::Ellipsis)) {
                ++pos_;
                fn->is_vararg = true;
                break;
            }
            fn->params.push_back(expect(Tok::Name, "").text);
        } while (accept(Tok::Comma));
    }
    expect(Tok::RParen, "");
    fn->body = std::make_shared<Block>(parse_block());
    expect(Tok::End, "(to close 'function')");
    return fn;
}

}  // namespace lua
