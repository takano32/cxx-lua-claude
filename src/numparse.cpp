// numparse.cpp — string -> number coercion.
#include "lua/numparse.hpp"

#include <cctype>
#include <cerrno>
#include <cstdlib>

namespace lua {

bool str_to_number(const std::string& s, Value& out) {
    // Trim surrounding whitespace.
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace((unsigned char)s[b])) ++b;
    while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
    if (b == e) return false;
    std::string t = s.substr(b, e - b);
    // Reject "inf"/"nan" (and any variant): valid Lua numerals never contain
    // 'n'/'N', so this mirrors Lua's l_str2d guard exactly.
    if (t.find_first_of("nN") != std::string::npos) return false;
    const char* cstr = t.c_str();

    // Detect hex vs decimal and integer vs float.
    bool neg = false;
    std::size_t i = 0;
    if (t[i] == '+' || t[i] == '-') {
        neg = (t[i] == '-');
        ++i;
    }
    bool is_hex = (i + 1 < t.size() && t[i] == '0' &&
                   (t[i + 1] == 'x' || t[i + 1] == 'X'));

    bool has_dot = t.find('.') != std::string::npos;
    bool has_exp;
    if (is_hex)
        has_exp = t.find_first_of("pP") != std::string::npos;
    else
        has_exp = t.find_first_of("eE") != std::string::npos;

    char* end = nullptr;
    if (!has_dot && !has_exp) {
        // Integer.
        errno = 0;
        if (is_hex) {
            // Hex integers wrap (unsigned parse).
            unsigned long long uv = std::strtoull(cstr + (neg ? 1 : 0), &end, 16);
            if (end == cstr || *end != '\0') return false;
            std::int64_t v = static_cast<std::int64_t>(uv);
            out = Value::integer(neg ? -v : v);
            return true;
        }
        long long v = std::strtoll(cstr, &end, 10);
        if (*end == '\0' && errno != ERANGE) {
            out = Value::integer(static_cast<std::int64_t>(v));
            return true;
        }
        // Overflowed decimal integer -> fall through to float.
    }
    // Float (handles hex floats via strtod too).
    errno = 0;
    double d = std::strtod(cstr, &end);
    if (end == cstr || *end != '\0') return false;
    out = Value::number(d);
    return true;
}

}  // namespace lua
