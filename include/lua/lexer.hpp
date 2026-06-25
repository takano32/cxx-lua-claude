// lexer.hpp — converts Lua source text into a token stream.
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

#include "lua/token.hpp"

namespace lua {

struct LexError : std::runtime_error {
    int line;
    LexError(const std::string& msg, int line)
        : std::runtime_error(msg), line(line) {}
};

class Lexer {
public:
    Lexer(std::string source, std::string chunk_name);

    // Tokenize the whole source.  Throws LexError on malformed input.
    std::vector<Token> tokenize();

    const std::string& chunk_name() const { return chunk_name_; }

private:
    std::string src_;
    std::string chunk_name_;
    std::size_t pos_ = 0;
    int line_ = 1;

    char peek(int off = 0) const;
    char advance();
    bool match(char c);
    [[noreturn]] void error(const std::string& msg) const;

    void skip_whitespace_and_comments();
    Token read_number();
    Token read_string(char quote);
    Token read_long_string(int level, bool is_comment);
    int check_long_bracket();  // returns level if '[' '='* '[' else -1
    Token read_name_or_keyword();
};

}  // namespace lua
