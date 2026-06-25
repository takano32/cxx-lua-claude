// lib_base.cpp — the base library (global functions).
#include <cstdio>

#include "lua/lib.hpp"
#include "lua/numparse.hpp"

namespace lua {

using lib::arg;

static std::vector<Value> l_print(Interpreter& I, std::vector<Value>& a) {
    std::string out;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (i) out.push_back('\t');
        out += I.tostring(a[i]);
    }
    out.push_back('\n');
    std::fputs(out.c_str(), stdout);
    return {};
}

static std::vector<Value> l_type(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) lib::arg_error(I, 1, "type", "value expected");
    return {Value::str(std::string(a[0].type_name()))};
}

static std::vector<Value> l_tostring(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) lib::arg_error(I, 1, "tostring", "value expected");
    return {Value::str(I.tostring(a[0]))};
}

static std::vector<Value> l_tonumber(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    Value base = arg(a, 2);
    if (base.is_nil()) {
        Value out;
        if (I.to_number(v, out)) return {out};
        return {Value::nil()};
    }
    // With an explicit base, the value must be a string.
    std::int64_t b = lib::check_integer(I, a, 2, "tonumber");
    if (b < 2 || b > 36) lib::arg_error(I, 2, "tonumber", "base out of range");
    if (!v.is_string())
        lib::type_arg_error(I, 1, "tonumber", "string", v);
    std::string s = v.as_string();
    // trim
    std::size_t i = 0, j = s.size();
    while (i < j && std::isspace((unsigned char)s[i])) ++i;
    while (j > i && std::isspace((unsigned char)s[j - 1])) --j;
    if (i == j) return {Value::nil()};
    bool neg = false;
    if (s[i] == '+' || s[i] == '-') {
        neg = (s[i] == '-');
        ++i;
    }
    std::int64_t result = 0;
    bool any = false;
    for (; i < j; ++i) {
        char c = std::tolower((unsigned char)s[i]);
        int digit;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'z')
            digit = c - 'a' + 10;
        else
            return {Value::nil()};
        if (digit >= b) return {Value::nil()};
        result = result * b + digit;
        any = true;
    }
    if (!any) return {Value::nil()};
    return {Value::integer(neg ? -result : result)};
}

static std::vector<Value> l_next(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "next");
    Value k = arg(a, 2);
    const auto& array = t->array;
    const auto& hash = t->hash;

    auto first_hash = [&]() -> std::vector<Value> {
        if (!hash.empty()) {
            auto it = hash.begin();
            return {it->first, it->second};
        }
        return {Value::nil()};
    };

    if (k.is_nil()) {
        for (std::size_t idx = 0; idx < array.size(); ++idx)
            if (!array[idx].is_nil())
                return {Value::integer((std::int64_t)idx + 1), array[idx]};
        return first_hash();
    }
    Value nk = normalize_key(k);
    if (nk.is_integer()) {
        std::int64_t ik = nk.as_integer();
        if (ik >= 1 && (std::size_t)ik <= array.size()) {
            for (std::size_t j = (std::size_t)ik; j < array.size(); ++j)
                if (!array[j].is_nil())
                    return {Value::integer((std::int64_t)j + 1), array[j]};
            return first_hash();
        }
    }
    auto it = hash.find(nk);
    if (it == hash.end()) I.raise_lib("invalid key to 'next'");
    ++it;
    if (it == hash.end()) return {Value::nil()};
    return {it->first, it->second};
}

static std::vector<Value> l_pairs(Interpreter& I, std::vector<Value>& a) {
    Value t = arg(a, 1);
    // __pairs metamethod (still honored if present).
    Value mm = I.get_metamethod(t, "__pairs");
    if (!mm.is_nil()) {
        std::vector<Value> r = I.call(mm, {t});
        r.resize(3, Value::nil());
        return {r[0], r[1], r[2]};
    }
    if (!t.is_table()) lib::type_arg_error(I, 1, "pairs", "table", t);
    return {I.globals->get(Value::str("next")), t, Value::nil()};
}

