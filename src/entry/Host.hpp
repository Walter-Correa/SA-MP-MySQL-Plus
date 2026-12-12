#pragma once

#include <amx/amx.h>
#include <functional>
#include <string>
#include <string_view>

namespace mysqlplus {

class Host {
public:
    using ConsoleLogFn = std::function<void(const std::string&)>;

    static Host& Instance();

    // Acquires process-wide duplicate-load guard using process environment variable.
    // Returns false if another copy of SA-MP-MySQL-Plus is already active in this process.
    static bool TryAcquireProcessGuard();
    static void ReleaseProcessGuard();

    bool Initialize(std::string_view log_time_format, bool debug_info_enabled, ConsoleLogFn console_log);
    void Shutdown();

    bool IsInitialized() const { return initialized_; }

    void OnAmxLoad(AMX* amx);
    void OnAmxUnload(AMX* amx);
    void OnTick();

private:
    Host() = default;

    bool initialized_ = false;
    bool guard_acquired_ = false;
    bool mysql_lib_initialized_ = false;
    ConsoleLogFn console_log_;
};

} // namespace mysqlplus
