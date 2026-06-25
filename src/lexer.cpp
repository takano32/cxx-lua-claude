// lexer.cpp — Lua lexer implementation.
#include "lua/lexer.hpp"

#include <cctype>
#include <cstdlib>
#include <unordered_map>

namespace lua {

const char* tok_name(Tok t) {
    switch (t) {
        case Tok::Eof: return "<eof>";
        case Tok::Name: return "<name>";
        case Tok::Int: return "<int>";
        case Tok::Float: return "<float>";
        case Tok::String: return "<string>";
        case Tok::And: return "and";
        case Tok::Break: return "break";
        case Tok::Do: return "do";
        case Tok::Else: return "else";
        case Tok::Elseif: return "elseif";
        case Tok::End: return "end";
        case Tok::False: return "false";
        case Tok::For: return "for";
        case Tok::Function: return "function";
        case Tok::Goto: return "goto";
        case Tok::If: return "if";
        case Tok::In: return "in";
        case Tok::Local: return "local";
        case Tok::Nil: return "nil";
        case Tok::Not: return "not";
        case Tok::Or: return "or";
        case Tok::Repeat: return "repeat";
        case Tok::Return: return "return";
        case Tok::Then: return "then";
        case Tok::True: return "true";
        case Tok::Until: return "until";
        case Tok::While: return "while";
        case Tok::Plus: return "+";
        case Tok::Minus: return "-";
        case Tok::Star: return "*";
        case Tok::Slash: return "/";
        case Tok::DSlash: return "//";
        case Tok::Percent: return "%";
        case Tok::Caret: return "^";
        case Tok::Hash: return "#";
        case Tok::Amp: return "&";
        case Tok::Tilde: return "~";
        case Tok::Pipe: return "|";
        case Tok::Shl: return "<<";
        case Tok::Shr: return ">>";
        case Tok::Eq: return "==";
        case Tok::Ne: return "~=";
        case Tok::Le: return "<=";
        case Tok::Ge: return ">=";
        case Tok::Lt: return "<";
        case Tok::Gt: return ">";
        case Tok::Assign: return "=";
        case Tok::LParen: return "(";
        case Tok::RParen: return ")";
        case Tok::LBrace: return "{";
        case Tok::RBrace: return "}";
        case Tok::LBracket: return "[";
        case Tok::RBracket: return "]";
        case Tok::DColon: return "::";
        case Tok::Semicolon: return ";";
        case Tok::Colon: return ":";
        case Tok::Comma: return ",";
        case Tok::Dot: return ".";
        case Tok::Concat: return "..";
        case Tok::Ellipsis: return "...";
    }
    return "?";
}

static const std::unordered_map<std::string, Tok>& keywords() {
    static const std::unordered_map<std::string, Tok> kw = {
        {"and", Tok::And},       {"break", Tok::Break},   {"do", Tok::Do},
        {"else", Tok::Else},     {"elseif", Tok::Elseif}, {"end", Tok::End},
        {"false", Tok::False},   {"for", Tok::For},       {"function", Tok::Function},
        {"goto", Tok::Goto},     {"if", Tok::If},         {"in", Tok::In},
        {"local", Tok::Local},   {"nil", Tok::Nil},       {"not", Tok::Not},
        {"or", Tok::Or},         {"repeat", Tok::Repeat}, {"return", Tok::Return},
        {"then", Tok::Then},     {"true", Tok::True},     {"until", Tok::Until},
        {"while", Tok::While},
    };
    return kw;
}

Lexer::Lexer(std::string source, std::string chunk_name)
    : src_(std::move(source)), chunk_name_(std::move(chunk_name)) {}

char Lexer::peek(int off) const {
    std::size_t p = pos_ + off;
    return p < src_.size() ? src_[p] : '\0';
}

char Lexer::advance() {
    char c = src_[pos_++];
    if (c == '\n') ++line_;
    return c;
}

bool Lexer::match(char c) {
    if (peek() == c) {
        advance();
        return true;
    }
    return false;
}

void Lexer::error(const std::string& msg) const {
    throw LexError(chunk_name_ + ":" + std::to_string(line_) + ": " + msg,
                   line_);
}

int Lexer::check_long_bracket() {
    // At a '[' — check for [==[ style opening; return the level (count of '=')
    // or -1 if not a long bracket.  Does not consume on failure.
    std::size_t save = pos_;
    if (peek() != '[') return -1;
    std::size_t p = pos_ + 1;
    int level = 0;
    while (p < src_.size() && src_[p] == '=') {
        ++level;
        ++p;
    }
    if (p < src_.size() && src_[p] == '[') {
        // consume "[" "="* "["
        pos_ = p + 1;
        return level;
    }
    pos_ = save;
    return -1;
}

void Lexer::skip_whitespace_and_comments() {
    for (;;) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
        } else if (c == '-' && peek(1) == '-') {
            advance();
            advance();
            int level = check_long_bracket();
            if (level >= 0) {
                read_long_string(level, /*is_comment=*/true);
            } else {
                while (peek() != '\n' && peek() != '\0') advance();
            }
        } else {
            break;
        }
    }
}

