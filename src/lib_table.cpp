// lib_table.cpp — the table library.
#include <algorithm>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

static std::vector<Value> t_insert(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "insert");
    std::int64_t n = t->length();
    if (a.size() == 2) {
        t->set(Value::integer(n + 1), a[1]);
    } else if (a.size() == 3) {
        std::int64_t pos = lib::check_integer(I, a, 2, "insert");
        if (pos < 1 || pos > n + 1)
            lib::arg_error(I, 2, "insert", "position out of bounds");
        for (std::int64_t i = n + 1; i > pos; --i)
            t->set(Value::integer(i), t->get(Value::integer(i - 1)));
        t->set(Value::integer(pos), a[2]);
    } else {
        I.raise_lib("wrong number of arguments to 'insert'");
    }
    return {};
}

static std::vector<Value> t_remove(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "remove");
    std::int64_t n = t->length();
    std::int64_t pos = lib::opt_integer(I, a, 2, "remove", n);
    if (n == 0 && (a.size() < 2)) return {Value::nil()};
    if (n + 1 == pos) {  // allowed: remove at n+1
        Value v = t->get(Value::integer(pos));
        t->set(Value::integer(pos), Value::nil());
        return {v};
    }
    if (n > 0 && (pos < 1 || pos > n + 1))
        lib::arg_error(I, 2, "remove", "position out of bounds");
    Value removed = t->get(Value::integer(pos));
    for (std::int64_t i = pos; i < n; ++i)
        t->set(Value::integer(i), t->get(Value::integer(i + 1)));
    t->set(Value::integer(n), Value::nil());
    return {removed};
}

static std::vector<Value> t_concat(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "concat");
    std::string sep = arg(a, 2).is_nil()
                          ? ""
                          : lib::check_string_coerce(I, a, 2, "concat");
    std::int64_t i = lib::opt_integer(I, a, 3, "concat", 1);
    std::int64_t j = lib::opt_integer(I, a, 4, "concat", t->length());
    std::string out;
    for (std::int64_t k = i; k <= j; ++k) {
        Value v = t->get(Value::integer(k));
        if (v.is_string())
            out += v.as_string();
        else if (v.is_number())
            out += I.tostring(v);
        else
            I.raise_lib("invalid value (" + std::string(v.type_name()) +
                        ") at index " + std::to_string(k) +
                        " in table for 'concat'");
        if (k < j) out += sep;
    }
    return {Value::str(out)};
}

static std::vector<Value> t_unpack(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "unpack");
    std::int64_t i = lib::opt_integer(I, a, 2, "unpack", 1);
    std::int64_t j = lib::opt_integer(I, a, 3, "unpack", t->length());
    std::vector<Value> out;
    if (i > j) return out;
    if (j - i >= 10000000) I.raise_lib("too many results to unpack");
    for (std::int64_t k = i; k <= j; ++k) out.push_back(t->get(Value::integer(k)));
    return out;
}

static std::vector<Value> t_pack(Interpreter& I, std::vector<Value>& a) {
    TableRef t = I.new_table();
    for (std::size_t i = 0; i < a.size(); ++i)
        t->set(Value::integer((std::int64_t)i + 1), a[i]);
    t->set(Value::str("n"), Value::integer((std::int64_t)a.size()));
    return {Value::table(t)};
}

static std::vector<Value> t_move(Interpreter& I, std::vector<Value>& a) {
    Value a1 = arg(a, 1);
    if (!a1.is_table()) lib::type_arg_error(I, 1, "move", "table", a1);
    std::int64_t f = lib::check_integer(I, a, 2, "move");
    std::int64_t e = lib::check_integer(I, a, 3, "move");
    std::int64_t t = lib::check_integer(I, a, 4, "move");
    Value a2 = arg(a, 5).is_nil() ? a1 : arg(a, 5);
    if (!a2.is_table()) lib::type_arg_error(I, 5, "move", "table", a2);
    if (e >= f) {
        std::int64_t n = e - f + 1;
        // Copy forward unless the ranges overlap with the destination after the
        // source within the same table, in which case copy backward.
        bool same = (a1.as_table() == a2.as_table());
        if (t > e || t <= f || !same) {
            for (std::int64_t i = 0; i < n; ++i)
                I.set_index(a2, Value::integer(t + i),
                            I.index(a1, Value::integer(f + i)));
        } else {
            for (std::int64_t i = n - 1; i >= 0; --i)
                I.set_index(a2, Value::integer(t + i),
                            I.index(a1, Value::integer(f + i)));
        }
    }
    return {a2};
}

static std::vector<Value> t_sort(Interpreter& I, std::vector<Value>& a) {
    TableRef t = lib::check_table(I, a, 1, "sort");
    Value comp = arg(a, 2);
    std::int64_t n = t->length();
    std::vector<Value> elems;
    elems.reserve((std::size_t)n);
    for (std::int64_t k = 1; k <= n; ++k) elems.push_back(t->get(Value::integer(k)));

    bool has_comp = !comp.is_nil();
    if (has_comp) {
        std::sort(elems.begin(), elems.end(),
                  [&](const Value& x, const Value& y) -> bool {
                      std::vector<Value> r = I.call(comp, {x, y});
                      return !r.empty() && r[0].truthy();
                  });
    } else {
        std::sort(elems.begin(), elems.end(),
                  [&](const Value& x, const Value& y) {
                      // default: use interpreter's < semantics
                      // (numbers/strings); other types raise.
                      if (x.is_number() && y.is_number())
                          return x.to_number_double() < y.to_number_double();
                      if (x.is_string() && y.is_string())
                          return x.as_string() < y.as_string();
                      I.raise_lib("attempt to compare two " +
                              std::string(x.type_name()) + " values");
                  });
    }
    for (std::int64_t k = 1; k <= n; ++k)
        t->set(Value::integer(k), elems[(std::size_t)k - 1]);
    return {};
}

void open_table(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("table.") + name, std::move(fn)));
    };
    reg("insert", t_insert);
    reg("remove", t_remove);
    reg("concat", t_concat);
    reg("unpack", t_unpack);
    reg("pack", t_pack);
    reg("move", t_move);
    reg("sort", t_sort);
    I.set_global("table", Value::table(m));
    // Lua 5.1 compatibility alias.
    I.set_global("unpack", m->get(Value::str("unpack")));
}

}  // namespace lua
