// lib_string.cpp — the string library, including Lua pattern matching.
//
// The pattern-matching engine is a faithful port of Lua's lstrlib.c, working
// over std::string via raw char pointers.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

// ---------------------------------------------------------------------------
// Pattern matching
// ---------------------------------------------------------------------------
namespace {

constexpr int kMaxCaptures = 32;
constexpr char kLEsc = '%';
constexpr int kCapUnfinished = -1;
constexpr int kCapPosition = -2;

struct MatchState {
    const char* src_init;
    const char* src_end;
    const char* p_end;
    Interpreter* I;
    int level = 0;
    int matchdepth = 200;
    struct {
        const char* init;
        ptrdiff_t len;
    } capture[kMaxCaptures];
};

[[noreturn]] void pattern_error(MatchState* ms, const std::string& msg) {
    ms->I->raise_lib(msg);
}

int check_capture(MatchState* ms, int l) {
    l -= '1';
    if (l < 0 || l >= ms->level || ms->capture[l].len == kCapUnfinished)
        pattern_error(ms, "invalid capture index %" + std::to_string(l + 1));
    return l;
}

int capture_to_close(MatchState* ms) {
    int level = ms->level - 1;
    for (; level >= 0; level--)
        if (ms->capture[level].len == kCapUnfinished) return level;
    pattern_error(ms, "invalid pattern capture");
}

const char* classEnd(MatchState* ms, const char* p) {
    switch (*p++) {
        case kLEsc:
            if (p == ms->p_end)
                pattern_error(ms, "malformed pattern (ends with '%')");
            return p + 1;
        case '[':
            if (*p == '^') p++;
            do {
                if (p == ms->p_end)
                    pattern_error(ms, "malformed pattern (missing ']')");
                if (*(p++) == kLEsc && p < ms->p_end) p++;
            } while (*p != ']');
            return p + 1;
        default:
            return p;
    }
}

bool match_class(int c, int cl) {
    bool res;
    switch (std::tolower(cl)) {
        case 'a': res = std::isalpha(c); break;
        case 'c': res = std::iscntrl(c); break;
        case 'd': res = std::isdigit(c); break;
        case 'g': res = std::isgraph(c); break;
        case 'l': res = std::islower(c); break;
        case 'p': res = std::ispunct(c); break;
        case 's': res = std::isspace(c); break;
        case 'u': res = std::isupper(c); break;
        case 'w': res = std::isalnum(c); break;
        case 'x': res = std::isxdigit(c); break;
        default:
            return cl == c;
    }
    if (std::isupper(cl)) res = !res;
    return res;
}

bool matchbracketclass(int c, const char* p, const char* ec) {
    bool sig = true;
    if (*(p + 1) == '^') {
        sig = false;
        p++;
    }
    while (++p < ec) {
        if (*p == kLEsc) {
            p++;
            if (match_class(c, (unsigned char)*p)) return sig;
        } else if (*(p + 1) == '-' && (p + 2 < ec)) {
            p += 2;
            if ((unsigned char)*(p - 2) <= c && c <= (unsigned char)*p)
                return sig;
        } else if ((unsigned char)*p == c) {
            return sig;
        }
    }
    return !sig;
}

bool singlematch(MatchState* ms, const char* s, const char* p,
                 const char* ep) {
    if (s >= ms->src_end) return false;
    int c = (unsigned char)*s;
    switch (*p) {
        case '.': return true;
        case kLEsc: return match_class(c, (unsigned char)*(p + 1));
        case '[': return matchbracketclass(c, p, ep - 1);
        default: return (unsigned char)*p == c;
    }
}

const char* match(MatchState* ms, const char* s, const char* p);

const char* matchbalance(MatchState* ms, const char* s, const char* p) {
    if (p >= ms->p_end - 1)
        pattern_error(ms, "missing arguments to '%b' in pattern");
    if (*s != *p) return nullptr;
    int b = *p, e = *(p + 1), cont = 1;
    while (++s < ms->src_end) {
        if (*s == e) {
            if (--cont == 0) return s + 1;
        } else if (*s == b) {
            cont++;
        }
    }
    return nullptr;
}

const char* max_expand(MatchState* ms, const char* s, const char* p,
                       const char* ep) {
    ptrdiff_t i = 0;
    while (singlematch(ms, s + i, p, ep)) i++;
    while (i >= 0) {
        const char* res = match(ms, s + i, ep + 1);
        if (res) return res;
        i--;
    }
    return nullptr;
}

const char* min_expand(MatchState* ms, const char* s, const char* p,
                       const char* ep) {
    for (;;) {
        const char* res = match(ms, s, ep + 1);
        if (res != nullptr) return res;
        if (singlematch(ms, s, p, ep))
            s++;
        else
            return nullptr;
    }
}

const char* start_capture(MatchState* ms, const char* s, const char* p,
                          int what) {
    int level = ms->level;
    if (level >= kMaxCaptures) pattern_error(ms, "too many captures");
    ms->capture[level].len = what;
    ms->capture[level].init = s;
    ms->level = level + 1;
    const char* res = match(ms, s, p);
    if (res == nullptr) ms->level--;
    return res;
}

const char* end_capture(MatchState* ms, const char* s, const char* p) {
    int l = capture_to_close(ms);
    ms->capture[l].len = s - ms->capture[l].init;
    const char* res = match(ms, s, p);
    if (res == nullptr) ms->capture[l].len = kCapUnfinished;
    return res;
}

const char* match_capture(MatchState* ms, const char* s, int l) {
    l = check_capture(ms, l);
    size_t len = ms->capture[l].len;
    if ((size_t)(ms->src_end - s) >= len &&
        std::memcmp(ms->capture[l].init, s, len) == 0)
        return s + len;
    return nullptr;
}

const char* match(MatchState* ms, const char* s, const char* p) {
    // Faithful port of Lua's match(): `goto init` becomes `continue` (the loop
    // top is right after the matchdepth check), `goto dflt` becomes leaving the
    // pattern-element `handled` flag false so the default class handler runs.
    if (ms->matchdepth-- == 0) pattern_error(ms, "pattern too complex");
    while (p != ms->p_end) {
        bool loop = false;      // emulate `goto init`
        bool handled = false;   // false => fall through to default class match
        char pc = *p;
        if (pc == '(') {
            if (*(p + 1) == ')')
                s = start_capture(ms, s, p + 2, kCapPosition);
            else
                s = start_capture(ms, s, p + 1, kCapUnfinished);
            handled = true;
        } else if (pc == ')') {
            s = end_capture(ms, s, p + 1);
            handled = true;
        } else if (pc == '$' && (p + 1) == ms->p_end) {
            s = (s == ms->src_end) ? s : nullptr;
            handled = true;
        } else if (pc == kLEsc) {
            char e = *(p + 1);
            if (e == 'b') {
                s = matchbalance(ms, s, p + 2);
                if (s != nullptr) {
                    p += 4;
                    loop = true;
                }
                handled = true;
            } else if (e == 'f') {
                p += 2;
                if (*p != '[')
                    pattern_error(ms, "missing '[' after '%f' in pattern");
                const char* ep = classEnd(ms, p);
                int previous =
                    (s == ms->src_init) ? '\0' : (unsigned char)*(s - 1);
                int current = (s == ms->src_end) ? '\0' : (unsigned char)*s;
                if (!matchbracketclass(previous, p, ep - 1) &&
                    matchbracketclass(current, p, ep - 1)) {
                    p = ep;
                    loop = true;
                } else {
                    s = nullptr;
                }
                handled = true;
            } else if (std::isdigit((unsigned char)e)) {
                s = match_capture(ms, s, (unsigned char)e);
                if (s != nullptr) {
                    p += 2;
                    loop = true;
                }
                handled = true;
            }
            // other escapes fall through to default (treated as a class)
        }

        if (!handled) {
            const char* ep = classEnd(ms, p);
            if (!singlematch(ms, s, p, ep)) {
                if (*ep == '*' || *ep == '?' || *ep == '-') {
                    p = ep + 1;
                    loop = true;
                } else {
                    s = nullptr;
                }
            } else {
                switch (*ep) {
                    case '?': {
                        const char* res = match(ms, s + 1, ep + 1);
                        if (res != nullptr)
                            s = res;
                        else {
                            p = ep + 1;
                            loop = true;
                        }
                        break;
                    }
                    case '+':
                        s = max_expand(ms, s + 1, p, ep);
                        break;
                    case '*':
                        s = max_expand(ms, s, p, ep);
                        break;
                    case '-':
                        s = min_expand(ms, s, p, ep);
                        break;
                    default:
                        s++;
                        p = ep;
                        loop = true;
                        break;
                }
            }
        }

        if (loop) continue;
        ms->matchdepth++;
        return s;
    }
    ms->matchdepth++;
    return s;
}

// Push one capture (index i) as a Value.
Value get_one_capture(MatchState* ms, int i, const char* s, const char* e) {
    if (i >= ms->level) {
        if (i == 0)  // whole match
            return Value::str(std::string(s, e - s));
        pattern_error(ms, "invalid capture index %" + std::to_string(i + 1));
    }
    ptrdiff_t l = ms->capture[i].len;
    if (l == kCapUnfinished) pattern_error(ms, "unfinished capture");
    if (l == kCapPosition)
        return Value::integer(ms->capture[i].init - ms->src_init + 1);
    return Value::str(std::string(ms->capture[i].init, l));
}

void push_captures(MatchState* ms, const char* s, const char* e,
                   std::vector<Value>& out) {
    int nlevels = (ms->level == 0 && s != nullptr) ? 1 : ms->level;
    for (int i = 0; i < nlevels; i++) out.push_back(get_one_capture(ms, i, s, e));
}

// Translate a 1-based (possibly negative) string position to 0-based.
std::int64_t posrelat(std::int64_t pos, std::size_t len) {
    if (pos >= 0) return pos;
    if ((std::size_t)(-pos) > len) return 0;
    return (std::int64_t)len + pos + 1;
}

}  // namespace

