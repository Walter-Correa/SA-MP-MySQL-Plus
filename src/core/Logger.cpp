#include "core/Logger.hpp"

#include "amx/DebugTrace.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace mysqlplus {

namespace {

bool IsAllowedStrftimeSpec(char c) {
    switch (c) {
        case 'a': case 'A': case 'b': case 'B': case 'c': case 'C':
        case 'd': case 'D': case 'e': case 'F': case 'g': case 'G':
        case 'h': case 'H': case 'I': case 'j': case 'm': case 'M':
        case 'n': case 'p': case 'r': case 'R': case 'S': case 't':
        case 'T': case 'u': case 'U': case 'V': case 'w': case 'W':
        case 'x': case 'X': case 'y': case 'Y': case 'z': case 'Z':
        case '%':
            return true;
        default:
            return false;
    }
}

// The log-core shipped with R41-4 exports exactly these eight C functions. Only that interface is used;
// any other log-core build (or log-core2) is treated as unknown and never called.
constexpr const char* kKnownLogCoreExports[] = {
    "samplog_EraseAmx",   "samplog_Exit",       "samplog_GetAmxFunctionCallTrace", "samplog_GetLastAmxFunctionCall",
    "samplog_Init",       "samplog_LogMessage", "samplog_LogNativeCall",           "samplog_RegisterAmx",
};

#ifdef _WIN32
bool HasExactlyKnownExports(HMODULE mod) {
    const auto* base = reinterpret_cast<const unsigned char*>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) {
        return false;
    }
    const auto* exp = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    constexpr std::size_t kCount = sizeof(kKnownLogCoreExports) / sizeof(kKnownLogCoreExports[0]);
    if (exp->NumberOfNames != kCount) {
        return false;
    }
    const auto* names = reinterpret_cast<const DWORD*>(base + exp->AddressOfNames);
    for (DWORD i = 0; i < exp->NumberOfNames; ++i) {
        const char* name = reinterpret_cast<const char*>(base + names[i]);
        bool known = false;
        for (const char* k : kKnownLogCoreExports) {
            if (std::strcmp(name, k) == 0) {
                known = true;
                break;
            }
        }
        if (!known) {
            return false;
        }
    }
    return true;
}
#endif

} // namespace

// What is loaded in the process right now. Cheap enough for the writer thread to call about once a second.
Logger::LogCorePresence Logger::ProbeLogCore() {
#ifdef _WIN32
    if (GetModuleHandleW(L"log-core2.dll") != nullptr) {
        return LogCorePresence::Unknown;
    }
    HMODULE mod = GetModuleHandleW(L"log-core.dll");
    if (mod == nullptr) {
        return LogCorePresence::None;
    }
    return HasExactlyKnownExports(mod) ? LogCorePresence::Known : LogCorePresence::Unknown;
#else
    if (void* h2 = dlopen("log-core2.so", RTLD_NOLOAD | RTLD_LAZY)) {
        dlclose(h2);
        return LogCorePresence::Unknown;
    }
    void* h = dlopen("log-core.so", RTLD_NOLOAD | RTLD_LAZY);
    if (h == nullptr) {
        return LogCorePresence::None;
    }
    bool all = true;
    for (const char* k : kKnownLogCoreExports) {
        if (dlsym(h, k) == nullptr) {
            all = false;
            break;
        }
    }
    dlclose(h);
    return all ? LogCorePresence::Known : LogCorePresence::Unknown;
#endif
}

// Pins log-core (so it stays loaded while the Plus uses it) and registers as one more log-core user.
bool Logger::AttachLogCore() {
#ifdef _WIN32
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(0, L"log-core.dll", &mod) || mod == nullptr) {
        return false;
    }
    auto init = reinterpret_cast<LogCoreInitFn>(GetProcAddress(mod, "samplog_Init"));
    auto exit_fn = reinterpret_cast<LogCoreExitFn>(GetProcAddress(mod, "samplog_Exit"));
    auto log_fn = reinterpret_cast<LogCoreMessageFn>(GetProcAddress(mod, "samplog_LogMessage"));
    auto reg_fn = reinterpret_cast<LogCoreRegisterAmxFn>(GetProcAddress(mod, "samplog_RegisterAmx"));
    auto erase_fn = reinterpret_cast<LogCoreEraseAmxFn>(GetProcAddress(mod, "samplog_EraseAmx"));
    auto trace_fn = reinterpret_cast<LogCoreGetTraceFn>(GetProcAddress(mod, "samplog_GetAmxFunctionCallTrace"));
    if (!init || !exit_fn || !log_fn) {
        FreeLibrary(mod);
        return false;
    }
