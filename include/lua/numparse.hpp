// numparse.hpp — shared string->number conversion (Lua coercion rules).
#pragma once

#include "lua/value.hpp"

namespace lua {

// Parse a string as a Lua number following the lexer's rules: decimal/hex
// integers and floats, with optional surrounding whitespace and sign.
// Returns true and fills `out` (Integer or Float) on success.
bool str_to_number(const std::string& s, Value& out);

}  // namespace lua
