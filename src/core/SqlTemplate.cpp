#include "core/SqlTemplate.hpp"

#include <algorithm>
#include <initializer_list>

namespace mysqlplus {

namespace {

bool IsSpaceOrControl(char c) {
    return static_cast<unsigned char>(c) <= 0x20u;
}

// Returns the index after the quoted text that starts at `pos`.
std::size_t SkipQuoted(std::string_view sql, std::size_t pos, bool backslash_escapes) {
    const char quote = sql[pos];
    std::size_t i = pos + 1;
    while (i < sql.size()) {
        if (backslash_escapes && sql[i] == '\\' && quote != '`') {
            i += 2;
            continue;
        }
        if (sql[i] == quote) {
            // A doubled quote closes and opens again: the next pass of the caller skips the second half.
            return i + 1;
        }
        ++i;
    }
    return sql.size();
}

// Returns the index after the comment that starts at `pos`, or `pos` when no comment starts there.
std::size_t SkipComment(std::string_view sql, std::size_t pos) {
    const std::size_t n = sql.size();
    const char c = sql[pos];
    if (c == '#' ||
        (c == '-' && pos + 1 < n && sql[pos + 1] == '-' && (pos + 2 == n || IsSpaceOrControl(sql[pos + 2])))) {
        const std::size_t eol = sql.find('\n', pos);
        return (eol == std::string_view::npos) ? n : eol + 1;
    }
    if (c == '/' && pos + 1 < n && sql[pos + 1] == '*') {
        const std::size_t end = sql.find("*/", pos + 2);
        return (end == std::string_view::npos) ? n : end + 2;
    }
    return pos;
}

// Skips spaces and comments. Stops at the comments that the database runs: /*! ... */ and /*M! ... */.
std::size_t SkipBlank(std::string_view sql, std::size_t pos) {
    while (pos < sql.size()) {
        if (IsSpaceOrControl(sql[pos])) {
            ++pos;
            continue;
        }
        const std::string_view rest = sql.substr(pos, 4);
        if (rest.substr(0, 3) == "/*!" || rest == "/*M!") {
            return pos;
        }
        const std::size_t next = SkipComment(sql, pos);
        if (next == pos) {
            return pos;
        }
        pos = next;
    }
    return pos;
}

// Reads the next word in upper case and moves `pos` after it. Empty when something else comes next.
std::string ReadWord(std::string_view sql, std::size_t& pos) {
    pos = SkipBlank(sql, pos);
    std::string word;
    while (pos < sql.size()) {
        const char c = sql[pos];
        if (c >= 'a' && c <= 'z') {
            word.push_back(static_cast<char>(c - 'a' + 'A'));
        } else if ((c >= 'A' && c <= 'Z') || c == '_') {
            word.push_back(c);
        } else {
            break;
        }
        ++pos;
    }
    return word;
}

bool IsOneOf(std::string_view word, std::initializer_list<std::string_view> list) {
    return std::find(list.begin(), list.end(), word) != list.end();
}

// True when another statement follows a ';' that is not inside quotes or a comment.
bool HasSecondStatement(std::string_view sql, bool backslash_escapes) {
    std::size_t i = 0;
    while (i < sql.size()) {
        const char c = sql[i];
        if (c == '\'' || c == '"' || c == '`') {
            i = SkipQuoted(sql, i, backslash_escapes);
        } else if (c == ';') {
            ++i;
            const std::size_t next = SkipBlank(sql, i);
            if (next < sql.size() && sql[next] != ';') {
                return true;
            }
            i = next;
        } else {
            const std::size_t next = SkipComment(sql, i);
            i = (next == i) ? i + 1 : next;
        }
    }
    return false;
}

} // namespace

std::string SqlTemplate::Build(const std::vector<std::string>& values) const {
    std::size_t total = 0;
    for (const auto& p : parts) {
        total += p.size();
    }
    for (const auto& v : values) {
        total += v.size();
    }
    std::string out;
    out.reserve(total);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        out += parts[i];
        if (i < values.size() && i + 1 < parts.size()) {
            out += values[i];
        }
    }
    return out;
}