Token Lexer::read_long_string(int level, bool is_comment) {
    // Opening long bracket already consumed.  Reads until matching close.
    int start_line = line_;
    // A newline immediately following the opening bracket is skipped.
    if (peek() == '\r') advance();
    if (peek() == '\n') advance();
    std::string out;
    for (;;) {
        char c = peek();
        if (c == '\0') {
            line_ = start_line;
            error("unfinished long " +
                  std::string(is_comment ? "comment" : "string"));
        }
        if (c == ']') {
            // Possible closing bracket.
            std::size_t p = pos_ + 1;
            int lvl = 0;
            while (p < src_.size() && src_[p] == '=') {
                ++lvl;
                ++p;
            }
            if (lvl == level && p < src_.size() && src_[p] == ']') {
                // consume ']' '='* ']'
                for (int i = 0; i < level + 2; ++i) advance();
                Token t;
                t.kind = Tok::String;
                t.text = std::move(out);
                t.line = start_line;
                return t;
            }
        }
        out.push_back(advance());
    }
}

Token Lexer::read_string(char quote) {
    int start_line = line_;
    advance();  // opening quote
    std::string out;
    for (;;) {
        char c = peek();
        if (c == '\0' || c == '\n') error("unfinished string");
        if (c == quote) {
            advance();
            break;
        }
        if (c == '\\') {
            advance();
            char e = peek();
            switch (e) {
                case 'n': out.push_back('\n'); advance(); break;
                case 't': out.push_back('\t'); advance(); break;
                case 'r': out.push_back('\r'); advance(); break;
                case 'a': out.push_back('\a'); advance(); break;
                case 'b': out.push_back('\b'); advance(); break;
                case 'f': out.push_back('\f'); advance(); break;
                case 'v': out.push_back('\v'); advance(); break;
                case '\\': out.push_back('\\'); advance(); break;
                case '"': out.push_back('"'); advance(); break;
                case '\'': out.push_back('\''); advance(); break;
                case '\n': out.push_back('\n'); advance(); break;
                case '\r':
                    advance();
                    if (peek() == '\n') advance();
                    out.push_back('\n');
                    break;
                case 'x': {
                    advance();
                    int val = 0, n = 0;
                    while (n < 2 && std::isxdigit((unsigned char)peek())) {
                        char h = advance();
                        val = val * 16 +
                              (std::isdigit((unsigned char)h)
                                   ? h - '0'
                                   : std::tolower(h) - 'a' + 10);
                        ++n;
                    }
                    if (n == 0) error("hexadecimal digit expected");
                    out.push_back(static_cast<char>(val));
                    break;
                }
                case 'z': {
                    advance();
                    while (std::isspace((unsigned char)peek())) advance();
                    break;
                }
                default:
                    if (std::isdigit((unsigned char)e)) {
                        int val = 0, n = 0;
                        while (n < 3 && std::isdigit((unsigned char)peek())) {
                            val = val * 10 + (advance() - '0');
                            ++n;
                        }
                        if (val > 255) error("decimal escape too large");
                        out.push_back(static_cast<char>(val));
                    } else {
                        error("invalid escape sequence");
                    }
            }
        } else {
            out.push_back(advance());
        }
    }
    Token t;
    t.kind = Tok::String;
    t.text = std::move(out);
    t.line = start_line;
    return t;
}

