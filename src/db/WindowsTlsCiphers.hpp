#pragma once

#ifdef _WIN32

#include <string_view>
#include <vector>

namespace mysqlplus::db {

inline const std::vector<std::string_view>& WindowsSchannelCipherNames() noexcept {
    // Exact copy of openssl_name entries from third_party/mariadb-connector-c/libmariadb/secure/schannel.c
    // cipher_map[] (MariaDB Connector/C 3.4.11).
    static const std::vector<std::string_view> kNames = {
        "NULL-SHA",
        "RC4-MD5",
        "RC4-SHA",
        "DES-CBC3-SHA",
        "EDH-DSS-DES-CBC3-SHA",
        "AES128-SHA",
        "DHE-DSS-AES128-SHA",
        "DHE-RSA-AES128-SHA",
        "AES256-SHA",
        "DHE-DSS-AES256-SHA",
        "DHE-RSA-AES256-SHA",
        "NULL-SHA256",
        "AES128-SHA256",
        "AES256-SHA256",
        "DHE-DSS-AES128-SHA256",
        "AES128-GCM-SHA256",
        "AES256-GCM-SHA384",
        "DHE-RSA-AES128-GCM-SHA256",
        "DHE-RSA-AES256-GCM-SHA384",
        "ECDHE-RSA-AES128-SHA256",
        "ECDHE-RSA-AES256-SHA384",
    };
    return kNames;
}

inline std::string_view TrimAsciiWhitespace(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

inline bool AsciiEqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + ('a' - 'A')) : ca;
        const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + ('a' - 'A')) : cb;
        if (la != lb) {
            return false;
        }
    }
    return true;
}

inline std::string_view MatchWindowsTlsProtocolToken(std::string_view token) noexcept {
    token = TrimAsciiWhitespace(token);
    if (AsciiEqualsIgnoreCase(token, "TLSv1.2")) {
        return "TLSv1.2";
    }
    if (AsciiEqualsIgnoreCase(token, "TLSv1.3")) {
        return "TLSv1.3";
    }
    return {};
}

inline bool IsSupportedWindowsSslToken(std::string_view token) noexcept {
    for (std::string_view name : WindowsSchannelCipherNames()) {
        if (name == token) {
            return true;
        }
    }
    return false;
}

inline std::vector<std::string_view> FindUnsupportedWindowsSslCiphers(std::string_view cipher_list) {
    std::vector<std::string_view> unsupported;
    std::size_t pos = 0;
    while (pos < cipher_list.size()) {
        const std::size_t next = cipher_list.find(':', pos);
        const std::size_t end = (next == std::string_view::npos) ? cipher_list.size() : next;
        const std::string_view token = cipher_list.substr(pos, end - pos);
        if (!token.empty() && !IsSupportedWindowsSslToken(token)) {
            unsupported.push_back(token);
        }
        if (next == std::string_view::npos) {
            break;
        }
        pos = next + 1u;
    }
    return unsupported;
}

} // namespace mysqlplus::db

#endif