// ---------------------------------------------------------------------------
// Simple string functions
// ---------------------------------------------------------------------------
static std::vector<Value> s_len(Interpreter& I, std::vector<Value>& a) {
    const std::string& s = lib::check_string(I, a, 1, "len");
    return {Value::integer((std::int64_t)s.size())};
}

static std::vector<Value> s_sub(Interpreter& I, std::vector<Value>& a) {
    const std::string& s = lib::check_string(I, a, 1, "sub");
    std::int64_t len = (std::int64_t)s.size();
    std::int64_t i = posrelat(lib::opt_integer(I, a, 2, "sub", 1), s.size());
    std::int64_t j = posrelat(lib::opt_integer(I, a, 3, "sub", -1), s.size());
    if (i < 1) i = 1;
    if (j > len) j = len;
    if (i > j) return {Value::str("")};
    return {Value::str(s.substr((std::size_t)(i - 1), (std::size_t)(j - i + 1)))};
}

static std::vector<Value> s_upper(Interpreter& I, std::vector<Value>& a) {
    std::string s = lib::check_string(I, a, 1, "upper");
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return {Value::str(std::move(s))};
}

static std::vector<Value> s_lower(Interpreter& I, std::vector<Value>& a) {
    std::string s = lib::check_string(I, a, 1, "lower");
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return {Value::str(std::move(s))};
}