Token Lexer::read_number() {
    int start_line = line_;
    std::size_t start = pos_;
    bool is_float = false;
    bool is_hex = false;
    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
        is_hex = true;
        advance();
        advance();
        while (std::isxdigit((unsigned char)peek())) advance();
        if (peek() == '.') {
            is_float = true;
            advance();
            while (std::isxdigit((unsigned char)peek())) advance();
        }
        if (peek() == 'p' || peek() == 'P') {
            is_float = true;
            advance();
            if (peek() == '+' || peek() == '-') advance();
            while (std::isdigit((unsigned char)peek())) advance();
        }
    } else {
        while (std::isdigit((unsigned char)peek())) advance();
        if (peek() == '.') {
            is_float = true;
            advance();
            while (std::isdigit((unsigned char)peek())) advance();
        }
        if (peek() == 'e' || peek() == 'E') {
            is_float = true;
            advance();
            if (peek() == '+' || peek() == '-') advance();
            while (std::isdigit((unsigned char)peek())) advance();
        }
    }
    std::string lexeme = src_.substr(start, pos_ - start);
    Token t;
    t.line = start_line;
    if (is_float) {
        t.kind = Tok::Float;
        t.float_val = std::strtod(lexeme.c_str(), nullptr);
    } else {
        t.kind = Tok::Int;
        errno = 0;
        char* end = nullptr;
        long long iv = std::strtoll(lexeme.c_str(), &end,
                                    is_hex ? 16 : 10);
        if (errno == ERANGE) {
            // Integer overflow: Lua wraps hex, floats decimal.
            if (is_hex) {
                t.int_val = static_cast<std::int64_t>(
                    std::strtoull(lexeme.c_str(), nullptr, 16));
            } else {
                t.kind = Tok::Float;
                t.float_val = std::strtod(lexeme.c_str(), nullptr);
            }
        } else {
            t.int_val = static_cast<std::int64_t>(iv);
        }
    }
    return t;
}

Token Lexer::read_name_or_keyword() {
    int start_line = line_;
    std::size_t start = pos_;
    while (std::isalnum((unsigned char)peek()) || peek() == '_') advance();
    std::string name = src_.substr(start, pos_ - start);
    Token t;
    t.line = start_line;
    auto it = keywords().find(name);
    if (it != keywords().end()) {
        t.kind = it->second;
    } else {
        t.kind = Tok::Name;
        t.text = std::move(name);
    }
    return t;
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    // Skip an initial shebang line.
    if (peek() == '#' && peek(1) == '!') {
        while (peek() != '\n' && peek() != '\0') advance();
    }
    for (;;) {
        skip_whitespace_and_comments();
        int line = line_;
        char c = peek();
        if (c == '\0') {
            out.push_back(Token{Tok::Eof, "", 0, 0.0, line});
            break;
        }
        if (std::isalpha((unsigned char)c) || c == '_') {
            out.push_back(read_name_or_keyword());
            continue;
        }
        if (std::isdigit((unsigned char)c) ||
            (c == '.' && std::isdigit((unsigned char)peek(1)))) {
            out.push_back(read_number());
            continue;
        }
        if (c == '"' || c == '\'') {
            out.push_back(read_string(c));
            continue;
        }
        if (c == '[') {
            int level = check_long_bracket();
            if (level >= 0) {
                out.push_back(read_long_string(level, false));
                continue;
            }
        }
        // Operators and punctuation.
        auto emit = [&](Tok k) {
            out.push_back(Token{k, "", 0, 0.0, line});
        };
        advance();
        switch (c) {
            case '+': emit(Tok::Plus); break;
            case '-': emit(Tok::Minus); break;
            case '*': emit(Tok::Star); break;
            case '/': emit(match('/') ? Tok::DSlash : Tok::Slash); break;
            case '%': emit(Tok::Percent); break;
            case '^': emit(Tok::Caret); break;
            case '#': emit(Tok::Hash); break;
            case '&': emit(Tok::Amp); break;
            case '~': emit(match('=') ? Tok::Ne : Tok::Tilde); break;
            case '|': emit(Tok::Pipe); break;
            case '<':
                emit(match('<') ? Tok::Shl : match('=') ? Tok::Le : Tok::Lt);
                break;
            case '>':
                emit(match('>') ? Tok::Shr : match('=') ? Tok::Ge : Tok::Gt);
                break;
            case '=': emit(match('=') ? Tok::Eq : Tok::Assign); break;
            case '(': emit(Tok::LParen); break;
            case ')': emit(Tok::RParen); break;
            case '{': emit(Tok::LBrace); break;
            case '}': emit(Tok::RBrace); break;
            case ']': emit(Tok::RBracket); break;
            case '[': emit(Tok::LBracket); break;
            case ';': emit(Tok::Semicolon); break;
            case ':': emit(match(':') ? Tok::DColon : Tok::Colon); break;
            case ',': emit(Tok::Comma); break;
            case '.':
                if (match('.')) {
                    emit(match('.') ? Tok::Ellipsis : Tok::Concat);
                } else {
                    emit(Tok::Dot);
                }
                break;
            default:
                error(std::string("unexpected symbol near '") + c + "'");
        }
    }
    return out;
}

}  // namespace lua