#else
    void* mod = dlopen("log-core.so", RTLD_NOLOAD | RTLD_NOW);
    if (mod == nullptr) {
        return false;
    }
    auto init = reinterpret_cast<LogCoreInitFn>(dlsym(mod, "samplog_Init"));
    auto exit_fn = reinterpret_cast<LogCoreExitFn>(dlsym(mod, "samplog_Exit"));
    auto log_fn = reinterpret_cast<LogCoreMessageFn>(dlsym(mod, "samplog_LogMessage"));
    auto reg_fn = reinterpret_cast<LogCoreRegisterAmxFn>(dlsym(mod, "samplog_RegisterAmx"));
    auto erase_fn = reinterpret_cast<LogCoreEraseAmxFn>(dlsym(mod, "samplog_EraseAmx"));
    auto trace_fn = reinterpret_cast<LogCoreGetTraceFn>(dlsym(mod, "samplog_GetAmxFunctionCallTrace"));
    if (!init || !exit_fn || !log_fn) {
        dlclose(mod);
        return false;
    }
#endif
    init();
    logcore_module_ = mod;
    logcore_exit_ = exit_fn;
    logcore_log_ = log_fn;
    {
        std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
        logcore_register_amx_ = reg_fn;
        logcore_erase_amx_ = erase_fn;
        logcore_get_trace_ = trace_fn;
    }
    if (reg_fn && erase_fn && trace_fn) {
        logcore_amx_ready_.store(true, std::memory_order_release);
    }
    return true;
}

void Logger::DetachLogCore() {
    logcore_amx_ready_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
        logcore_register_amx_ = nullptr;
        logcore_erase_amx_ = nullptr;
        logcore_get_trace_ = nullptr;
        registered_amxs_.clear();
    }
    if (logcore_module_ == nullptr) {
        return;
    }
    if (logcore_exit_) {
        logcore_exit_();
    }
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(logcore_module_));
#else
    dlclose(logcore_module_);
#endif
    logcore_module_ = nullptr;
    logcore_exit_ = nullptr;
    logcore_log_ = nullptr;
}

namespace {

const char* LevelTag(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warning: return "WARNING";
        case LogLevel::Error: return "ERROR";
        default: return "INFO";
    }
}

} // namespace

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

Logger::~Logger() {
    Shutdown();
}

bool Logger::NormalizeTimeFormat(std::string_view raw, std::string& out_fmt) {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r' || raw.back() == '\n')) {
        raw.remove_suffix(1);
    }

    std::string candidate;
    candidate.reserve(raw.size());
    for (char ch : raw) {
        if (ch != '[' && ch != ']' && ch != '(' && ch != ')') {
            candidate.push_back(ch);
        }
    }
    if (candidate.empty() || candidate.size() > 128) {
        return false;
    }

    for (std::size_t i = 0; i < candidate.size(); ++i) {
        if (candidate[i] == '%') {
            if (i + 1 >= candidate.size()) {
                return false;
            }
            std::size_t spec_idx = i + 1;
#ifdef _WIN32
            if (candidate[spec_idx] == '#') {
                ++spec_idx;
            }
#else
            if (candidate[spec_idx] == '-') {
                ++spec_idx;
            }
#endif
            if (spec_idx >= candidate.size() || !IsAllowedStrftimeSpec(candidate[spec_idx])) {
                return false;
            }
            if (spec_idx != i + 1 && candidate[spec_idx] == '%') {
                return false;
            }
            i = spec_idx;
        }
    }

    std::tm sample_tm{};
    sample_tm.tm_year = 126;
    sample_tm.tm_mon = 0;
    sample_tm.tm_mday = 15;
    sample_tm.tm_hour = 12;
    sample_tm.tm_min = 30;
    sample_tm.tm_sec = 45;
    char probe[256]{};
    if (std::strftime(probe, sizeof(probe), candidate.c_str(), &sample_tm) == 0) {
        return false;
    }

    out_fmt = std::move(candidate);
    return true;
}

