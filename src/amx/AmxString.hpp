#pragma once

#include <amx/amx.h>
#include <cstddef>
#include <string>
#include <string_view>

namespace mysqlplus::amx_str {

// Reads an AMX string safely within AMX heap/stack bounds. Empty string returns true with out == "".
bool Read(AMX* amx, cell amx_addr, std::string& out);

// Reads an AMX string bounded to at most max_cells cells (for fixed-size Pawn ORM string buffers);
// stops safely at max_cells - 1 characters even if no NUL terminator is present.
bool ReadBounded(AMX* amx, cell amx_addr, std::size_t max_cells, std::string& out);

// Writes a C++ string into AMX memory using amx_SetString.
// Rejects max_len <= 0; clamps sizes exceeding remaining AMX memory to available cells.
bool Write(AMX* amx, cell amx_addr, std::string_view value, cell max_len);

// Writes a NUL-terminated C string into AMX memory without extra copying when it fits within max_len.
bool WriteCString(AMX* amx, cell amx_addr, const char* value, cell max_len);

} // namespace mysqlplus::amx_str
