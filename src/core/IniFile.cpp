#include "core/IniFile.hpp"

#include <fstream>
#include <sstream>

namespace mysqlplus {

namespace {

std::string_view TrimLeft(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    return sv;
}

std::string_view TrimRight(std::string_view sv) {
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool IsValidKey(std::string_view key) {
    if (key.empty()) {
        return false;
    }
    for (char c : key) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

} // namespace

IniParseResult ParseIniContent(std::string_view content) {
    IniParseResult res;

    // Strip UTF-8 BOM if present.
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.remove_prefix(3);
    }

    std::size_t line_no = 0;
    std::size_t pos = 0;
    while (pos <= content.size()) {
        if (pos == content.size()) {
            break;
        }
        ++line_no;
        const std::size_t nl = content.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
            ? content.substr(pos)
            : content.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? content.size() : nl + 1;

        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        const std::string_view trimmed = TrimLeft(line);
        if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') {
            continue;
        }

        const std::size_t eq = trimmed.find('=');
        if (eq == std::string_view::npos) {
            res.error = "syntax error in connection file (line: \"" + std::string(trimmed) + "\")";
            res.error_line = line_no;
            return res;
        }

        const std::string_view key = TrimRight(trimmed.substr(0, eq));
        if (!IsValidKey(key)) {
            res.error = "syntax error in connection file (line: \"" + std::string(trimmed) + "\")";
            res.error_line = line_no;
            return res;
        }

        std::string_view raw_val = TrimLeft(trimmed.substr(eq + 1));
        std::string value;
        bool parsed_quoted = false;

        if (!raw_val.empty() && raw_val.front() == '"') {
            std::string_view inner = raw_val.substr(1);
            std::size_t close_quote = std::string_view::npos;
            for (std::size_t i = inner.size(); i > 0; --i) {
                if (inner[i - 1] == '"') {
                    const std::string_view tail = TrimLeft(inner.substr(i));
                    if (tail.empty() || tail.front() == '#' || tail.front() == ';') {
                        close_quote = i - 1;
                        break;
                    }
                }
            }
            if (close_quote != std::string_view::npos) {
                value.assign(inner.substr(0, close_quote));
                parsed_quoted = true;
            }
        }

        if (!parsed_quoted) {
            // Unquoted value (or leading '"' with no closing quote): inline comments require preceding whitespace.
            std::size_t comment_cut = raw_val.size();
            for (std::size_t i = 0; i < raw_val.size(); ++i) {
                if (raw_val[i] == '#' || raw_val[i] == ';') {
                    if (i == 0 || raw_val[i - 1] == ' ' || raw_val[i - 1] == '\t') {
                        comment_cut = i;
                        break;
                    }
                }
            }
            const std::string_view clean_val = TrimRight(raw_val.substr(0, comment_cut));
            value.assign(clean_val);
        }

        res.entries.push_back(IniEntry{std::string(key), std::move(value), line_no});
    }

    res.ok = true;
    return res;
}

IniParseResult ParseIniFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        IniParseResult res;
        res.error = "invalid connection file specified (file: \"" + path + "\")";
        return res;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return ParseIniContent(ss.str());
}

} // namespace mysqlplus
