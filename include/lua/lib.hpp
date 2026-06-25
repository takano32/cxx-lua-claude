// lib.hpp — standard library registration + shared argument helpers.
#pragma once

#include <string>
#include <vector>

#include "lua/interpreter.hpp"
#include "lua/value.hpp"

namespace lua {

// Open all standard libraries into the interpreter's globals.
void open_libs(Interpreter& I);

void open_base(Interpreter& I);
void open_string(Interpreter& I);
void open_table(Interpreter& I);
void open_math(Interpreter& I);
void open_os(Interpreter& I);
void open_io(Interpreter& I);
void open_coroutine(Interpreter& I);
void open_package(Interpreter& I);

namespace lib {

// 1-based argument access (Lua convention).
inline Value arg(std::vector<Value>& a, int n) {
    return (n >= 1 && static_cast<std::size_t>(n) <= a.size())
               ? a[static_cast<std::size_t>(n - 1)]
               : Value::nil();
}

[[noreturn]] void arg_error(Interpreter& I, int n, const char* fname,
                            const std::string& extra);

[[noreturn]] void type_arg_error(Interpreter& I, int n, const char* fname,
                                 const char* expected, const Value& got);

const std::string& check_string(Interpreter& I, std::vector<Value>& a, int n,
                                const char* fname);
std::string check_string_coerce(Interpreter& I, std::vector<Value>& a, int n,
                                const char* fname);
std::int64_t check_integer(Interpreter& I, std::vector<Value>& a, int n,
                           const char* fname);
double check_number(Interpreter& I, std::vector<Value>& a, int n,
                    const char* fname);
TableRef check_table(Interpreter& I, std::vector<Value>& a, int n,
                     const char* fname);

std::int64_t opt_integer(Interpreter& I, std::vector<Value>& a, int n,
                         const char* fname, std::int64_t def);
double opt_number(Interpreter& I, std::vector<Value>& a, int n,
                  const char* fname, double def);

}  // namespace lib
}  // namespace lua