static std::vector<Value> s_rep(Interpreter& I, std::vector<Value>& a) {
    const std::string& s = lib::check_string(I, a, 1, "rep");
    std::int64_t n = lib::check_integer(I, a, 2, "rep");
    std::string sep = arg(a, 3).is_nil()
                          ? ""
                          : lib::check_string(I, a, 3, "rep");
    if (n <= 0) return {Value::str("")};
    std::string out;
    out.reserve((s.size() + sep.size()) * (std::size_t)n);
    for (std::int64_t i = 0; i < n; ++i) {
        if (i) out += sep;
        out += s;
    }
    return {Value::str(std::move(out))};
}

static std::vector<Value> s_reverse(Interpreter& I, std::vector<Value>& a) {
    std::string s = lib::check_string(I, a, 1, "reverse");
    std::reverse(s.begin(), s.end());
    return {Value::str(std::move(s))};
}

static std::vector<Value> s_byte(Interpreter& I, std::vector<Value>& a) {
    const std::string& s = lib::check_string(I, a, 1, "byte");
    std::int64_t i = posrelat(lib::opt_integer(I, a, 2, "byte", 1), s.size());
    std::int64_t j = posrelat(lib::opt_integer(I, a, 3, "byte", i), s.size());
    if (i < 1) i = 1;
    if (j > (std::int64_t)s.size()) j = (std::int64_t)s.size();
    std::vector<Value> out;
    for (std::int64_t k = i; k <= j; ++k)
        out.push_back(Value::integer((unsigned char)s[(std::size_t)(k - 1)]));
    return out;
}

