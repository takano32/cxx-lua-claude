// parser.hpp — recursive-descent parser producing an AST.
#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "lua/ast.hpp"
#include "lua/token.hpp"

namespace lua {

struct ParseError : std::runtime_error {
    int line;
    ParseError(const std::string& msg, int line)
        : std::runtime_error(msg), line(line) {}
};

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string chunk_name);

    // Parse a whole chunk; returns the top-level block.
    std::shared_ptr<Block> parse_chunk();

private:
    std::vector<Token> toks_;
    std::string chunk_name_;
    std::size_t pos_ = 0;

    const Token& peek(int off = 0) const;
    const Token& cur() const { return peek(0); }
    bool check(Tok k) const { return cur().kind == k; }
    bool accept(Tok k);
    const Token& expect(Tok k, const char* what);
    [[noreturn]] void error(const std::string& msg) const;
    [[noreturn]] void error_at(int line, const std::string& msg) const;

    // statements
    Block parse_block();
    bool block_follow(bool with_until) const;
    StatPtr parse_statement();
    StatPtr parse_if();
    StatPtr parse_while();
    StatPtr parse_do();
    StatPtr parse_for();
    StatPtr parse_repeat();
    StatPtr parse_function_stat();
    StatPtr parse_local();
    StatPtr parse_return();
    StatPtr parse_expr_stat();

    // expressions
    ExprPtr parse_expr();
    ExprPtr parse_subexpr(int limit);
    ExprPtr parse_simple_expr();
    ExprPtr parse_primary_expr();
    ExprPtr parse_suffixed_expr();
    std::vector<ExprPtr> parse_expr_list();
    ExprPtr parse_table();
    std::unique_ptr<FunctionExpr> parse_function_body(bool is_method,
                                                      std::string name);
    void parse_call_args(std::vector<ExprPtr>& out);
};

}  // namespace lua
