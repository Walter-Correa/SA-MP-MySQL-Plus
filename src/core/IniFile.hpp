#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mysqlplus {

struct IniEntry {
    std::string key;
    std::string value;
    std::size_t line_number = 0;
};

struct IniParseResult {
    bool ok = false;
    std::vector<IniEntry> entries;
    std::string error;
    std::size_t error_line = 0;
};

// Parses connection INI content:
// - Strips UTF-8 BOM
// - Supports # and ; comments at line start or preceded by whitespace
// - Empty values allowed (e.g. password =)
// - Double-quoted values preserve any internal characters including spaces, #, ;
IniParseResult ParseIniContent(std::string_view content);

// Reads and parses an INI file from disk.
IniParseResult ParseIniFile(const std::string& path);

} // namespace mysqlplus