SqlTemplate ParseSqlTemplate(std::string_view sql, bool backslash_escapes) {
    SqlTemplate tpl;
    std::size_t part_begin = 0;
    std::size_t i = 0;
    while (i < sql.size()) {
        const char c = sql[i];
        if (c == '?') {
            tpl.parts.emplace_back(sql.substr(part_begin, i - part_begin));
            part_begin = ++i;
        } else if (c == '\'' || c == '"' || c == '`') {
            i = SkipQuoted(sql, i, backslash_escapes);
        } else {
            const std::size_t next = SkipComment(sql, i);
            i = (next == i) ? i + 1 : next;
        }
    }
    tpl.parts.emplace_back(sql.substr(part_begin));
    return tpl;
}

std::string FirstSqlWord(std::string_view sql) {
    std::size_t pos = 0;
    return ReadWord(sql, pos);
}

bool ChangesSessionState(std::string_view sql) {
    std::size_t pos = 0;
    const std::string word = ReadWord(sql, pos);
    if (word == "SET") {
        return ReadWord(sql, pos) != "TRANSACTION"; // SET TRANSACTION changes only the next transaction
    }
    if (word == "CREATE") {
        std::string next = ReadWord(sql, pos);
        if (next == "OR") { // CREATE OR REPLACE TEMPORARY TABLE
            ReadWord(sql, pos);
            next = ReadWord(sql, pos);
        }
        return next == "TEMPORARY";
    }
    return word == "USE" || word == "LOCK" || word == "PREPARE";
}

TransactionEffect ClassifyForTransaction(std::string_view sql, bool backslash_escapes, std::string& out_keyword) {
    std::size_t pos = 0;
    out_keyword = ReadWord(sql, pos);
    const std::string& word = out_keyword;

    if (IsOneOf(word, {"ALTER", "ANALYZE", "BEGIN", "CACHE", "CHECK", "COMMIT", "FLUSH", "GRANT", "INSTALL", "LOCK",
                       "OPTIMIZE", "RENAME", "REPAIR", "RESET", "REVOKE", "START", "TRUNCATE", "UNINSTALL", "UNLOCK",
                       "XA"})) {
        return TransactionEffect::Ends;
    }
    if (word == "CREATE" || word == "DROP") {
        std::string next = ReadWord(sql, pos);
        if (next == "OR") { // CREATE OR REPLACE TEMPORARY TABLE
            ReadWord(sql, pos);
            next = ReadWord(sql, pos);
        }
        // A temporary table does not commit, but ROLLBACK does not remove it: a second try would find it there.
        return next == "TEMPORARY" ? TransactionEffect::Unknown : TransactionEffect::Ends;
    }
    if (word == "ROLLBACK") {
        std::string next = ReadWord(sql, pos);
        if (next == "WORK") {
            next = ReadWord(sql, pos);
        }
        if (next != "TO") { // ROLLBACK TO SAVEPOINT stays
            return TransactionEffect::Ends;
        }
    } else if (word == "LOAD") {
        if (ReadWord(sql, pos) == "INDEX") {
            return TransactionEffect::Ends;
        }
    } else if (word == "SET") {
        std::string upper(sql.substr(pos));
        std::transform(upper.begin(), upper.end(), upper.begin(),
                       [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
        if (ReadWord(sql, pos) == "PASSWORD" || upper.find("AUTOCOMMIT") != std::string::npos) {
            return TransactionEffect::Ends;
        }
    } else if (!IsOneOf(word, {"SELECT", "INSERT", "UPDATE", "DELETE", "REPLACE", "WITH", "VALUES", "TABLE", "DO",
                               "SAVEPOINT", "RELEASE", "SHOW", "DESCRIBE", "DESC", "EXPLAIN", "USE", "HANDLER"})) {
        return TransactionEffect::Unknown;
    }
    return HasSecondStatement(sql, backslash_escapes) ? TransactionEffect::Unknown : TransactionEffect::Stays;
}

} // namespace mysqlplus