static std::vector<Value> s_char(Interpreter& I, std::vector<Value>& a) {
    std::string out;
    for (std::size_t i = 0; i < a.size(); ++i) {
        std::int64_t c = lib::check_integer(I, a, (int)i + 1, "char");
        if (c < 0 || c > 255)
            lib::arg_error(I, (int)i + 1, "char", "value out of range");
        out.push_back((char)c);
    }
    return {Value::str(std::move(out))};
}

// ---------------------------------------------------------------------------
// string.format
// ---------------------------------------------------------------------------
static std::vector<Value> s_format(Interpreter& I, std::vector<Value>& a) {
    const std::string& fmt = lib::check_string(I, a, 1, "format");
    std::string out;
    int argn = 1;
    std::size_t i = 0;
    while (i < fmt.size()) {
        char c = fmt[i++];
        if (c != '%') {
            out.push_back(c);
            continue;
        }
        if (i < fmt.size() && fmt[i] == '%') {
            out.push_back('%');
            ++i;
            continue;
        }
        // Parse a format directive: flags, width, precision, conversion.
        std::string spec = "%";
        while (i < fmt.size() &&
               std::strchr("-+ #0", fmt[i]) != nullptr) {
            spec.push_back(fmt[i++]);
        }
        while (i < fmt.size() && std::isdigit((unsigned char)fmt[i]))
            spec.push_back(fmt[i++]);
        if (i < fmt.size() && fmt[i] == '.') {
            spec.push_back(fmt[i++]);
            while (i < fmt.size() && std::isdigit((unsigned char)fmt[i]))
                spec.push_back(fmt[i++]);
        }
        if (i >= fmt.size()) I.raise_lib("invalid conversion '%' to 'format'");
        char conv = fmt[i++];
        ++argn;
        if (argn > static_cast<int>(a.size()))
            lib::arg_error(I, argn, "format", "no value");
        char buf[256];
        switch (conv) {
            case 'd':
            case 'i': {
                std::int64_t v = lib::check_integer(I, a, argn, "format");
                spec.insert(spec.size(), "ll");
                spec.push_back(conv == 'i' ? 'd' : conv);
                std::snprintf(buf, sizeof(buf), spec.c_str(), (long long)v);
                out += buf;
                break;
            }
            case 'u':
            case 'o':
            case 'x':
            case 'X': {
                std::int64_t v = lib::check_integer(I, a, argn, "format");
                spec.insert(spec.size(), "ll");
                spec.push_back(conv);
                std::snprintf(buf, sizeof(buf), spec.c_str(),
                              (unsigned long long)v);
                out += buf;
                break;
            }
            case 'c': {
                std::int64_t v = lib::check_integer(I, a, argn, "format");
                spec.push_back('c');
                int len = std::snprintf(buf, sizeof(buf), spec.c_str(), (int)v);
                if (len < 0) len = 0;
                if (len > static_cast<int>(sizeof(buf))) len = sizeof(buf);
                out.append(buf, static_cast<std::size_t>(len));
                break;
            }
            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G':
            case 'a':
            case 'A': {
                double v = lib::check_number(I, a, argn, "format");
                spec.push_back(conv);
                std::snprintf(buf, sizeof(buf), spec.c_str(), v);
                out += buf;
                break;
            }
            case 's': {
                std::string s = I.tostring(arg(a, argn));
                spec.push_back('s');
                if (spec == "%s") {
                    out += s;
                } else {
                    std::vector<char> dyn(s.size() + 256);
                    std::snprintf(dyn.data(), dyn.size(), spec.c_str(),
                                  s.c_str());
                    out += dyn.data();
                }
                break;
            }
            case 'q': {
                Value v = arg(a, argn);
                if (v.is_string()) {
                    // Mirror Lua's addquoted(): '"' '\\' '\n' become a
                    // backslash followed by the character itself; other control
                    // characters become \d or \ddd (3 digits if the next char
                    // is a digit).
                    const std::string& s = v.as_string();
                    out.push_back('"');
                    for (std::size_t k = 0; k < s.size(); ++k) {
                        unsigned char ch = (unsigned char)s[k];
                        if (ch == '"' || ch == '\\' || ch == '\n') {
                            out.push_back('\\');
                            out.push_back((char)ch);
                        } else if (std::iscntrl(ch)) {
                            char tmp[8];
                            bool next_digit =
                                (k + 1 < s.size()) &&
                                std::isdigit((unsigned char)s[k + 1]);
                            std::snprintf(tmp, sizeof(tmp),
                                          next_digit ? "\\%03d" : "\\%d",
                                          (int)ch);
                            out += tmp;
                        } else {
                            out.push_back((char)ch);
                        }
                    }
                    out.push_back('"');
                } else if (v.is_integer()) {
                    std::int64_t n = v.as_integer();
                    // mininteger has no decimal literal form (its negation
                    // overflows), so Lua emits it in hexadecimal.
                    if (n == INT64_MIN) {
                        char tmp[32];
                        std::snprintf(tmp, sizeof(tmp), "0x%llx",
                                      (unsigned long long)n);
                        out += tmp;
                    } else {
                        out += std::to_string(n);
                    }
                } else if (v.is_float()) {
                    double d = v.as_float();
                    char tmp[48];
                    if (d == HUGE_VAL) {
                        out += "1e9999";
                    } else if (d == -HUGE_VAL) {
                        out += "-1e9999";
                    } else if (d != d) {
                        out += "(0/0)";
                    } else {
                        std::snprintf(tmp, sizeof(tmp), "%a", d);
                        out += tmp;  // hexadecimal float reads back exactly
                    }
                } else if (v.is_nil()) {
                    out += "nil";
                } else if (v.is_boolean()) {
                    out += v.as_boolean() ? "true" : "false";
                } else {
                    I.raise_lib("value has no literal form");
                }
                break;
            }
            default:
                I.raise_lib(std::string("invalid conversion '%") + conv +
                            "' to 'format'");
        }
    }
    return {Value::str(std::move(out))};
}

