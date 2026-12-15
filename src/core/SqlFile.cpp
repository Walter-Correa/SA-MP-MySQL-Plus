#include "core/SqlFile.hpp"

#include <fstream>
#include <sstream>

namespace mysqlplus {

namespace {

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string TrimStatement(std::string_view sv) {
    while (!sv.empty() && IsSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && IsSpace(sv.back())) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

enum class LexState {
    Normal,
    SingleQuote,
    DoubleQuote,
    Backtick,
    LineComment,
    BlockComment,
    ConditionalComment
};

// Scans from the back, so a statement in progress is rejected after its trailing whitespace.
bool IsBlank(const std::string& s) {
    for (auto it = s.rbegin(); it != s.rend(); ++it) {
        if (!IsSpace(*it)) {
            return false;
        }
    }
    return true;
}

char AsciiLower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

// Recognizes a mysql-client style "DELIMITER <token>" line starting at `pos`.
// On success, `consumed` covers the whole line (including its newline) and `token`
// holds the new terminator (empty when the line has no token: the line is dropped
// and the terminator stays unchanged).
bool MatchDelimiterCommand(std::string_view sql, std::size_t pos, std::size_t& consumed, std::string& token) {
    static constexpr std::string_view kWord = "delimiter";
    const std::size_t n = sql.size();
    if (n - pos < kWord.size()) {
        return false;
    }
    for (std::size_t k = 0; k < kWord.size(); ++k) {
        if (AsciiLower(sql[pos + k]) != kWord[k]) {
            return false;
        }
    }
    std::size_t j = pos + kWord.size();
    if (j < n && !IsSpace(sql[j])) {
        return false;
    }
    while (j < n && (sql[j] == ' ' || sql[j] == '\t')) {
        ++j;
    }
    const std::size_t token_begin = j;
    while (j < n && !IsSpace(sql[j])) {
        ++j;
    }
    token.assign(sql.substr(token_begin, j - token_begin));
    while (j < n && sql[j] != '\n') {
        ++j;
    }
    if (j < n) {
        ++j; // include the newline
    }
    consumed = j - pos;
    return true;
}

} // namespace

std::vector<std::string> SplitSqlStatements(std::string_view sql, bool backslash_escapes) {
    if (sql.size() >= 3 &&
        static_cast<unsigned char>(sql[0]) == 0xEF &&
        static_cast<unsigned char>(sql[1]) == 0xBB &&
        static_cast<unsigned char>(sql[2]) == 0xBF) {
        sql.remove_prefix(3);
    }

    std::vector<std::string> out;
    std::string cur;
    LexState state = LexState::Normal;
    std::string delimiter = ";";
    bool at_line_start = true;

    const std::size_t n = sql.size();
    for (std::size_t i = 0; i < n; ++i) {
        const char c = sql[i];
        switch (state) {
            case LexState::Normal: {
                if (at_line_start && !IsSpace(c)) {
                    at_line_start = false;
                    // "DELIMITER x" is a client command (mysqldump/phpMyAdmin dumps with
                    // procedures and triggers). It is honored only at the start of a line
                    // that begins a new statement, and is never sent to the server.
                    std::size_t consumed = 0;
                    std::string token;
                    if (MatchDelimiterCommand(sql, i, consumed, token) && IsBlank(cur)) {
                        if (!token.empty()) {
                            delimiter = std::move(token);
                        }
                        cur.clear();
                        i += consumed - 1;
                        at_line_start = true;
                        break;
                    }
                }
                if (delimiter != ";" && sql.compare(i, delimiter.size(), delimiter) == 0) {
                    std::string stmt = TrimStatement(cur);
                    if (!stmt.empty()) {
                        out.push_back(std::move(stmt));
                    }
                    cur.clear();
                    i += delimiter.size() - 1;
                    break;
                }
                if (c == '\n') {
                    at_line_start = true;
                }
                if (c == '\'') {
                    cur.push_back(c);
                    state = LexState::SingleQuote;
                } else if (c == '"') {
                    cur.push_back(c);
                    state = LexState::DoubleQuote;
                } else if (c == '`') {
                    cur.push_back(c);
                    state = LexState::Backtick;
                } else if (c == '#') {
                    state = LexState::LineComment;
                } else if (c == '-' && i + 1 < n && sql[i + 1] == '-') {
                    if (i + 2 == n || IsSpace(sql[i + 2])) {
                        ++i;
                        state = LexState::LineComment;
                    } else {
                        cur.push_back(c);
                    }
                } else if (c == '/' && i + 1 < n && sql[i + 1] == '*') {
                    if (i + 2 < n && (sql[i + 2] == '!' || sql[i + 2] == '+')) {
                        cur.append("/*");
                        cur.push_back(sql[i + 2]);
                        i += 2;
                        state = LexState::ConditionalComment;
                    } else if (i + 3 < n && sql[i + 2] == 'M' && sql[i + 3] == '!') {
                        cur.append("/*M!");
                        i += 3;
                        state = LexState::ConditionalComment;
                    } else {
                        if (!cur.empty() && !IsSpace(cur.back())) {
                            cur.push_back(' ');
                        }
                        ++i;
                        state = LexState::BlockComment;
                    }
                } else if (c == ';' && delimiter == ";") {
                    std::string stmt = TrimStatement(cur);
                    if (!stmt.empty()) {
                        stmt.push_back(';');
                        out.push_back(std::move(stmt));
                    }
                    cur.clear();
                } else if (c == '\r') {
                    // Normalize CRLF -> LF / space
                } else {
                    cur.push_back(c);
                }
                break;
            }
            case LexState::SingleQuote: {
                cur.push_back(c);
                if (c == '\\' && backslash_escapes && i + 1 < n) {
                    cur.push_back(sql[++i]);
                } else if (c == '\'') {
                    if (i + 1 < n && sql[i + 1] == '\'') {
                        cur.push_back(sql[++i]);
                    } else {
                        state = LexState::Normal;
                    }
                }
                break;
            }
            case LexState::DoubleQuote: {
                cur.push_back(c);
                if (c == '\\' && backslash_escapes && i + 1 < n) {
                    cur.push_back(sql[++i]);
                } else if (c == '"') {
                    if (i + 1 < n && sql[i + 1] == '"') {
                        cur.push_back(sql[++i]);
                    } else {
                        state = LexState::Normal;
                    }
                }
                break;
            }
            case LexState::Backtick: {
                cur.push_back(c);
                if (c == '`') {
                    if (i + 1 < n && sql[i + 1] == '`') {
                        cur.push_back(sql[++i]);
                    } else {
                        state = LexState::Normal;
                    }
                }
                break;
            }
            case LexState::LineComment: {
                if (c == '\n') {
                    if (!cur.empty() && !IsSpace(cur.back())) {
                        cur.push_back('\n');
                    }
                    state = LexState::Normal;
                    at_line_start = true;
                }
                break;
            }
            case LexState::BlockComment: {
                if (c == '*' && i + 1 < n && sql[i + 1] == '/') {
                    ++i;
                    state = LexState::Normal;
                }
                break;
            }
            case LexState::ConditionalComment: {
                cur.push_back(c);
                if (c == '*' && i + 1 < n && sql[i + 1] == '/') {
                    cur.push_back(sql[++i]);
                    state = LexState::Normal;
                }
                break;
            }
        }
    }

    std::string tail = TrimStatement(cur);
    if (!tail.empty()) {
        out.push_back(std::move(tail));
    }
    return out;
}

bool SplitSqlFile(const std::string& path, std::vector<std::string>& out_statements, bool backslash_escapes) {
    out_statements.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    out_statements = SplitSqlStatements(ss.str(), backslash_escapes);
    return true;
}

} // namespace mysqlplus
