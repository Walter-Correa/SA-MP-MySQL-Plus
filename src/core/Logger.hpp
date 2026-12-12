#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

struct tagAMX;
typedef struct tagAMX AMX;

namespace mysqlplus {

enum class LogLevel : std::uint32_t {
    None = 0,
    Debug = 1,
    Info = 2,
    Warning = 4,
    Error = 8,
    All = Debug | Info | Warning | Error
};

inline constexpr LogLevel operator|(LogLevel a, LogLevel b) {
    return static_cast<LogLevel>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}

inline constexpr LogLevel operator&(LogLevel a, LogLevel b) {
    return static_cast<LogLevel>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}

class Logger {
public:
    using ConsoleWarnFn = std::function<void(const std::string&)>;

    static Logger& Instance();

    void Init(std::string_view time_format = "%x %X", ConsoleWarnFn console_warn = nullptr);
    void Shutdown();

    // Prints any warnings queued by the writer thread on the server main thread.
    void FlushConsoleWarnings();

    void SetLogLevel(std::uint32_t level_mask);
    std::uint32_t GetLogLevel() const {
        return level_mask_.load(std::memory_order_relaxed);
    }

    bool IsEnabled(LogLevel level) const {
        return (level_mask_.load(std::memory_order_relaxed) & static_cast<std::uint32_t>(level)) != 0;
    }

    // One frame as log-core hands it out and takes it back (its AmxFuncCallInfo).
    struct LogCoreCallInfo {
        std::int32_t line = 0;
        const char* file = nullptr;
        const char* function = nullptr;
    };
    static_assert(sizeof(void*) != 4 || sizeof(LogCoreCallInfo) == 12, "Unexpected AmxFuncCallInfo size");

    // A captured frame keeps its own copy of the names. The strings log-core returns belong to the script's
    // debug data, which log-core frees when the script unloads (samplog_EraseAmx), while a queued line or a
    // pending query can still be waiting to be written.
    struct LogCoreFrame {
        std::int32_t line = 0;
        bool has_file = false;
        bool has_function = false;
        std::string file;
        std::string function;
    };

    bool IsLogCoreTraceActive() const {
        return logcore_amx_ready_.load(std::memory_order_acquire);
    }
    std::vector<LogCoreFrame> CaptureLogCoreTrace(AMX* amx);
    void LogWithLogCoreTrace(LogLevel level, std::string_view message, std::vector<LogCoreFrame> trace);

    // Logs a preformatted message safely (never treats msg as a format string).
    void Log(LogLevel level, std::string_view message, std::string_view trace = {});

    // Logs a preformatted message with an AMX call trace (uses log-core trace when bridged).
    void LogWithAmxTrace(LogLevel level, AMX* amx, std::string_view message);

    // Convenience for native errors/debug: resolves AMX trace only if level is enabled.
    void LogNative(LogLevel level, AMX* amx, std::string_view native_name, std::string_view message);

    // Registers/unregisters loaded AMX instances for log-core trace resolution.
    void OnAmxLoad(AMX* amx);
    void OnAmxUnload(AMX* amx);

    // Validates and normalizes a strftime format string (removes all '[', ']', '(', ')').
    static bool NormalizeTimeFormat(std::string_view raw, std::string& out_fmt);

    static std::string FormatLevelList(std::uint32_t mask);

    std::uint64_t DroppedCount() const {
        return dropped_count_.load(std::memory_order_relaxed);
    }

private:
    Logger() = default;
    ~Logger();

    struct Entry {
        LogLevel level = LogLevel::Info;
        std::int64_t epoch_sec = 0;
        std::string message;
        std::string trace;
        std::vector<LogCoreFrame> logcore_trace;
    };

    // log-core (the logging library of R41-4) opens logs/errors.log and logs/warnings.log without
    // append and writes at its own offset, so a second writer of those files loses lines. When the
    // known log-core is loaded, the Plus writes every line through it (as R41-4 does); when an unknown
    // log-core is loaded, the Plus leaves the shared files alone and keeps only logs/plugins/mysql.log.
    enum class LogCorePresence { None, Known, Unknown };
    using LogCoreInitFn = void (*)();
    using LogCoreExitFn = void (*)();
    using LogCoreMessageFn = bool (*)(const char* module, int level, const char* msg, const void* call_info,
                                      unsigned int call_info_size);
    using LogCoreRegisterAmxFn = void (*)(AMX* amx);
    using LogCoreEraseAmxFn = void (*)(AMX* amx);
    using LogCoreGetTraceFn = unsigned int (*)(AMX* amx, void* info_buf, unsigned int info_size);
    static LogCorePresence ProbeLogCore();
    bool AttachLogCore();
    void DetachLogCore();
    void SyncLogCoreAmxLocked();
    void RequestLateLogCoreProbe();
    void EraseRegisteredAmxs();
    void CaptureTraceAndLog(LogLevel level, AMX* amx, std::string_view message);

    void QueueConsoleWarning(std::string msg);
    void DisableFileLoggingAndDrain();
    void WriterThreadMain();
    std::string FormatTimestamp(std::int64_t epoch_sec) const;

    static constexpr std::size_t kMaxQueueSize = 16384;

    std::atomic<std::uint32_t> level_mask_{static_cast<std::uint32_t>(LogLevel::Error | LogLevel::Warning)};
    std::atomic<bool> initialized_{false};
    std::atomic<bool> file_logging_disabled_{false};
    std::atomic<std::uint64_t> dropped_count_{0};

    std::string time_format_{"%x %X"};
    LogCorePresence logcore_at_init_ = LogCorePresence::None;
    // Owned by the writer thread.
    void* logcore_module_ = nullptr;
    LogCoreExitFn logcore_exit_ = nullptr;
    LogCoreMessageFn logcore_log_ = nullptr;
    std::atomic<bool> logcore_amx_ready_{false};
    std::atomic<bool> startup_logcore_done_{false};
    // A script load asks the writer thread to look for a log-core loaded after the Plus right away (open.mp
    // loads the legacy plugin that brings log-core after the components), so the first lines of that
    // script already carry its call frames.
    std::atomic<bool> late_probe_requested_{false};
    std::atomic<std::uint32_t> late_probe_done_{0};
    LogCoreRegisterAmxFn logcore_register_amx_ = nullptr;
    LogCoreEraseAmxFn logcore_erase_amx_ = nullptr;
    LogCoreGetTraceFn logcore_get_trace_ = nullptr;
    std::mutex logcore_amx_mutex_;
    std::vector<AMX*> loaded_amxs_;
    std::vector<AMX*> registered_amxs_;
    ConsoleWarnFn console_warn_;

    std::mutex console_mutex_;
    std::vector<std::string> pending_console_warns_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Entry> queue_;
    bool stopping_ = false;
    std::thread worker_;
};

} // namespace mysqlplus
