#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mysqlplus {

// Splits SQL script text into individual statements:
// - Handles single quotes, double quotes, backticks, and escapes
// - Handles -- (with whitespace/EOL/EOF), #, and /* ... */ comments
// - Preserves /*! ... */, /*+ ... */, and /*M! ... */ comments/hints
// - Includes final statement even without trailing ';'
// backslash_escapes is false when the session uses the NO_BACKSLASH_ESCAPES sql_mode.
std::vector<std::string> SplitSqlStatements(std::string_view sql, bool backslash_escapes = true);

// Reads and splits a SQL file from disk. Returns false if file cannot be opened.
bool SplitSqlFile(const std::string& path, std::vector<std::string>& out_statements, bool backslash_escapes = true);

} // namespace mysqlplus
