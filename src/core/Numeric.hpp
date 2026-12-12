#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mysqlplus::numeric {

// Parses a leading signed 32-bit integer (no leading whitespace, partial suffix allowed like qi::int_parser).
// On failure (empty, leading space, non-digit, or 32-bit overflow), returns false and leaves dest unchanged.
bool ParseInt(std::string_view src, std::int32_t& dest);

// Parses a leading float in the C locale (no leading whitespace, supports inf/nan, partial suffix allowed).
// On failure, returns false and leaves dest unchanged.
bool ParseFloat(std::string_view src, float& dest);

// Formats a 32-bit signed integer in base 2 (e.g., 0 -> "0", 5 -> "101", -5 -> "-101").
std::string FormatIntBinary(std::int32_t value);

// Formats a float with full round-trip precision for ORM storage.
std::string FormatOrmFloat(float value);

} // namespace mysqlplus::numeric