std::string Logger::FormatLevelList(std::uint32_t mask) {
    std::string out;
    auto append = [&](LogLevel lvl, const char* name) {
        if ((mask & static_cast<std::uint32_t>(lvl)) != 0) {
            if (!out.empty()) {
                out.append(", ");
            }
            out.append(name);
        }
    };
    append(LogLevel::Debug, "debug");
    append(LogLevel::Info, "info");
    append(LogLevel::Warning, "warning");
    append(LogLevel::Error, "error");
    if (out.empty()) {
        return "none";
    }
    return out;
}

void Logger::Init(std::string_view time_format, ConsoleWarnFn console_warn) {
    Shutdown();

    console_warn_ = std::move(console_warn);
    logcore_at_init_ = ProbeLogCore();
    level_mask_.store(static_cast<std::uint32_t>(LogLevel::Error | LogLevel::Warning), std::memory_order_relaxed);
    dropped_count_.store(0, std::memory_order_relaxed);
    file_logging_disabled_.store(false, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(console_mutex_);
        pending_console_warns_.clear();
    }

    std::string normalized;
    bool invalid_time_fmt = false;
    if (time_format.empty()) {
        time_format_ = "%x %X";
    } else if (NormalizeTimeFormat(time_format, normalized)) {
        time_format_ = std::move(normalized);
    } else {
        time_format_ = "%x %X";
        invalid_time_fmt = true;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.clear();
        stopping_ = false;
    }

    initialized_.store(true, std::memory_order_release);
    startup_logcore_done_.store(logcore_at_init_ != LogCorePresence::Known, std::memory_order_release);
    try {
        worker_ = std::thread(&Logger::WriterThreadMain, this);
    } catch (const std::exception& ex) {
        startup_logcore_done_.store(true, std::memory_order_release);
        DisableFileLoggingAndDrain();
        QueueConsoleWarning(std::string("Failed to start logger thread (") + ex.what() + "); continuing without log files.");
    } catch (...) {
        startup_logcore_done_.store(true, std::memory_order_release);
        DisableFileLoggingAndDrain();
        QueueConsoleWarning("Failed to start logger thread; continuing without log files.");
    }

    if (logcore_at_init_ == LogCorePresence::Known) {
        const auto wait_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (!startup_logcore_done_.load(std::memory_order_acquire) &&
               std::chrono::steady_clock::now() < wait_deadline) {
            std::this_thread::yield();
        }
    }

    FlushConsoleWarnings();

    if (invalid_time_fmt) {
        if (console_warn_) {
            console_warn_("Invalid log timestamp format; falling back to default '%x %X'.");
        }
        Log(LogLevel::Warning, "Invalid log timestamp format; falling back to default '%x %X'.");
    }
}

void Logger::Shutdown() {
    if (!initialized_.exchange(false, std::memory_order_acq_rel)) {
        if (worker_.joinable()) {
            worker_.join();
        }
        FlushConsoleWarnings();
        console_warn_ = nullptr;
        return;
    }

    EraseRegisteredAmxs();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_one();

    if (worker_.joinable()) {
        worker_.join();
    }
    FlushConsoleWarnings();
    console_warn_ = nullptr;
}

void Logger::QueueConsoleWarning(std::string msg) {
    try {
        std::lock_guard<std::mutex> lock(console_mutex_);
        pending_console_warns_.push_back(std::move(msg));
    } catch (...) {
    }
}

void Logger::SyncLogCoreAmxLocked() {
    if (!logcore_register_amx_) {
        return;
    }
    for (AMX* amx : loaded_amxs_) {
        bool already = false;
        for (AMX* reg : registered_amxs_) {
            if (reg == amx) {
                already = true;
                break;
            }
        }
        if (!already) {
            logcore_register_amx_(amx);
            registered_amxs_.push_back(amx);
        }
    }
}

