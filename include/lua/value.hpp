// value.hpp — Core runtime value types for the C++23 Lua implementation.
//
// A Lua value is one of: nil, boolean, integer, float, string, table or
// function.  We model this with std::variant.  Heap objects (string, table,
// function) are reference-counted via std::shared_ptr.  This means reference
// cycles between tables/closures are not collected — a known limitation that a
// future mark-and-sweep GC would address.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace lua {

class Value;
struct Table;
struct Closure;        // a Lua function (AST body + captured upvalues)
struct Coroutine;      // a coroutine ("thread"), defined in lib_coroutine.cpp
struct Interpreter;    // forward decl for CFunction signature

// A C++ function exposed to Lua.  Receives the interpreter and the argument
// list, returns zero or more results.
using CFunctionFn =
    std::function<std::vector<Value>(Interpreter&, std::vector<Value>&)>;

// A callable object: either a builtin C function or a Lua closure.
struct Callable {
    // Exactly one of these is populated.
    CFunctionFn cfunction;            // non-null => builtin
    std::shared_ptr<Closure> closure; // non-null => Lua function
    std::string name;                 // for error messages / tostring

    bool is_c() const { return static_cast<bool>(cfunction); }
};

// Immutable Lua string.  Lua strings are byte arrays (may contain embedded
// NULs), so std::string is the right storage.
struct LuaString {
    std::string data;
    std::size_t cached_hash;
    explicit LuaString(std::string s);
};

using StringRef = std::shared_ptr<LuaString>;
using TableRef = std::shared_ptr<Table>;
using CallableRef = std::shared_ptr<Callable>;
using CoroutineRef = std::shared_ptr<Coroutine>;

enum class Type { Nil, Boolean, Integer, Float, String, Table, Function, Thread };

class Value {
public:
    using Storage = std::variant<std::monostate, bool, std::int64_t, double,
                                 StringRef, TableRef, CallableRef, CoroutineRef>;

    Value() : v_(std::monostate{}) {}                       // nil
    Value(std::nullptr_t) : v_(std::monostate{}) {}         // nil
    Value(bool b) : v_(b) {}
    Value(std::int64_t i) : v_(i) {}
    Value(int i) : v_(static_cast<std::int64_t>(i)) {}
    Value(double d) : v_(d) {}
    Value(StringRef s) : v_(std::move(s)) {}
    Value(TableRef t) : v_(std::move(t)) {}
    Value(CallableRef c) : v_(std::move(c)) {}
    Value(CoroutineRef co) : v_(std::move(co)) {}

    // Factory helpers -------------------------------------------------------
    static Value nil() { return Value{}; }
    static Value boolean(bool b) { return Value{b}; }
    static Value integer(std::int64_t i) { return Value{i}; }
    static Value number(double d) { return Value{d}; }
    static Value str(const std::string& s);
    static Value str(std::string&& s);
    static Value table(TableRef t) { return Value{std::move(t)}; }
    static Value func(CallableRef c) { return Value{std::move(c)}; }
    static Value thread(CoroutineRef co) { return Value{std::move(co)}; }

    // Type queries ----------------------------------------------------------
    Type type() const;
    const char* type_name() const;

    bool is_nil() const { return std::holds_alternative<std::monostate>(v_); }
    bool is_boolean() const { return std::holds_alternative<bool>(v_); }
    bool is_integer() const { return std::holds_alternative<std::int64_t>(v_); }
    bool is_float() const { return std::holds_alternative<double>(v_); }
    bool is_number() const { return is_integer() || is_float(); }
    bool is_string() const { return std::holds_alternative<StringRef>(v_); }
    bool is_table() const { return std::holds_alternative<TableRef>(v_); }
    bool is_function() const { return std::holds_alternative<CallableRef>(v_); }
    bool is_thread() const { return std::holds_alternative<CoroutineRef>(v_); }

    // Accessors (assume correct type) --------------------------------------
    bool as_boolean() const { return std::get<bool>(v_); }
    std::int64_t as_integer() const { return std::get<std::int64_t>(v_); }
    double as_float() const { return std::get<double>(v_); }
    const std::string& as_string() const { return std::get<StringRef>(v_)->data; }
    StringRef string_ref() const { return std::get<StringRef>(v_); }
    const TableRef& as_table() const { return std::get<TableRef>(v_); }
    const CallableRef& as_callable() const { return std::get<CallableRef>(v_); }
    const CoroutineRef& as_coroutine() const { return std::get<CoroutineRef>(v_); }

    // Lua truthiness: only nil and false are falsy.
    bool truthy() const { return !is_nil() && !(is_boolean() && !as_boolean()); }

    // Numeric coercion: returns the float value of a number.
    double to_number_double() const {
        return is_integer() ? static_cast<double>(as_integer()) : as_float();
    }

    // Raw equality (==) — no metamethods.  1 == 1.0 is true.
    bool raw_equals(const Value& o) const;

    // Hashing for use as table keys.  Integer/float that are numerically
    // equal hash identically.
    std::size_t hash() const;

    const Storage& storage() const { return v_; }

private:
    Storage v_;
};

inline bool operator==(const Value& a, const Value& b) { return a.raw_equals(b); }

// Normalize a key: a float with an exact integer value becomes an integer key
// (matching Lua 5.4 table-key semantics).  NaN/nil are rejected by callers.
Value normalize_key(const Value& k);

struct ValueHash {
    std::size_t operator()(const Value& v) const { return v.hash(); }
};

struct Table {
    // 1-based sequence part: array[0] holds Lua index 1, etc.
    std::vector<Value> array;
    std::unordered_map<Value, Value, ValueHash> hash;
    TableRef metatable;

    // Raw get/set (no metamethods).
    Value get(const Value& key) const;
    void set(const Value& key, const Value& val);

    // The border length operator (#): a "border" n where t[n] ~= nil and
    // t[n+1] == nil.  Uses the array part plus a search.
    std::int64_t length() const;

private:
    void migrate_from_hash();  // pull contiguous integer keys into array part
};

}  // namespace lua

// Allow Value as an unordered_map key in std:: contexts too.
template <>
struct std::hash<lua::Value> {
    std::size_t operator()(const lua::Value& v) const { return v.hash(); }
};
