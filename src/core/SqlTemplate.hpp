#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mysqlplus {

// A query text cut at its '?' parameters. Parameter i goes between parts[i] and parts[i + 1]. A '?' inside quotes,
// backticks or comments is plain text.
struct SqlTemplate {
    std::vector<std::string> parts;

    std::size_t ParameterCount() const { return parts.empty() ? 0u : parts.size() - 1u; }

    // Joins the parts with one ready SQL literal per parameter. values.size() must be ParameterCount().
    std::string Build(const std::vector<std::string>& values) const;
};

// backslash_escapes is false when the session uses the NO_BACKSLASH_ESCAPES sql_mode.
SqlTemplate ParseSqlTemplate(std::string_view sql, bool backslash_escapes = true);

// First word of the query in upper case, after spaces and comments.
std::string FirstSqlWord(std::string_view sql);

// True for a query that changes only its own connection: SET (but not SET TRANSACTION), USE, LOCK, PREPARE
// and CREATE TEMPORARY TABLE. A reconnect loses what it changed.
bool ChangesSessionState(std::string_view sql);

// What a query does to the transaction it runs in, as far as its text tells.
enum class TransactionEffect {
    Stays,  // rows, savepoints, variables: undone by ROLLBACK
    Ends,   // the database commits or ends the transaction (CREATE, ALTER, START TRANSACTION, COMMIT...)
    Unknown // may commit by itself (CALL, several statements in one text...)
};

// out_keyword gets the first word of the query in upper case.
TransactionEffect ClassifyForTransaction(std::string_view sql, bool backslash_escapes, std::string& out_keyword);

} // namespace mysqlplus
