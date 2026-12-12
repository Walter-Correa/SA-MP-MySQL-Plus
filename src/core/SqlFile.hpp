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
std::vector<std::string> SplitSqlStatements(std::string_view sql);

// Reads and splits a SQL file from disk. Returns false if file cannot be opened.
bool SplitSqlFile(const std::string& path, std::vector<std::string>& out_statements);

} // namespace mysqlplus
