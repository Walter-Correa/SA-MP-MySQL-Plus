#include "core/Options.hpp"

#include "core/Numeric.hpp"

namespace mysqlplus {

namespace {

bool ParseIniBool(std::string_view s, bool& out) {
    if (s == "true" || s == "TRUE" || s == "1") {
        out = true;
        return true;
    }
    if (s == "false" || s == "FALSE" || s == "0") {
        out = false;
        return true;
    }
    return false;
}

} // namespace

bool ConnectionOptions::SetBool(OptionType type, bool value, std::string& err) {
    switch (type) {
        case OptionType::AutoReconnect:
            auto_reconnect = value;
            return true;
        case OptionType::MultiStatements:
            multi_statements = value;
            return true;
        case OptionType::SslEnable:
            ssl_enable = value;
            return true;
        default:
            err = "option does not accept a boolean value";
            return false;
    }
}

bool ConnectionOptions::SetInt(OptionType type, std::int32_t value, std::string& err) {
    switch (type) {
        case OptionType::AutoReconnect:
        case OptionType::MultiStatements:
        case OptionType::SslEnable:
            return SetBool(type, value != 0, err);
        case OptionType::PoolSize:
            if (value < 0 || static_cast<std::uint32_t>(value) > kMaxPoolSize) {
                err = "invalid pool size '" + std::to_string(value) + "'";
                return false;
            }
            pool_size = static_cast<std::uint32_t>(value);
            return true;
        case OptionType::ServerPort:
            if (value < 0 || static_cast<std::uint32_t>(value) > kMaxPort) {
                err = "invalid MySQL server port '" + std::to_string(value) + "'";
                return false;
            }
            server_port = static_cast<std::uint32_t>(value);
            return true;
        default:
            err = "unknown option type";
            return false;
    }
}

bool ConnectionOptions::SetString(OptionType type, std::string_view value, std::string& err) {
    switch (type) {
        case OptionType::SslKeyFile:
            ssl_key_file.assign(value);
            return true;
        case OptionType::SslCertFile:
            ssl_cert_file.assign(value);
            return true;
        case OptionType::SslCaFile:
            ssl_ca_file.assign(value);
            return true;
        case OptionType::SslCaPath:
            ssl_ca_path.assign(value);
            return true;
        case OptionType::SslCipher:
            ssl_cipher.assign(value);
            return true;
        default:
            err = "option does not accept a string value";
            return false;
    }
}

bool ApplyIniEntries(const IniParseResult& parsed, IniConnectionSpec& out, std::string& err,
                     std::vector<std::string>* warnings) {
    if (!parsed.ok) {
        err = parsed.error;
        return false;
    }

    auto warn = [&](const std::string& msg) {
        if (warnings) {
            warnings->push_back(msg);
        }
    };

    for (const auto& e : parsed.entries) {
        if (e.key == "hostname") {
            out.hostname = e.value;
        } else if (e.key == "username") {
            out.username = e.value;
        } else if (e.key == "password") {
            out.password = e.value;
        } else if (e.key == "database") {
            out.database = e.value;
        } else if (e.key == "auto_reconnect") {
            bool b = false;
            if (!ParseIniBool(e.value, b)) {
                warn("line " + std::to_string(e.line_number) + ": invalid boolean value for 'auto_reconnect': '" +
                     e.value + "' (using default)");
                continue;
            }
            out.options.auto_reconnect = b;
        } else if (e.key == "multi_statements") {
            bool b = false;
            if (!ParseIniBool(e.value, b)) {
                warn("line " + std::to_string(e.line_number) + ": invalid boolean value for 'multi_statements': '" +
                     e.value + "' (using default)");
                continue;
            }
            out.options.multi_statements = b;
        } else if (e.key == "ssl_enable") {
            bool b = false;
            if (!ParseIniBool(e.value, b)) {
                warn("line " + std::to_string(e.line_number) + ": invalid boolean value for 'ssl_enable': '" +
                     e.value + "' (using default)");
                continue;
            }
            out.options.ssl_enable = b;
        } else if (e.key == "pool_size") {
            std::int32_t v = 0;
            if (!numeric::ParseInt(e.value, v) || v < 0) {
                warn("line " + std::to_string(e.line_number) + ": invalid numeric value for 'pool_size': '" +
                     e.value + "' (using default)");
                continue;
            }
            if (static_cast<std::uint32_t>(v) > ConnectionOptions::kMaxPoolSize) {
                warn("line " + std::to_string(e.line_number) + ": pool_size '" + e.value +
                     "' exceeds max (" + std::to_string(ConnectionOptions::kMaxPoolSize) +
                     "); clamped to " + std::to_string(ConnectionOptions::kMaxPoolSize));
                out.options.pool_size = ConnectionOptions::kMaxPoolSize;
            } else {
                out.options.pool_size = static_cast<std::uint32_t>(v);
            }
        } else if (e.key == "server_port") {
            std::int32_t v = 0;
            if (!numeric::ParseInt(e.value, v) || v < 0 ||
                static_cast<std::uint32_t>(v) > ConnectionOptions::kMaxPort) {
                warn("line " + std::to_string(e.line_number) + ": invalid numeric value for 'server_port': '" +
                     e.value + "' (using default)");
                continue;
            }
            out.options.server_port = static_cast<std::uint32_t>(v);
        } else if (e.key == "ssl_key_file") {
            out.options.ssl_key_file = e.value;
        } else if (e.key == "ssl_cert_file") {
            out.options.ssl_cert_file = e.value;
        } else if (e.key == "ssl_ca_file") {
            out.options.ssl_ca_file = e.value;
        } else if (e.key == "ssl_ca_path") {
            out.options.ssl_ca_path = e.value;
        } else if (e.key == "ssl_cipher") {
            out.options.ssl_cipher = e.value;
        } else {
            err = "unknown field in connection file (field: \"" + e.key + "\")";
            return false;
        }
    }
    return true;
}

Options& Options::Instance() {
    static Options instance;
    return instance;
}

Options::Options() {
    instances_.emplace(0, ConnectionOptions{});
}

void Options::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    pool_.Reset();
    instances_.clear();
    instances_.emplace(0, ConnectionOptions{});
    duplicate_connections_ = false;
    duplicate_connection_warning_ = true;
    many_instances_warned_ = false;
    slow_query_ms_.store(0, std::memory_order_relaxed);
    sync_query_timeout_ms_.store(0, std::memory_order_relaxed);
    sync_query_error_callback_ = false;
}

