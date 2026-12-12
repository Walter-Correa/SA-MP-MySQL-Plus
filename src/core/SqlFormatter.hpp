#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace mysqlplus {

class SqlArgSource {
public:
    virtual ~SqlArgSource() = default;
    virtual std::int32_t Count() const = 0;
    virtual bool GetInt(std::int32_t index, std::int32_t& out) const = 0;
    virtual bool GetFloat(std::int32_t index, float& out) const = 0;
    virtual bool GetString(std::int32_t index, std::string& out) const = 0;
};

struct SqlFormatResult {
    bool ok = false;
    std::string output;
    std::string error;
};

// Formats a SQL string according to mysql_format specifiers (d i o x X u s f F a A g G e b %).
// On insufficient destination capacity or any formatting error, output is cleared and ok is false.
SqlFormatResult FormatSql(
    std::string_view format,
    std::int32_t max_dest_cells,
    const SqlArgSource& args,
    const std::function<bool(std::string_view, std::string&)>& escape_fn);

} // namespace mysqlplus