// ---------------------------------------------------------------------------
// Pattern-based functions: find, match, gmatch, gsub
// ---------------------------------------------------------------------------
static void prepare_state(MatchState* ms, Interpreter& I, const std::string& s,
                          const std::string& p) {
    ms->I = &I;
    ms->src_init = s.data();
    ms->src_end = s.data() + s.size();
    ms->p_end = p.data() + p.size();
    ms->level = 0;
    ms->matchdepth = 200;
}

static bool nospecials(const std::string& p) {
    return p.find_first_of("^$*+?.([%-") == std::string::npos;
}

static std::vector<Value> str_find_aux(Interpreter& I, std::vector<Value>& a,
                                       bool find) {
    const std::string& s = lib::check_string(I, a, 1, find ? "find" : "match");
    const std::string& p = lib::check_string(I, a, 2, find ? "find" : "match");
    std::int64_t init = posrelat(lib::opt_integer(I, a, 3, "find", 1), s.size());
    if (init < 1) init = 1;
    if (init > (std::int64_t)s.size() + 1) return {Value::nil()};
    std::size_t start = (std::size_t)(init - 1);

    if (find && (arg(a, 4).truthy() || nospecials(p))) {
        // plain find
        std::size_t found = s.find(p, start);
        if (found == std::string::npos) return {Value::nil()};
        return {Value::integer((std::int64_t)found + 1),
                Value::integer((std::int64_t)(found + p.size()))};
    }

    MatchState ms;
    prepare_state(&ms, I, s, p);
    const char* sp = s.data() + start;
    const char* pp = p.data();
    bool anchor = (!p.empty() && p[0] == '^');
    if (anchor) pp++;
    do {
        ms.level = 0;
        ms.matchdepth = 200;
        const char* e = match(&ms, sp, pp);
        if (e != nullptr) {
            std::vector<Value> out;
            if (find) {
                out.push_back(Value::integer(sp - s.data() + 1));
                out.push_back(Value::integer(e - s.data()));
                push_captures(&ms, nullptr, nullptr, out);  // only explicit
            } else {
                push_captures(&ms, sp, e, out);
            }
            return out;
        }
    } while (sp++ < ms.src_end && !anchor);
    return {Value::nil()};
}