std::uint32_t Options::Create(bool* reached_warn_threshold) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint32_t id = pool_.Acquire();
    instances_.emplace(id, ConnectionOptions{});
    // instances_ also holds the default options (id 0), which no script created.
    if (!many_instances_warned_ && instances_.size() - 1u >= kManyInstancesWarnAt) {
        many_instances_warned_ = true;
        if (reached_warn_threshold) {
            *reached_warn_threshold = true;
        }
    }
    return id;
}

bool Options::Destroy(std::uint32_t id) {
    if (id == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (instances_.erase(id) == 0) {
        return false;
    }
    pool_.Release(id);
    return true;
}

bool Options::IsValid(std::uint32_t id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return instances_.find(id) != instances_.end();
}

bool Options::SetBool(std::uint32_t id, OptionType type, bool value, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(id);
    if (it == instances_.end()) {
        err = "invalid option id '" + std::to_string(id) + "'";
        return false;
    }
    return it->second.SetBool(type, value, err);
}

bool Options::SetInt(std::uint32_t id, OptionType type, std::int32_t value, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(id);
    if (it == instances_.end()) {
        err = "invalid option id '" + std::to_string(id) + "'";
        return false;
    }
    return it->second.SetInt(type, value, err);
}

bool Options::SetString(std::uint32_t id, OptionType type, std::string_view value, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(id);
    if (it == instances_.end()) {
        err = "invalid option id '" + std::to_string(id) + "'";
        return false;
    }
    return it->second.SetString(type, value, err);
}

bool Options::GetCopy(std::uint32_t id, ConnectionOptions& out) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(id);
    if (it == instances_.end()) {
        return false;
    }
    out = it->second;
    return true;
}

bool Options::SetGlobal(GlobalOption opt, std::int32_t value) {
    std::lock_guard<std::mutex> lock(mutex_);
    switch (opt) {
        case GlobalOption::DuplicateConnections:
            duplicate_connections_ = value != 0;
            return true;
        case GlobalOption::DuplicateConnectionWarning:
            duplicate_connection_warning_ = value != 0;
            return true;
        case GlobalOption::SlowQueryMs:
            slow_query_ms_.store(value > 0 ? static_cast<std::uint32_t>(value) : 0u, std::memory_order_relaxed);
            return true;
        case GlobalOption::SyncQueryTimeoutMs:
            sync_query_timeout_ms_.store(value > 0 ? static_cast<std::uint32_t>(value) : 0u,
                                         std::memory_order_relaxed);
            return true;
        case GlobalOption::SyncQueryErrorCallback:
            sync_query_error_callback_ = value != 0;
            return true;
        default:
            return false;
    }
}

bool Options::GetGlobal(GlobalOption opt) const {
    std::lock_guard<std::mutex> lock(mutex_);
    switch (opt) {
        case GlobalOption::DuplicateConnections:
            return duplicate_connections_;
        case GlobalOption::DuplicateConnectionWarning:
            return duplicate_connection_warning_;
        case GlobalOption::SyncQueryErrorCallback:
            return sync_query_error_callback_;
        default:
            return false;
    }
}

bool Options::IsBoolOption(OptionType type) {
    return type == OptionType::AutoReconnect ||
           type == OptionType::MultiStatements ||
           type == OptionType::SslEnable;
}

bool Options::IsIntOption(OptionType type) {
    return type == OptionType::PoolSize || type == OptionType::ServerPort;
}

bool Options::IsStringOption(OptionType type) {
    return type == OptionType::SslKeyFile ||
           type == OptionType::SslCertFile ||
           type == OptionType::SslCaFile ||
           type == OptionType::SslCaPath ||
           type == OptionType::SslCipher;
}

} // namespace mysqlplus
