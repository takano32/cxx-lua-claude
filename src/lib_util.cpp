// lib_util.cpp — shared argument-checking helpers for the standard library.
#include "lua/lib.hpp"
#include "lua/numparse.hpp"

namespace lua::lib {

void arg_error(Interpreter& I, int n, const char* fname,
               const std::string& extra) {
    // Prefer the running C function's registered (qualified) name, e.g.
    // "math.fmod", matching Lua's luaL_argerror.
    std::string name = I.current_cfunc_name();
    if (name.empty()) name = fname;
    I.raise_lib("bad argument #" + std::to_string(n) + " to '" + name + "' (" +
                extra + ")");
}

void type_arg_error(Interpreter& I, int n, const char* fname,
                    const char* expected, const Value& got) {
    arg_error(I, n, fname,
              std::string(expected) + " expected, got " +
                  (got.is_nil() ? "no value" : got.type_name()));
}

const std::string& check_string(Interpreter& I, std::vector<Value>& a, int n,
                                const char* fname) {
    Value v = arg(a, n);
    if (v.is_string()) return a[static_cast<std::size_t>(n - 1)].as_string();
    // Like luaL_checkstring: numbers are coerced to strings in place, so the
    // returned reference stays valid and callers transparently accept numbers.
    if (v.is_number()) {
        a[static_cast<std::size_t>(n - 1)] = Value::str(I.tostring(v));
        return a[static_cast<std::size_t>(n - 1)].as_string();
    }
    type_arg_error(I, n, fname, "string", v);
}

std::string check_string_coerce(Interpreter& I, std::vector<Value>& a, int n,
                                const char* fname) {
    Value v = arg(a, n);
    if (v.is_string()) return v.as_string();
    if (v.is_number()) {
        // Reuse interpreter formatting for numbers.
        return I.tostring(v);
    }
    type_arg_error(I, n, fname, "string", v);
}

std::int64_t check_integer(Interpreter& I, std::vector<Value>& a, int n,
                           const char* fname) {
    Value v = arg(a, n);
    std::int64_t out;
    if (I.to_integer(v, out)) return out;
    if (v.is_number())
        arg_error(I, n, fname, "number has no integer representation");
    type_arg_error(I, n, fname, "number", v);
}

double check_number(Interpreter& I, std::vector<Value>& a, int n,
                    const char* fname) {
    Value v = arg(a, n);
    Value num;
    if (I.to_number(v, num)) return num.to_number_double();
    type_arg_error(I, n, fname, "number", v);
}

TableRef check_table(Interpreter& I, std::vector<Value>& a, int n,
                     const char* fname) {
    Value v = arg(a, n);
    if (!v.is_table()) type_arg_error(I, n, fname, "table", v);
    return v.as_table();
}

std::int64_t opt_integer(Interpreter& I, std::vector<Value>& a, int n,
                         const char* fname, std::int64_t def) {
    Value v = arg(a, n);
    if (v.is_nil()) return def;
    return check_integer(I, a, n, fname);
}

double opt_number(Interpreter& I, std::vector<Value>& a, int n,
                  const char* fname, double def) {
    Value v = arg(a, n);
    if (v.is_nil()) return def;
    return check_number(I, a, n, fname);
}

}  // namespace lua::lib