static std::vector<Value> s_find(Interpreter& I, std::vector<Value>& a) {
    return str_find_aux(I, a, true);
}
static std::vector<Value> s_match(Interpreter& I, std::vector<Value>& a) {
    return str_find_aux(I, a, false);
}

static std::vector<Value> s_gmatch(Interpreter& I, std::vector<Value>& a) {
    // Capture s and p by value into the iterator closure.
    auto s = std::make_shared<std::string>(lib::check_string(I, a, 1, "gmatch"));
    auto p = std::make_shared<std::string>(lib::check_string(I, a, 2, "gmatch"));
    // Optional 1-based init position (Lua 5.4+); clamp into [0, len].
    std::int64_t init = posrelat(lib::opt_integer(I, a, 3, "gmatch", 1),
                                 s->size());
    if (init < 1) init = 1;
    if (init > static_cast<std::int64_t>(s->size()) + 1)
        init = static_cast<std::int64_t>(s->size()) + 1;
    auto pos = std::make_shared<std::size_t>(static_cast<std::size_t>(init - 1));
    auto lastmatch = std::make_shared<std::ptrdiff_t>(-1);  // -1 == none

    Value iter = I.make_function(
        "gmatch_iter",
        [s, p, pos, lastmatch](Interpreter& I2,
                               std::vector<Value>&) -> std::vector<Value> {
            MatchState ms;
            prepare_state(&ms, I2, *s, *p);
            const char* pp = p->data();
            for (const char* sp = s->data() + *pos; sp <= ms.src_end; sp++) {
                ms.level = 0;
                ms.matchdepth = 200;
                const char* e = match(&ms, sp, pp);
                if (e != nullptr &&
                    (*lastmatch < 0 || e != s->data() + *lastmatch)) {
                    *pos = static_cast<std::size_t>(e - s->data());
                    *lastmatch = e - s->data();
                    std::vector<Value> out;
                    push_captures(&ms, sp, e, out);
                    return out;
                }
            }
            return {Value::nil()};
        });
    return {iter};
}

