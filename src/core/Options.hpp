#pragma once

#include "core/IdPool.hpp"
#include "core/IniFile.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mysqlplus {

enum class GlobalOption : std::int32_t {
    DuplicateConnections = 0,
    DuplicateConnectionWarning = 1,
    SlowQueryMs = 2,
    SyncQueryTimeoutMs = 3,
    SyncQueryErrorCallback = 4
};

enum class OptionType : std::int32_t {
    AutoReconnect = 0,
    MultiStatements = 1,
    PoolSize = 2,
    ServerPort = 3,
    SslEnable = 4,
    SslKeyFile = 5,
    SslCertFile = 6,
    SslCaFile = 7,
    SslCaPath = 8,
    SslCipher = 9
};

struct ConnectionOptions {
    static constexpr std::uint32_t kMaxPoolSize = 32;
    static constexpr std::uint32_t kMaxPort = 65535;

    bool auto_reconnect = true;
    bool multi_statements = false;
    std::uint32_t pool_size = 2;
    std::uint32_t server_port = 3306;
    bool ssl_enable = false;
    std::string ssl_key_file;
    std::string ssl_cert_file;
    std::string ssl_ca_file;
    std::string ssl_ca_path;
    std::string ssl_cipher;

    bool SetBool(OptionType type, bool value, std::string& err);
    bool SetInt(OptionType type, std::int32_t value, std::string& err);
    bool SetString(OptionType type, std::string_view value, std::string& err);
};

struct IniConnectionSpec {
    std::string hostname;
    std::string username;
    std::string password;
    std::string database;
    ConnectionOptions options;
};

// Applies parsed INI entries into an IniConnectionSpec. Invalid boolean/numeric values emit warnings and retain defaults.
bool ApplyIniEntries(const IniParseResult& parsed, IniConnectionSpec& out, std::string& err,
                     std::vector<std::string>* warnings = nullptr);

class Options {
public:
    static Options& Instance();

    void Reset();

    // An instance lives until mysql_destroy_options or until the plugin unloads.
    // reached_warn_threshold is set once, on the call that makes kManyInstancesWarnAt instances live.
    static constexpr std::size_t kManyInstancesWarnAt = 1000;
    std::uint32_t Create(bool* reached_warn_threshold = nullptr);
    bool Destroy(std::uint32_t id);
    bool IsValid(std::uint32_t id) const;

    bool SetBool(std::uint32_t id, OptionType type, bool value, std::string& err);
    bool SetInt(std::uint32_t id, OptionType type, std::int32_t value, std::string& err);
    bool SetString(std::uint32_t id, OptionType type, std::string_view value, std::string& err);

    bool GetCopy(std::uint32_t id, ConnectionOptions& out) const;

    bool SetGlobal(GlobalOption opt, std::int32_t value);
    bool GetGlobal(GlobalOption opt) const;

    // Queries that take this long or longer are written to the log; 0 turns the check off. Read by every thread.
    std::uint32_t SlowQueryMs() const noexcept { return slow_query_ms_.load(std::memory_order_relaxed); }
    bool IsSlow(std::uint64_t total_ns) const noexcept {
        const std::uint32_t limit = SlowQueryMs();
        return limit != 0 && total_ns >= static_cast<std::uint64_t>(limit) * 1000000u;
    }

    // Longest time the server waits for one query of mysql_query and its family; 0 waits forever.
    std::uint32_t SyncQueryTimeoutMs() const noexcept { return sync_query_timeout_ms_.load(std::memory_order_relaxed); }

    static bool IsBoolOption(OptionType type);
    static bool IsIntOption(OptionType type);
    static bool IsStringOption(OptionType type);

private:
    Options();

    mutable std::mutex mutex_;
    IdPool pool_;
    std::unordered_map<std::uint32_t, ConnectionOptions> instances_;
    bool duplicate_connections_ = false;
    bool duplicate_connection_warning_ = true;
    bool many_instances_warned_ = false;
    bool sync_query_error_callback_ = false;
    std::atomic<std::uint32_t> slow_query_ms_{0};
    std::atomic<std::uint32_t> sync_query_timeout_ms_{0};
};

} // namespace mysqlplus
