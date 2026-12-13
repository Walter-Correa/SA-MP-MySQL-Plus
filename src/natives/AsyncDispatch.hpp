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

void LogDebugReturn(AMX* amx, std::string_view native_name, cell value);

std::shared_ptr<db::Handle> RequireHandle(AMX* amx, cell raw_id, std::string_view native_name);

std::string FormatQueryErrorLog(const db::QueryOutcome& outcome);

// Captures originator AMX generation, optional callback, error recursion depth, and deferred stack trace.
struct AsyncDispatchContext {
    AMX* amx = nullptr;
    std::uint64_t generation = 0;
    std::uint32_t handle_id = 0;
    std::string callback_name;
    std::shared_ptr<Callback> callback;
    std::uint32_t parent_error_depth = 0;
    std::vector<ucell> deferred_trace;
    std::vector<Logger::LogCoreFrame> deferred_logcore_trace;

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

    // Writes a message with the script line that sent the query.
    void LogWithOrigin(LogLevel level, const std::string& msg) const;
};

// SLOW_QUERY_MS: one WARNING per query that took the limit or longer. The first is for the server thread, the second
// for a worker that runs several statements with one context.
void ReportSlowSyncQuery(AMX* amx, const db::QueryOutcome& outcome, std::string_view sql);
void PostSlowQuery(const AsyncDispatchContext& ctx, const db::QueryOutcome& outcome, const std::string& sql);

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
