// value.cpp — implementation of Value/Table helpers.
#include "lua/value.hpp"

#include <cmath>

namespace lua {

LuaString::LuaString(std::string s)
    : data(std::move(s)), cached_hash(std::hash<std::string>{}(data)) {}

Value Value::str(const std::string& s) {
    return Value{std::make_shared<LuaString>(s)};
}
Value Value::str(std::string&& s) {
    return Value{std::make_shared<LuaString>(std::move(s))};
}

Type Value::type() const {
    switch (v_.index()) {
        case 0: return Type::Nil;
        case 1: return Type::Boolean;
        case 2: return Type::Integer;
        case 3: return Type::Float;
        case 4: return Type::String;
        case 5: return Type::Table;
        case 6: return Type::Function;
        default: return Type::Thread;
    }
}

const char* Value::type_name() const {
    switch (type()) {
        case Type::Nil: return "nil";
        case Type::Boolean: return "boolean";
        case Type::Integer:
        case Type::Float: return "number";
        case Type::String: return "string";
        case Type::Table: return "table";
        case Type::Function: return "function";
        case Type::Thread: return "thread";
    }
    return "?";
}

// True iff float f has an exact integer value equal to i (no rounding).  This
// is what makes 2^53+1 (integer) differ from 9007199254740993.0 (== 2^53).
static bool float_exactly_equals_int(double f, std::int64_t i) {
    if (std::floor(f) != f) return false;  // fractional or NaN
    if (!(f >= -9223372036854775808.0 && f < 9223372036854775808.0))
        return false;  // out of int64 range
    return static_cast<std::int64_t>(f) == i;
}

bool Value::raw_equals(const Value& o) const {
    // Cross int/float numeric equality with exact (non-lossy) semantics.
    if (is_number() && o.is_number()) {
        if (is_integer() && o.is_integer())
            return as_integer() == o.as_integer();
        if (is_float() && o.is_float())
            return as_float() == o.as_float();
        if (is_integer())  // o is float
            return float_exactly_equals_int(o.as_float(), as_integer());
        return float_exactly_equals_int(as_float(), o.as_integer());
    }
    if (v_.index() != o.v_.index()) return false;
    switch (type()) {
        case Type::Nil: return true;
        case Type::Boolean: return as_boolean() == o.as_boolean();
        case Type::String:
            return string_ref() == o.string_ref() ||
                   as_string() == o.as_string();
        case Type::Table: return as_table() == o.as_table();  // identity
        case Type::Function: return as_callable() == o.as_callable();
        case Type::Thread: return as_coroutine() == o.as_coroutine();
        default: return false;
    }
}

std::size_t Value::hash() const {
    switch (type()) {
        case Type::Nil: return 0;
        case Type::Boolean: return as_boolean() ? 1 : 2;
        case Type::Integer:
            return std::hash<std::int64_t>{}(as_integer());
        case Type::Float: {
            double d = as_float();
            // A float equal to an integer must hash like that integer.
            double fl = std::floor(d);
            if (fl == d && d >= -9.2233720368547758e18 &&
                d < 9.2233720368547758e18) {
                return std::hash<std::int64_t>{}(static_cast<std::int64_t>(d));
            }
            return std::hash<double>{}(d);
        }
        case Type::String:
            return std::get<StringRef>(v_)->cached_hash;
        case Type::Table:
            return std::hash<void*>{}(as_table().get());
        case Type::Function:
            return std::hash<void*>{}(as_callable().get());
        case Type::Thread:
            return std::hash<void*>{}(as_coroutine().get());
    }
    return 0;
}

Value normalize_key(const Value& k) {
    if (k.is_float()) {
        double d = k.as_float();
        double fl = std::floor(d);
        if (fl == d && d >= -9.2233720368547758e18 &&
            d < 9.2233720368547758e18) {
            return Value::integer(static_cast<std::int64_t>(d));
        }
    }
    return k;
}

// ---- Table -----------------------------------------------------------------

Value Table::get(const Value& key) const {
    Value k = normalize_key(key);
    if (k.is_integer()) {
        std::int64_t i = k.as_integer();
        if (i >= 1 && static_cast<std::size_t>(i) <= array.size())
            return array[static_cast<std::size_t>(i - 1)];
    }
    auto it = hash.find(k);
    return it == hash.end() ? Value::nil() : it->second;
}

void Table::set(const Value& key, const Value& val) {
    Value k = normalize_key(key);
    if (k.is_integer()) {
        std::int64_t i = k.as_integer();
        if (i >= 1 && static_cast<std::size_t>(i) <= array.size()) {
            array[static_cast<std::size_t>(i - 1)] = val;
            // Setting last element to nil shrinks the array part.
            if (val.is_nil() &&
                static_cast<std::size_t>(i) == array.size()) {
                while (!array.empty() && array.back().is_nil())
                    array.pop_back();
            }
            return;
        }
        if (i == static_cast<std::int64_t>(array.size()) + 1 && !val.is_nil()) {
            array.push_back(val);
            migrate_from_hash();
            return;
        }
    }
    if (val.is_nil())
        hash.erase(k);
    else
        hash[k] = val;
}

void Table::migrate_from_hash() {
    // After appending to the array part, contiguous integer keys that now
    // follow may live in the hash part — pull them into the array.
    for (;;) {
        Value next = Value::integer(static_cast<std::int64_t>(array.size()) + 1);
        auto it = hash.find(next);
        if (it == hash.end() || it->second.is_nil()) break;
        array.push_back(it->second);
        hash.erase(it);
    }
}

std::int64_t Table::length() const {
    // If the array part ends with a non-nil, check whether the hash part
    // continues the sequence; otherwise the array size is a valid border.
    std::size_t n = array.size();
    if (n > 0 && array[n - 1].is_nil()) {
        // Binary search within array part for a border.
        std::size_t lo = 0, hi = n;
        while (hi - lo > 1) {
            std::size_t mid = (lo + hi) / 2;
            if (array[mid - 1].is_nil())
                hi = mid;
            else
                lo = mid;
        }
        return static_cast<std::int64_t>(lo);
    }
    // Array part is full; the sequence may extend into the hash part.
    if (hash.empty()) return static_cast<std::int64_t>(n);
    std::int64_t i = static_cast<std::int64_t>(n);
    std::int64_t j = i + 1;
    while (!get(Value::integer(j)).is_nil()) {
        i = j;
        if (j > (std::int64_t{1} << 62)) {  // overflow guard: linear scan
            i = static_cast<std::int64_t>(n) + 1;
            while (!get(Value::integer(i)).is_nil()) ++i;
            return i - 1;
        }
        j *= 2;
    }
    // Binary search for a border in (i, j].
    while (j - i > 1) {
        std::int64_t m = (i + j) / 2;
        if (get(Value::integer(m)).is_nil())
            j = m;
        else
            i = m;
    }
    return i;
}

}  // namespace lua