void Logger::RequestLateLogCoreProbe() {
    if (logcore_at_init_ != LogCorePresence::None || logcore_amx_ready_.load(std::memory_order_acquire) ||
        !initialized_.load(std::memory_order_acquire) || file_logging_disabled_.load(std::memory_order_acquire) ||
        !worker_.joinable()) {
        return;
    }
    const std::uint32_t before = late_probe_done_.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        late_probe_requested_.store(true, std::memory_order_release);
    }
    cv_.notify_one();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    while (late_probe_done_.load(std::memory_order_acquire) == before &&
           !file_logging_disabled_.load(std::memory_order_acquire) &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void Logger::OnAmxLoad(AMX* amx) {
    if (!amx) {
        return;
    }
    RequestLateLogCoreProbe();
    std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
    bool exists = false;
    for (AMX* a : loaded_amxs_) {
        if (a == amx) {
            exists = true;
            break;
        }
    }
    if (!exists) {
        loaded_amxs_.push_back(amx);
    }
    if (logcore_amx_ready_.load(std::memory_order_acquire)) {
        SyncLogCoreAmxLocked();
    }
}

void Logger::OnAmxUnload(AMX* amx) {
    if (!amx) {
        return;
    }
    std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
    for (auto it = loaded_amxs_.begin(); it != loaded_amxs_.end(); ++it) {
        if (*it == amx) {
            loaded_amxs_.erase(it);
            break;
        }
    }
    for (auto it = registered_amxs_.begin(); it != registered_amxs_.end(); ++it) {
        if (*it == amx) {
            registered_amxs_.erase(it);
            if (logcore_amx_ready_.load(std::memory_order_acquire) && logcore_erase_amx_) {
                logcore_erase_amx_(amx);
            }
            break;
        }
    }
}

// open.mp frees the components before the scripts unload, so the scripts still loaded at shutdown are
// taken out of log-core here; on SA-MP every script has unloaded (AmxUnload) by now and the list is empty.
void Logger::EraseRegisteredAmxs() {
    std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
    if (logcore_amx_ready_.load(std::memory_order_acquire) && logcore_erase_amx_) {
        for (AMX* amx : registered_amxs_) {
            logcore_erase_amx_(amx);
        }
    }
    registered_amxs_.clear();
    loaded_amxs_.clear();
}

void Logger::FlushConsoleWarnings() {
    if (logcore_amx_ready_.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
        SyncLogCoreAmxLocked();
    }
    if (!console_warn_) {
        std::lock_guard<std::mutex> lock(console_mutex_);
        pending_console_warns_.clear();
        return;
    }
    std::vector<std::string> local;
    {
        std::lock_guard<std::mutex> lock(console_mutex_);
        local.swap(pending_console_warns_);
    }
    for (const auto& msg : local) {
        console_warn_(msg);
    }
}

void Logger::DisableFileLoggingAndDrain() {
    file_logging_disabled_.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
}

void Logger::SetLogLevel(std::uint32_t level_mask) {
    const std::uint32_t masked = level_mask & static_cast<std::uint32_t>(LogLevel::All);
    const std::uint32_t old_mask = level_mask_.exchange(masked, std::memory_order_relaxed);
    if (IsEnabled(LogLevel::Info)) {
        const std::string msg = "changed log level from '" + FormatLevelList(old_mask) +
                                "' to '" + FormatLevelList(masked) + "'";
        Log(LogLevel::Info, msg);
    }
}

void Logger::Log(LogLevel level, std::string_view message, std::string_view trace) {
    if (!IsEnabled(level)) {
        return;
    }
    if (!initialized_.load(std::memory_order_acquire) || file_logging_disabled_.load(std::memory_order_acquire)) {
        return;
    }

    const auto now = std::chrono::system_clock::now();
    const std::int64_t epoch_sec = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();

    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) {
        return;
    }
    if (queue_.size() >= kMaxQueueSize) {
        dropped_count_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    Entry entry;
    entry.level = level;
    entry.epoch_sec = epoch_sec;
    entry.message.assign(message);
    entry.trace.assign(trace);
    queue_.push_back(std::move(entry));
    cv_.notify_one();
}

namespace {

constexpr unsigned int kMaxLogCoreFrames = 32u;
constexpr std::size_t kMaxLogCoreNameLength = 4096;

std::size_t BoundedNameLength(const char* s) {
    std::size_t n = 0;
    while (n < kMaxLogCoreNameLength && s[n] != '\0') {
        ++n;
    }
    return n;
}

} // namespace

// Runs on the thread of the native, while the script is loaded and log-core's strings are valid; the
// names are copied here so nothing later reads memory log-core may already have freed.
std::vector<Logger::LogCoreFrame> Logger::CaptureLogCoreTrace(AMX* amx) {
    std::vector<LogCoreFrame> lc_trace;
    if (!amx || !logcore_amx_ready_.load(std::memory_order_acquire)) {
        return lc_trace;
    }
    std::lock_guard<std::mutex> lock(logcore_amx_mutex_);
    if (logcore_amx_ready_.load(std::memory_order_relaxed) && logcore_get_trace_) {
        SyncLogCoreAmxLocked();
        LogCoreCallInfo buf[kMaxLogCoreFrames]{};
        const unsigned int n = logcore_get_trace_(amx, buf, kMaxLogCoreFrames);
        const unsigned int capped = (n > kMaxLogCoreFrames) ? kMaxLogCoreFrames : n;
        lc_trace.resize(capped);
        for (unsigned int i = 0; i < capped; ++i) {
            LogCoreFrame& frame = lc_trace[i];
            frame.line = buf[i].line;
            if (buf[i].file) {
                frame.has_file = true;
                frame.file.assign(buf[i].file, BoundedNameLength(buf[i].file));
            }
            if (buf[i].function) {
                frame.has_function = true;
                frame.function.assign(buf[i].function, BoundedNameLength(buf[i].function));
            }
        }
    }
    return lc_trace;
}

void Logger::LogWithLogCoreTrace(LogLevel level, std::string_view message, std::vector<LogCoreFrame> trace) {
    if (!IsEnabled(level)) {
        return;
    }
    if (!initialized_.load(std::memory_order_acquire) || file_logging_disabled_.load(std::memory_order_acquire)) {
        return;
    }
    const auto now = std::chrono::system_clock::now();
    const std::int64_t epoch_sec = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) {
        return;
    }
    if (queue_.size() >= kMaxQueueSize) {
        dropped_count_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    Entry entry;
    entry.level = level;
    entry.epoch_sec = epoch_sec;
    entry.message.assign(message);
    entry.logcore_trace = std::move(trace);
    queue_.push_back(std::move(entry));
    cv_.notify_one();
}

void Logger::CaptureTraceAndLog(LogLevel level, AMX* amx, std::string_view message) {
    if (!IsEnabled(level)) {
        return;
    }
    if (!initialized_.load(std::memory_order_acquire) || file_logging_disabled_.load(std::memory_order_acquire)) {
        return;
    }
    if (amx && logcore_amx_ready_.load(std::memory_order_acquire)) {
        LogWithLogCoreTrace(level, message, CaptureLogCoreTrace(amx));
        return;
    }

    std::string trace;
    if (amx) {
        trace = debug_trace::CaptureAndResolve(amx);
    }
    Log(level, message, trace);
}

void Logger::LogWithAmxTrace(LogLevel level, AMX* amx, std::string_view message) {
    CaptureTraceAndLog(level, amx, message);
}

void Logger::LogNative(LogLevel level, AMX* amx, std::string_view native_name, std::string_view message) {
    if (!IsEnabled(level)) {
        return;
    }
    std::string full;
    full.reserve(native_name.size() + 2 + message.size());
    full.append(native_name);
    full.append(": ");
    full.append(message);

    CaptureTraceAndLog(level, amx, full);
}

std::string Logger::FormatTimestamp(std::int64_t epoch_sec) const {
    const std::time_t tt = static_cast<std::time_t>(epoch_sec);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    char buf[256]{};
    const std::size_t n = std::strftime(buf, sizeof(buf), time_format_.c_str(), &tm_val);
    if (n == 0) {
        return "00/00/00 00:00:00";
    }
    return std::string(buf, n);
}

void Logger::WriterThreadMain() {
    static constexpr const char kUnknownLogCoreMsg[] =
        "An unknown log-core build is loaded; errors and warnings are written only to "
        "'logs/plugins/mysql.log', not to 'logs/errors.log' or 'logs/warnings.log'.";
    bool bridged = false;
    try {
        std::error_code ec;
        std::filesystem::create_directories("logs/plugins", ec);
        if (ec) {
            QueueConsoleWarning("Failed to create 'logs/plugins' directory: " + ec.message());
            DisableFileLoggingAndDrain();
            return;
        }

        LogCorePresence presence = logcore_at_init_;
        if (presence == LogCorePresence::Known) {
            bridged = AttachLogCore();
            if (!bridged) {
                presence = LogCorePresence::Unknown;
            }
        }
        startup_logcore_done_.store(true, std::memory_order_release);

        std::ofstream mysql_file;
        std::ofstream errors_file;
        std::ofstream warnings_file;
        if (!bridged) {
            if (presence == LogCorePresence::None) {
                // Truncate once on startup, then reopen in append mode so a log-core loaded later cannot
                // desynchronize our file write offset into zero-filled holes.
                { std::ofstream("logs/errors.log", std::ios::out | std::ios::trunc); }
                { std::ofstream("logs/warnings.log", std::ios::out | std::ios::trunc); }
                errors_file.open("logs/errors.log", std::ios::out | std::ios::app);
                warnings_file.open("logs/warnings.log", std::ios::out | std::ios::app);
            } else {
                QueueConsoleWarning(kUnknownLogCoreMsg);
            }
            mysql_file.open("logs/plugins/mysql.log", std::ios::out | std::ios::app);
            if (!mysql_file.is_open()) {
                QueueConsoleWarning("Failed to open 'logs/plugins/mysql.log' for writing.");
            }
            if (!mysql_file.is_open() && !errors_file.is_open() && !warnings_file.is_open()) {
                DisableFileLoggingAndDrain();
                return;
            }
        }

        std::int64_t cached_sec = -1;
        std::string cached_ts;

        auto get_timestamp = [&](std::int64_t epoch_sec) -> const std::string& {
            if (epoch_sec != cached_sec) {
                cached_sec = epoch_sec;
                cached_ts = FormatTimestamp(epoch_sec);
            }
            return cached_ts;
        };

        // A log-core loaded after the Plus (by a plugin later in the load order) is picked up here,
        // before the next batch is written: always before the first batch, then at most once a second.
        auto next_probe = std::chrono::steady_clock::now();
        auto probe_late_logcore = [&](bool forced) {
            if (bridged || presence != LogCorePresence::None) {
                return;
            }
            const auto now = std::chrono::steady_clock::now();
            if (!forced && now < next_probe) {
                return;
            }
            next_probe = now + std::chrono::seconds(1);
            const LogCorePresence p = ProbeLogCore();
            if (p == LogCorePresence::None) {
                return;
            }
            if (p == LogCorePresence::Known && AttachLogCore()) {
                bridged = true;
                presence = LogCorePresence::Known;
                mysql_file.close();
                errors_file.close();
                warnings_file.close();
                return;
            }
            presence = LogCorePresence::Unknown;
            errors_file.close();
            warnings_file.close();
            QueueConsoleWarning(kUnknownLogCoreMsg);
        };

        auto flush_bridged = [&](const std::deque<Entry>& batch, bool is_stopping) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1800);
            std::size_t written = 0;
            std::string line;
            for (const auto& e : batch) {
                if (is_stopping && (written & 255u) == 0 && std::chrono::steady_clock::now() >= deadline) {
                    dropped_count_.fetch_add(batch.size() - written, std::memory_order_relaxed);
                    break;
                }
                line.assign(e.message);
                if (!e.logcore_trace.empty()) {
                    LogCoreCallInfo call_info[kMaxLogCoreFrames]{};
                    unsigned int count = 0;
                    for (const auto& frame : e.logcore_trace) {
                        if (count == kMaxLogCoreFrames) {
                            break;
                        }
                        call_info[count].line = frame.line;
                        call_info[count].file = frame.has_file ? frame.file.c_str() : nullptr;
                        call_info[count].function = frame.has_function ? frame.function.c_str() : nullptr;
                        ++count;
                    }
                    logcore_log_("plugins/mysql", static_cast<int>(e.level), line.c_str(), call_info, count);
                } else {
                    if (!e.trace.empty()) {
                        line.push_back(' ');
                        line.append(e.trace);
                    }
                    logcore_log_("plugins/mysql", static_cast<int>(e.level), line.c_str(), nullptr, 0u);
                }
                ++written;
            }
            const std::uint64_t dropped = dropped_count_.exchange(0, std::memory_order_relaxed);
            if (dropped > 0) {
                line = "logger dropped " + std::to_string(dropped) + " log lines due to queue limit";
                logcore_log_("plugins/mysql", static_cast<int>(LogLevel::Warning), line.c_str(), nullptr, 0u);
            }
        };

        auto flush_batch = [&](const std::deque<Entry>& batch, bool is_stopping) {
            if (bridged) {
                flush_bridged(batch, is_stopping);
                return;
            }
            std::string mysql_buf;
            std::string err_buf;
            std::string warn_buf;

            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1800);
            std::size_t written = 0;

            for (const auto& e : batch) {
                if (is_stopping && (written & 255u) == 0 && std::chrono::steady_clock::now() >= deadline) {
                    dropped_count_.fetch_add(batch.size() - written, std::memory_order_relaxed);
                    break;
                }
                const std::string& ts = get_timestamp(e.epoch_sec);
                mysql_buf.push_back('[');
                mysql_buf.append(ts);
                mysql_buf.append("] [");
                mysql_buf.append(LevelTag(e.level));
                mysql_buf.append("] ");
                mysql_buf.append(e.message);
                if (!e.trace.empty()) {
                    mysql_buf.push_back(' ');
                    mysql_buf.append(e.trace);
                }
                mysql_buf.push_back('\n');

                if ((e.level == LogLevel::Error || e.level == LogLevel::Warning) &&
                    (errors_file.is_open() || warnings_file.is_open())) {
                    std::string& dst = (e.level == LogLevel::Error) ? err_buf : warn_buf;
                    dst.push_back('[');
                    dst.append(ts);
                    dst.append("] [plugins/mysql] ");
                    dst.append(e.message);
                    if (!e.trace.empty()) {
                        dst.push_back(' ');
                        dst.append(e.trace);
                    }
                    dst.push_back('\n');
                }
                ++written;
            }

            const std::uint64_t dropped = dropped_count_.exchange(0, std::memory_order_relaxed);
            if (dropped > 0) {
                const std::int64_t now_s = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                const std::string& ts = get_timestamp(now_s);
                mysql_buf.push_back('[');
                mysql_buf.append(ts);
                mysql_buf.append("] [WARNING] logger dropped ");
                mysql_buf.append(std::to_string(dropped));
                mysql_buf.append(" log lines due to queue limit\n");
            }

            if (!mysql_buf.empty() && mysql_file.is_open()) {
                mysql_file.write(mysql_buf.data(), static_cast<std::streamsize>(mysql_buf.size()));
                mysql_file.flush();
            }
            if (!err_buf.empty() && errors_file.is_open()) {
                errors_file.write(err_buf.data(), static_cast<std::streamsize>(err_buf.size()));
                errors_file.flush();
            }
            if (!warn_buf.empty() && warnings_file.is_open()) {
                warnings_file.write(warn_buf.data(), static_cast<std::streamsize>(warn_buf.size()));
                warnings_file.flush();
            }
        };

        for (;;) {
            std::deque<Entry> local;
            bool stop_now = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [&] {
                    return stopping_ || file_logging_disabled_.load(std::memory_order_relaxed) || !queue_.empty() ||
                           late_probe_requested_.load(std::memory_order_relaxed);
                });
                local.swap(queue_);
                stop_now = stopping_;
            }

            if (file_logging_disabled_.load(std::memory_order_relaxed)) {
                break;
            }

            const bool forced_probe = late_probe_requested_.exchange(false, std::memory_order_acq_rel);
            probe_late_logcore(forced_probe);
            if (forced_probe) {
                late_probe_done_.fetch_add(1, std::memory_order_acq_rel);
            }
            if (!local.empty()) {
                flush_batch(local, stop_now);
            } else if (stop_now) {
                flush_batch(local, true);
            }

            if (stop_now) {
                break;
            }
        }
    } catch (const std::exception& ex) {
        QueueConsoleWarning(std::string("Logger writer thread failed: ") + ex.what());
        DisableFileLoggingAndDrain();
    } catch (...) {
        QueueConsoleWarning("Logger writer thread failed with unknown error.");
        DisableFileLoggingAndDrain();
    }
    if (bridged) {
        DetachLogCore();
    }
}

} // namespace mysqlplus