static std::vector<Value> l_ipairs(Interpreter& I, std::vector<Value>& a) {
    Value t = arg(a, 1);
    if (t.is_nil()) lib::type_arg_error(I, 1, "ipairs", "table", t);
    Value iter = I.make_function("ipairs_iter",
        [](Interpreter& I2, std::vector<Value>& args) -> std::vector<Value> {
            Value tbl = arg(args, 1);
            std::int64_t i = arg(args, 2).as_integer() + 1;
            Value v = I2.index(tbl, Value::integer(i));
            if (v.is_nil()) return {Value::nil()};
            return {Value::integer(i), v};
        });
    return {iter, t, Value::integer(0)};
}

static std::vector<Value> l_select(Interpreter& I, std::vector<Value>& a) {
    Value n = arg(a, 1);
    if (n.is_string() && n.as_string() == "#")
        return {Value::integer((std::int64_t)a.size() - 1)};
    std::int64_t idx = lib::check_integer(I, a, 1, "select");
    std::int64_t nargs = (std::int64_t)a.size() - 1;
    if (idx < 0) idx = nargs + idx + 1;
    if (idx < 1) lib::arg_error(I, 1, "select", "index out of range");
    std::vector<Value> out;
    for (std::int64_t i = idx; i <= nargs; ++i) out.push_back(a[(std::size_t)i]);
    return out;
}

static std::vector<Value> l_error(Interpreter& I, std::vector<Value>& a) {
    Value msg = arg(a, 1);
    std::int64_t level = lib::opt_integer(I, a, 2, "error", 1);
    if (msg.is_string() && level > 0) {
        I.raise_value(Value::str(I.lib_where((int)level) + msg.as_string()));
    }
    I.raise_value(msg);
}

static std::vector<Value> l_assert(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.truthy()) return a;
    if (a.empty()) lib::arg_error(I, 1, "assert", "value expected");
    // assert() forwards the message to error() at level 1, so a string message
    // gets the "chunk:line: " location prefix just like error("msg").
    Value msg = a.size() >= 2 ? a[1] : Value::str("assertion failed!");
    if (msg.is_string())
        I.raise_value(Value::str(I.lib_where(1) + msg.as_string()));
    I.raise_value(msg);
}

static std::vector<Value> l_pcall(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) lib::arg_error(I, 1, "pcall", "value expected");
    Value f = a[0];
    std::vector<Value> args(a.begin() + 1, a.end());
    try {
        std::vector<Value> res = I.call(f, std::move(args));
        std::vector<Value> out;
        out.push_back(Value::boolean(true));
        for (auto& v : res) out.push_back(std::move(v));
        return out;
    } catch (LuaError& e) {
        return {Value::boolean(false), e.value};
    }
}

static std::vector<Value> l_xpcall(Interpreter& I, std::vector<Value>& a) {
    Value f = arg(a, 1);
    Value handler = arg(a, 2);
    std::vector<Value> args(a.size() > 2 ? a.begin() + 2 : a.end(), a.end());
    try {
        std::vector<Value> res = I.call(f, std::move(args));
        std::vector<Value> out;
        out.push_back(Value::boolean(true));
        for (auto& v : res) out.push_back(std::move(v));
        return out;
    } catch (LuaError& e) {
        std::vector<Value> hres = I.call(handler, {e.value});
        std::vector<Value> out;
        out.push_back(Value::boolean(false));
        for (auto& v : hres) out.push_back(std::move(v));
        return out;
    }
}

static std::vector<Value> l_setmetatable(Interpreter& I,
                                         std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "setmetatable");
    Value mt = arg(a, 2);
    if (!mt.is_nil() && !mt.is_table())
        lib::arg_error(I, 2, "setmetatable", "nil or table expected");
    if (t->metatable) {
        Value prot = t->metatable->get(Value::str("__metatable"));
        if (!prot.is_nil()) I.raise_lib("cannot change a protected metatable");
    }
    t->metatable = mt.is_nil() ? nullptr : mt.as_table();
    return {a[0]};
}

