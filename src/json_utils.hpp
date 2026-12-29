#pragma once

#include "types.hpp"

#include <string>

namespace raha {

// Parses JSON text into Raha runtime values. Objects become maps, arrays become
// arrays, strings/bools/numbers map to their natural types, and JSON null is
// represented as int 0 (Raha has no dedicated null value).
bool jsonParseValue(const std::string& text, Value& out, std::string& error);

// Serializes a Raha runtime value to compact JSON. Maps preserve sorted key
// order because MapValue stores entries in a std::map.
bool jsonStringifyValue(const Value& value, std::string& out, std::string& error);

}  // namespace raha
