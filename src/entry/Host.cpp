#include "entry/Host.hpp"

#include "amx/DebugTrace.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Dispatcher.hpp"
#include "core/Logger.hpp"
#include "core/Options.hpp"
#include "db/Handle.hpp"
#include "db/Result.hpp"
#include "natives/PlusNatives.hpp"
#include "orm/Orm.hpp"
#include "mysqlplus/Version.hpp"

#include <mysql.h>
#include <cstdlib>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace mysqlplus {

namespace {

std::mutex g_guard_mutex;

#ifdef _WIN32
constexpr const wchar_t* kGuardEnvNameW = L"MYSQLPLUS_ACTIVE_PID";

std::wstring CurrentPidWide() {
    return std::to_wstring(static_cast<unsigned long>(GetCurrentProcessId()));
}
#else
constexpr const char* kGuardEnvName = "MYSQLPLUS_ACTIVE_PID";

std::string CurrentPidStr() {
    return std::to_string(static_cast<long>(getpid()));
}
#endif

} // namespace

Host& Host::Instance() {
    static Host instance;
    return instance;
}

bool Host::TryAcquireProcessGuard() {
    std::lock_guard<std::mutex> lock(g_guard_mutex);
#ifdef _WIN32
    const std::wstring my_pid = CurrentPidWide();
    wchar_t buf[64]{};
    const DWORD len = GetEnvironmentVariableW(kGuardEnvNameW, buf, 64);
    if (len > 0 && len < 64 && my_pid == buf) {
        return false;
    }
    return SetEnvironmentVariableW(kGuardEnvNameW, my_pid.c_str()) != 0;
#else
    const std::string my_pid = CurrentPidStr();
    const char* existing = std::getenv(kGuardEnvName);
    if (existing && my_pid == existing) {
        return false;
    }
    return ::setenv(kGuardEnvName, my_pid.c_str(), 1) == 0;
#endif
}

void Host::ReleaseProcessGuard() {
    std::lock_guard<std::mutex> lock(g_guard_mutex);
#ifdef _WIN32
    const std::wstring my_pid = CurrentPidWide();
    wchar_t buf[64]{};
    const DWORD len = GetEnvironmentVariableW(kGuardEnvNameW, buf, 64);
    if (len > 0 && len < 64 && my_pid == buf) {
        SetEnvironmentVariableW(kGuardEnvNameW, nullptr);
    }
#else
    const std::string my_pid = CurrentPidStr();
    const char* existing = std::getenv(kGuardEnvName);
    if (existing && my_pid == existing) {
        ::unsetenv(kGuardEnvName);
    }
#endif
}

bool Host::Initialize(std::string_view log_time_format, bool debug_info_enabled, ConsoleLogFn console_log) {
    if (initialized_) {
        return true;
    }

    if (!TryAcquireProcessGuard()) {
        if (console_log) {
            console_log(" >> plugin.mysql: SA-MP-MySQL-Plus is already active in this process "
                        "(do not load in both plugins/ and components/). Skipping duplicate instance.");
        }
        return false;
    }
    guard_acquired_ = true;
    console_log_ = std::move(console_log);

    debug_trace::SetEnabled(debug_info_enabled);
    debug_trace::ResetSearchPaths();

    Logger::Instance().Init(log_time_format, [this](const std::string& warn) {
        if (console_log_) {
            console_log_(std::string(" >> plugin.mysql: [WARNING] ") + warn);
        }
    });

    if (mysql_library_init(0, nullptr, nullptr) != 0) {
        if (console_log_) {
            console_log_(" >> plugin.mysql: can't initialize MySQL library.");
        }
        Logger::Instance().Shutdown();
        ReleaseProcessGuard();
        guard_acquired_ = false;
        return false;
    }
    mysql_lib_initialized_ = true;

    Options::Instance().Reset();
    db::CacheManager::Instance().Reset();
    orm::OrmManager::Instance().Clear();
    Dispatcher::Instance().Clear();
    ScriptRegistry::Instance().Clear();

    initialized_ = true;
    if (console_log_) {
        console_log_(std::string(" >> plugin.mysql: SA-MP-MySQL-Plus v") +
                     version::kString + " successfully loaded.");
    }
    return true;
}

void Host::Shutdown() {
    if (!initialized_) {
        if (guard_acquired_) {
            ReleaseProcessGuard();
            guard_acquired_ = false;
        }
        return;
    }

    if (console_log_) {
        console_log_("plugin.mysql: Unloading SA-MP-MySQL-Plus...");
    }

    db::HandleManager::Instance().ShutdownAll();
    ScriptRegistry::Instance().Clear();
    Dispatcher::Instance().Process();
    Dispatcher::Instance().Clear();
    natives::ReleaseAllScriptObjects();
    orm::OrmManager::Instance().Clear();
    db::CacheManager::Instance().Reset();
    Options::Instance().Reset();

    Logger::Instance().Shutdown();

    if (mysql_lib_initialized_) {
        mysql_library_end();
        mysql_lib_initialized_ = false;
    }

    initialized_ = false;
    if (guard_acquired_) {
        ReleaseProcessGuard();
        guard_acquired_ = false;
    }

    if (console_log_) {
        console_log_("plugin.mysql: SA-MP-MySQL-Plus unloaded.");
        console_log_ = nullptr;
    }
}

void Host::OnAmxLoad(AMX* amx) {
    if (!initialized_ || !amx) {
        return;
    }
    ScriptRegistry::Instance().Register(amx);
    Logger::Instance().OnAmxLoad(amx);
}

void Host::OnAmxUnload(AMX* amx) {
    if (!amx) {
        return;
    }
    Logger::Instance().OnAmxUnload(amx);
    ScriptRegistry::Instance().Unregister(amx);
    orm::OrmManager::Instance().OnAmxUnload(amx);
    natives::ReleaseScriptObjects(amx);
}

void Host::OnTick() {
    if (!initialized_) {
        return;
    }
    Logger::Instance().FlushConsoleWarnings();
    Dispatcher::Instance().Process();
    natives::PollConnectionChanges();
}

} // namespace mysqlplus