static void add_value(MatchState* ms, std::string& out, const char* s,
                      const char* e, const Value& repl, Interpreter& I) {
    if (repl.is_string() || repl.is_number()) {
        std::string r = repl.is_string() ? repl.as_string() : I.tostring(repl);
        for (std::size_t i = 0; i < r.size(); ++i) {
            if (r[i] != kLEsc) {
                out.push_back(r[i]);
            } else {
                ++i;
                if (i >= r.size()) {
                    I.raise_lib("invalid use of '%' in replacement string");
                } else if (r[i] == kLEsc) {
                    out.push_back(kLEsc);
                } else if (r[i] == '0') {
                    out.append(s, e - s);
                } else if (std::isdigit((unsigned char)r[i])) {
                    Value cap = get_one_capture(ms, r[i] - '1', s, e);
                    out += cap.is_string() ? cap.as_string() : I.tostring(cap);
                } else {
                    I.raise_lib("invalid use of '%' in replacement string");
                }
            }
        }
        return;
    }
    // function or table replacement
    Value res;
    if (repl.is_function()) {
        std::vector<Value> caps;
        push_captures(ms, s, e, caps);
        std::vector<Value> r = I.call(repl, std::move(caps));
        res = r.empty() ? Value::nil() : r[0];
    } else if (repl.is_table()) {
        Value key = get_one_capture(ms, 0, s, e);
        res = I.index(repl, key);
    }
    if (!res.truthy()) {
        out.append(s, e - s);  // keep original
    } else if (res.is_string() || res.is_number()) {
        out += res.is_string() ? res.as_string() : I.tostring(res);
    } else {
        I.raise_lib("invalid replacement value (a " +
                    std::string(res.type_name()) + ")");
    }
}

static std::vector<Value> s_gsub(Interpreter& I, std::vector<Value>& a) {
    std::string s = lib::check_string(I, a, 1, "gsub");
    std::string p = lib::check_string(I, a, 2, "gsub");
    Value repl = arg(a, 3);
    if (!(repl.is_string() || repl.is_number() || repl.is_function() ||
          repl.is_table()))
        lib::arg_error(I, 3, "gsub", "string/function/table expected");
    // Default maximum = len+1 (matches Lua, permitting the trailing empty
    // match); an explicit count is used verbatim (negative => no replacements).
    std::int64_t max_s = arg(a, 4).is_nil()
                             ? static_cast<std::int64_t>(s.size()) + 1
                             : lib::check_integer(I, a, 4, "gsub");

    MatchState ms;
    prepare_state(&ms, I, s, p);
    const char* pp = p.data();
    bool anchor = (!p.empty() && p[0] == '^');
    if (anchor) pp++;

    std::string out;
    const char* src = s.data();
    const char* lastmatch = nullptr;  // end of the previous match
    std::int64_t count = 0;
    while (count < max_s) {
        ms.level = 0;
        ms.matchdepth = 200;
        const char* e = match(&ms, src, pp);
        if (e != nullptr && e != lastmatch) {  // non-repeated match?
            count++;
            add_value(&ms, out, src, e, repl, I);
            src = lastmatch = e;
        } else if (src < ms.src_end) {  // otherwise skip one character
            out.push_back(*src++);
        } else {
            break;
        }
        if (anchor) break;
    }
    out.append(src, ms.src_end - src);
    return {Value::str(std::move(out)), Value::integer(count)};
}

void open_string(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("string.") + name, std::move(fn)));
    };
    reg("len", s_len);
    reg("sub", s_sub);
    reg("upper", s_upper);
    reg("lower", s_lower);
    reg("rep", s_rep);
    reg("reverse", s_reverse);
    reg("byte", s_byte);
    reg("char", s_char);
    reg("format", s_format);
    reg("find", s_find);
    reg("match", s_match);
    reg("gmatch", s_gmatch);
    reg("gsub", s_gsub);
    I.set_global("string", Value::table(m));

    // Set up the shared string metatable so ("x"):upper() works.
    TableRef mt = I.new_table();
    mt->set(Value::str("__index"), Value::table(m));
    I.string_metatable = mt;
}

}  // namespace lua