static std::vector<Value> l_getmetatable(Interpreter& I,
                                         std::vector<Value>& a) {
    Value v = arg(a, 1);
    TableRef mt = I.get_metatable(v);
    if (!mt) return {Value::nil()};
    Value prot = mt->get(Value::str("__metatable"));
    if (!prot.is_nil()) return {prot};
    return {Value::table(mt)};
}

static std::vector<Value> l_rawget(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "rawget");
    return {t->get(arg(a, 2))};
}

static std::vector<Value> l_rawset(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "rawset");
    Value k = arg(a, 2);
    if (k.is_nil()) I.raise_lib("table index is nil");
    t->set(k, arg(a, 3));
    return {a[0]};
}

static std::vector<Value> l_rawequal(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    return {Value::boolean(arg(a, 1).raw_equals(arg(a, 2)))};
}

static std::vector<Value> l_rawlen(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.is_string())
        return {Value::integer((std::int64_t)v.as_string().size())};
    if (v.is_table()) return {Value::integer(v.as_table()->length())};
    lib::arg_error(I, 1, "rawlen", "table or string expected");
}

static std::vector<Value> l_collectgarbage(Interpreter& I,
                                           std::vector<Value>& a) {
    (void)I;
    std::string opt = a.empty() || !a[0].is_string() ? "collect"
                                                      : a[0].as_string();
    if (opt == "count") return {Value::number(0.0), Value::integer(0)};
    return {Value::integer(0)};
}

static std::vector<Value> l_load(Interpreter& I, std::vector<Value>& a) {
    Value chunk = arg(a, 1);
    // Default chunk name: the source string itself for a string chunk
    // (rendered as [string "..."]), else "=(load)".
    std::string name;
    if (arg(a, 2).is_string())
        name = arg(a, 2).as_string();
    else if (chunk.is_string())
        name = chunk.as_string();
    else
        name = "=(load)";
    std::string source;
    if (chunk.is_string()) {
        source = chunk.as_string();
    } else if (chunk.is_function()) {
        // Call repeatedly to accumulate pieces until nil/empty.
        for (;;) {
            std::vector<Value> piece = I.call(chunk, {});
            if (piece.empty() || piece[0].is_nil()) break;
            if (!piece[0].is_string()) break;
            if (piece[0].as_string().empty()) break;
            source += piece[0].as_string();
        }
    } else {
        lib::type_arg_error(I, 1, "load", "string or function", chunk);
    }
    try {
        Value fn = I.compile(source, name);
        return {fn};
    } catch (const std::exception& e) {
        return {Value::nil(), Value::str(std::string(e.what()))};
    }
}

void open_base(Interpreter& I) {
    auto reg = [&](const char* name, CFunctionFn fn) {
        I.set_global(name, I.make_function(name, std::move(fn)));
    };
    reg("print", l_print);
    reg("type", l_type);
    reg("tostring", l_tostring);
    reg("tonumber", l_tonumber);
    reg("next", l_next);
    reg("pairs", l_pairs);
    reg("ipairs", l_ipairs);
    reg("select", l_select);
    reg("error", l_error);
    reg("assert", l_assert);
    reg("pcall", l_pcall);
    reg("xpcall", l_xpcall);
    reg("setmetatable", l_setmetatable);
    reg("getmetatable", l_getmetatable);
    reg("rawget", l_rawget);
    reg("rawset", l_rawset);
    reg("rawequal", l_rawequal);
    reg("rawlen", l_rawlen);
    reg("collectgarbage", l_collectgarbage);
    reg("load", l_load);

    I.set_global("_G", Value::table(I.globals));
    I.set_global("_VERSION", Value::str("Lua 5.4"));
}

}  // namespace lua
