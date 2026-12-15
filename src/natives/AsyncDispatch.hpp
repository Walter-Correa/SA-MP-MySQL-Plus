#pragma once

#include "amx/Callback.hpp"
#include "core/Logger.hpp"
#include "db/Handle.hpp"
#include "db/Query.hpp"
#include "db/Result.hpp"

#include <amx/amx.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mysqlplus::natives {

void WriteDebugReturn(AMX* amx, std::string_view native_name, cell value);
// Every native ends here, so the check stays inline.
inline void LogDebugReturn(AMX* amx, std::string_view native_name, cell value) {
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        WriteDebugReturn(amx, native_name, value);
    }
}

std::shared_ptr<db::Handle> RequireHandle(AMX* amx, cell raw_id, std::string_view native_name);

std::string FormatQueryErrorLog(const db::QueryOutcome& outcome);

// The script line that called a native, kept to be written in the log later.
struct ScriptOrigin {
    AMX* amx = nullptr;
    std::uint64_t generation = 0;
    std::vector<ucell> deferred_trace;
    std::vector<Logger::LogCoreFrame> deferred_logcore_trace;

    void CaptureTrace();
    void LogWithOrigin(LogLevel level, const std::string& msg) const;
};

// Captures originator AMX generation, optional callback, error recursion depth, and deferred stack trace.
struct AsyncDispatchContext : ScriptOrigin {
    std::uint32_t handle_id = 0;
    std::string callback_name;
    std::shared_ptr<Callback> callback;
    std::uint32_t parent_error_depth = 0;

    static bool Prepare(
        AMX* amx,
        std::string_view native_name,
        std::uint32_t handle_id,
        std::string callback_str,
        std::string_view format_str,
        const cell* params,
        std::size_t variadic_offset,
        AsyncDispatchContext& out,
        bool allow_unregistered = false);

    void ReportQueryError(unsigned int err_no, std::string_view err_msg, std::string_view sql) const;

    void ExecuteCallback(std::shared_ptr<db::ResultSet> active_result, bool bind_active_cache,
                         const cell* first_arg = nullptr) const;
};

// Slow queries (SLOW_QUERY_MS) and transactions saved only in part: one WARNING each, with the script line. The first
// is for the server thread, the second for a worker that runs several statements with one context.
void ReportSyncWarnings(AMX* amx, const db::QueryOutcome& outcome, std::string_view sql);
void PostQueryWarnings(const AsyncDispatchContext& ctx, const db::QueryOutcome& outcome, const std::string& sql);

// Logs the error of a query that ran on the server thread and, with SYNC_QUERY_ERROR_CALLBACK, calls OnQueryError.
void ReportSyncQueryError(AMX* amx, db::Handle& handle, const db::QueryOutcome& outcome);

// Called for each new saved cache. Warns when many are saved at the same time, with the script line that created
// most of them.
void NoteSavedCache(AMX* amx, std::uint32_t cache_id);
void ForgetSavedCaches();

// Body of mysql_query and mysql_stmt_query: runs the query on the server thread and activates its cache.
cell RunSyncQuery(AMX* amx, db::Handle& handle, std::string query, bool use_cache, std::string_view native_name);

// Shared async submission helper for mysql_tquery, mysql_pquery, and ORM async queries.
bool SubmitAsyncQuery(
    const std::shared_ptr<db::Handle>& handle,
    AsyncDispatchContext ctx,
    std::string sql,
    bool parallel,
    bool bind_active_cache,
    bool need_result_without_callback = false,
    std::function<void(const AsyncDispatchContext&, const db::QueryOutcome&)> before_callback = nullptr,
    std::function<void()> after_callback = nullptr);

} // namespace mysqlplus::natives
