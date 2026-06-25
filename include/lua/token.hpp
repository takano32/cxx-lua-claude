// token.hpp — token definitions for the lexer.
#pragma once

#include <cstdint>
#include <string>

namespace lua {

enum class Tok {
    // literals
    Eof, Name, Int, Float, String,
    // keywords
    And, Break, Do, Else, Elseif, End, False, For, Function, Goto, If, In,
    Local, Nil, Not, Or, Repeat, Return, Then, True, Until, While,
    // symbols
    Plus, Minus, Star, Slash, DSlash, Percent, Caret, Hash,
    Amp, Tilde, Pipe, Shl, Shr,
    Eq, Ne, Le, Ge, Lt, Gt, Assign,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    DColon, Semicolon, Colon, Comma, Dot, Concat, Ellipsis,
};

struct Token {
    Tok kind = Tok::Eof;
    std::string text;        // for Name / String
    std::int64_t int_val = 0;
    double float_val = 0.0;
    int line = 0;
};

const char* tok_name(Tok t);

}  // namespace lua
