#include "natives/AsyncDispatch.hpp"

#include "amx/DebugTrace.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Dispatcher.hpp"
#include "core/Logger.hpp"
#include "core/Options.hpp"

#include <algorithm>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace mysqlplus::natives {

void WriteDebugReturn(AMX* amx, std::string_view native_name, cell value) {
    Logger::Instance().LogNative(LogLevel::Debug, amx, native_name, "return value: '" + std::to_string(value) + "'");
}

std::shared_ptr<db::Handle> RequireHandle(AMX* amx, cell raw_id, std::string_view native_name) {
    if (raw_id <= 0) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name,
                                     "invalid connection handle '" + std::to_string(raw_id) + "'");
        return nullptr;
    }
    auto handle = db::HandleManager::Instance().Get(static_cast<std::uint32_t>(raw_id));
    if (!handle) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name,
                                     "invalid connection handle '" + std::to_string(raw_id) + "'");
        return nullptr;
    }
    return handle;
}

std::string FormatQueryErrorLog(const db::QueryOutcome& outcome) {
    return "error #" + std::to_string(outcome.err_no) +
           " while executing query \"" + outcome.sql + "\": " + outcome.err_msg;
}

bool AsyncDispatchContext::Prepare(
    AMX* amx,
    std::string_view native_name,
    std::uint32_t handle_id,
    std::string callback_str,
    std::string_view format_str,
    const cell* params,
    std::size_t variadic_offset,
    AsyncDispatchContext& out,
    bool allow_unregistered) {

    const std::uint64_t generation = ScriptRegistry::Instance().GetGeneration(amx);
    if (generation == 0) {
        if (!allow_unregistered) {
            Logger::Instance().LogNative(LogLevel::Error, nullptr, native_name,
                                         "calling AMX is not a loaded script");
            return false;
        }

        // R41-4 compatibility: forked or foreign AMX instances (for example PawnPlus amx_forked)
        // still get their query executed; only the callback is dropped, because there is no
        // loaded script to run it in.
        if (!callback_str.empty()) {
            Logger::Instance().LogNative(LogLevel::Warning, nullptr, native_name,
                                         "callback '" + callback_str +
                                             "' ignored: calling AMX is not a loaded script");
        }
        out.amx = amx;
        out.generation = 0;
        out.handle_id = handle_id;
        out.callback_name = std::move(callback_str);
        out.callback = nullptr;
        out.parent_error_depth = Callback::ActiveErrorDepth();
        out.deferred_trace.clear();
        return true;
    }

    std::shared_ptr<Callback> callback;
    if (!callback_str.empty()) {
        CallbackError cb_err = CallbackError::None;
        std::string cb_err_msg;
        callback = Callback::Create(
            amx, callback_str, format_str, params, variadic_offset, cb_err, cb_err_msg, generation);
        if (!callback) {
            Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "callback error: " + cb_err_msg);
            return false;
        }
    }

    out.amx = amx;
    out.generation = generation;
    out.handle_id = handle_id;
    out.callback_name = std::move(callback_str);
    out.callback = std::move(callback);
    out.parent_error_depth = Callback::ActiveErrorDepth();
    out.deferred_trace.clear();
    out.deferred_logcore_trace.clear();
    if (Logger::Instance().IsEnabled(LogLevel::Error) ||
        (Options::Instance().SlowQueryMs() != 0 && Logger::Instance().IsEnabled(LogLevel::Warning))) {
        out.CaptureTrace();
    }
    return true;
}

void ScriptOrigin::CaptureTrace() {
    if (Logger::Instance().IsLogCoreTraceActive()) {
        deferred_logcore_trace = Logger::Instance().CaptureLogCoreTrace(amx);
    } else {
        deferred_trace = debug_trace::CaptureAddresses(amx);
    }
}

void ScriptOrigin::LogWithOrigin(LogLevel level, const std::string& msg) const {
    if (Logger::Instance().IsLogCoreTraceActive()) {
        Logger::Instance().LogWithLogCoreTrace(level, msg, deferred_logcore_trace);
        return;
    }
    std::string trace;
    if (ScriptRegistry::Instance().IsValid(amx, generation) && !deferred_trace.empty()) {
        trace = debug_trace::Resolve(amx, deferred_trace);
    }
    Logger::Instance().Log(level, msg, trace);
}

namespace {

std::string FormatSlowQuery(std::uint64_t total_ns, std::string_view sql, bool sync) {
    return "slow query: " + std::to_string(total_ns / 1000000u) + " ms" +
           (sync ? " with the server waiting" : "") + " (limit " +
           std::to_string(Options::Instance().SlowQueryMs()) + " ms): \"" + std::string(sql) + "\"";
}

std::string_view OutcomeSql(const db::QueryOutcome& outcome, std::string_view fallback) {
    if (!outcome.sql.empty()) {
        return outcome.sql;
    }
    if (outcome.result && !outcome.result->ExecutedQuery().empty()) {
        return outcome.result->ExecutedQuery();
    }
    return fallback;
}

} // namespace

void ReportSyncWarnings(AMX* amx, const db::QueryOutcome& outcome, std::string_view sql) {
    const bool slow = Options::Instance().IsSlow(outcome.total_ns);
    if ((!slow && outcome.warning.empty()) || !Logger::Instance().IsEnabled(LogLevel::Warning)) {
        return;
    }
    const std::string trace = debug_trace::CaptureAndResolve(amx);
    if (slow) {
        Logger::Instance().Log(
            LogLevel::Warning, FormatSlowQuery(outcome.total_ns, OutcomeSql(outcome, sql), true), trace);
    }
    if (!outcome.warning.empty()) {
        Logger::Instance().Log(LogLevel::Warning, outcome.warning, trace);
    }
}

void PostQueryWarnings(const AsyncDispatchContext& ctx, const db::QueryOutcome& outcome, const std::string& sql) {
    const bool slow = Options::Instance().IsSlow(outcome.total_ns);
    if ((!slow && outcome.warning.empty()) || !Logger::Instance().IsEnabled(LogLevel::Warning)) {
        return;
    }
    Dispatcher::Instance().Post(
        [ctx, warning = outcome.warning,
         slow_msg = slow ? FormatSlowQuery(outcome.total_ns, OutcomeSql(outcome, sql), false) : std::string{}]() {
            if (!slow_msg.empty()) {
                ctx.LogWithOrigin(LogLevel::Warning, slow_msg);
            }
            if (!warning.empty()) {
                ctx.LogWithOrigin(LogLevel::Warning, warning);
            }
        });
}

void ReportSyncQueryError(AMX* amx, db::Handle& handle, const db::QueryOutcome& outcome) {
    if (Logger::Instance().IsEnabled(LogLevel::Error)) {
        Logger::Instance().Log(LogLevel::Error, FormatQueryErrorLog(outcome), debug_trace::CaptureAndResolve(amx));
    }
    if (!Options::Instance().GetGlobal(GlobalOption::SyncQueryErrorCallback)) {
        return;
    }
    // The script is in the middle of a native: whatever OnQueryError does with caches and queries, the script finds
    // its active cache and mysql_errno as this query left them.
    auto active = db::CacheManager::Instance().TakeActive();
    // The log finds the script line of the native through these two, and running a public changes them.
    const cell cip = amx->cip;
    const cell frm = amx->frm;
    DispatchOnQueryError(amx, ScriptRegistry::Instance().GetGeneration(amx), outcome.err_no, outcome.err_msg, {},
                         outcome.sql, handle.Id(), Callback::ActiveErrorDepth());
    amx->cip = cip;
    amx->frm = frm;
    db::CacheManager::Instance().RestoreActive(std::move(active));
    handle.SetLastError(outcome.err_no, outcome.err_msg);
}

namespace {

constexpr std::size_t kManyCachesWarnAt = 1000;
// The script lines cost a little time to find, so they are kept only for the caches saved above this number.
constexpr std::size_t kKeepCacheOriginAt = kManyCachesWarnAt / 2;

struct CacheOrigin : ScriptOrigin {
    std::vector<ucell> stack;
};

// Server thread only.
std::unordered_map<std::uint32_t, CacheOrigin> g_cache_origins;
std::size_t g_next_cache_warning = kManyCachesWarnAt;

} // namespace

void NoteSavedCache(AMX* amx, std::uint32_t cache_id) {
    const auto& caches = db::CacheManager::Instance();
    const std::size_t count = caches.SavedCount();
    if (count < kKeepCacheOriginAt) {
        g_cache_origins.clear();
        return;
    }
    if (!Logger::Instance().IsEnabled(LogLevel::Warning)) {
        return;
    }
    CacheOrigin origin;
    origin.amx = amx;
    origin.generation = ScriptRegistry::Instance().GetGeneration(amx);
    origin.stack = debug_trace::CaptureAddresses(amx);
    origin.CaptureTrace();
    g_cache_origins.insert_or_assign(cache_id, std::move(origin));
    if (count < g_next_cache_warning) {
        return;
    }
    g_next_cache_warning = count * 2u;

    std::map<std::tuple<AMX*, std::uint64_t, std::vector<ucell>>, std::size_t> lines;
    const CacheOrigin* most = nullptr;
    std::size_t most_count = 0;
    std::size_t known = 0;
    for (const auto& [id, o] : g_cache_origins) {
        if (!caches.IsValid(id)) {
            continue;
        }
        ++known;
        const std::size_t n = ++lines[{o.amx, o.generation, o.stack}];
        if (n > most_count) {
            most_count = n;
            most = &o;
        }
    }
    most->LogWithOrigin(LogLevel::Warning,
                        std::to_string(count) +
                            " caches are saved at the same time and use memory until cache_delete; " +
                            (most->stack.empty() ? std::string("compile the script with -d3 to see the line that saves them")
                                                 : std::to_string(most_count) + " of the last " + std::to_string(known) +
                                                       " were created by the same script line"));
}

void ForgetSavedCaches() {
    g_cache_origins.clear();
    g_next_cache_warning = kManyCachesWarnAt;
}

void AsyncDispatchContext::ReportQueryError(
    unsigned int err_no,
    std::string_view err_msg,
    std::string_view sql) const {

    if (Logger::Instance().IsEnabled(LogLevel::Error)) {
        LogWithOrigin(LogLevel::Error,
                      "error #" + std::to_string(err_no) + " while executing query \"" +
                          std::string(sql) + "\": " + std::string(err_msg));
    }

    DispatchOnQueryError(
        amx,
        generation,
        err_no,
        err_msg,
        callback_name,
        sql,
        handle_id,
        parent_error_depth);
}

void AsyncDispatchContext::ExecuteCallback(
    std::shared_ptr<db::ResultSet> active_result,
    bool bind_active_cache,
    const cell* first_arg) const {

    if (!callback) {
        return;
    }

    if (bind_active_cache && active_result && ScriptRegistry::Instance().IsValid(amx, generation)) {
        db::CacheManager::Instance().SetTransientActive(std::move(active_result));
        callback->Execute(nullptr, first_arg);
        db::CacheManager::Instance().UnsetActive();
    } else {
        callback->Execute(nullptr, first_arg);
    }
}

cell RunSyncQuery(AMX* amx, db::Handle& handle, std::string query, bool use_cache, std::string_view native_name) {
    db::QueryOutcome outcome = handle.ExecuteSync(query, use_cache, &query);
    ReportSyncWarnings(amx, outcome, query);

    if (outcome.err_no != 0) {
        ReportSyncQueryError(amx, handle, outcome);
        if (!(outcome.partial_with_error && use_cache && outcome.result)) {
            if (use_cache) {
                db::CacheManager::Instance().UnsetActive();
            }
            LogDebugReturn(amx, native_name, 0);
            return 0;
        }
    }

    cell ret_val = 0;
    if (use_cache && outcome.result) {
        const std::uint32_t id = db::CacheManager::Instance().SavePersistentAndActivate(std::move(outcome.result));
        NoteSavedCache(amx, id);
        ret_val = static_cast<cell>(id);
    }

    LogDebugReturn(amx, native_name, ret_val);
    return ret_val;
}

bool SubmitAsyncQuery(
    const std::shared_ptr<db::Handle>& handle,
    AsyncDispatchContext ctx,
    std::string sql,
    bool parallel,
    bool bind_active_cache,
    bool need_result_without_callback,
    std::function<void(const AsyncDispatchContext&, const db::QueryOutcome&)> before_callback,
    std::function<void()> after_callback) {

    if (!handle) {
        return false;
    }

    const bool has_post_action = (ctx.callback != nullptr) || (before_callback != nullptr) || (after_callback != nullptr);
    const bool want_data = need_result_without_callback || (bind_active_cache && ctx.callback != nullptr);

    db::QueryTask task;
    task.sql = std::move(sql);
    task.want_data = want_data;
    task.on_complete = [ctx = std::move(ctx),
                        bind_active_cache,
                        has_post_action,
                        before_callback = std::move(before_callback),
                        after_callback = std::move(after_callback)](db::QueryOutcome&& outcome) mutable {
        const bool slow = Options::Instance().IsSlow(outcome.total_ns) &&
                          Logger::Instance().IsEnabled(LogLevel::Warning);
        if (outcome.err_no == 0 && !has_post_action && !slow && outcome.warning.empty()) {
            return;
        }

        Dispatcher::Instance().Post([ctx = std::move(ctx),
                                     bind_active_cache,
                                     slow,
                                     before_callback = std::move(before_callback),
                                     after_callback = std::move(after_callback),
                                     outcome = std::move(outcome)]() mutable {
            if (slow) {
                ctx.LogWithOrigin(LogLevel::Warning, FormatSlowQuery(outcome.total_ns, OutcomeSql(outcome, {}), false));
            }
            if (!outcome.warning.empty()) {
                ctx.LogWithOrigin(LogLevel::Warning, outcome.warning);
            }
            if (outcome.err_no != 0) {
                ctx.ReportQueryError(outcome.err_no, outcome.err_msg, outcome.sql);
            }

            if (outcome.ok || (outcome.partial_with_error && outcome.result)) {
                if (before_callback) {
                    before_callback(ctx, outcome);
                }
                if (!bind_active_cache || outcome.result) {
                    ctx.ExecuteCallback(std::move(outcome.result), bind_active_cache);
                }
                if (after_callback) {
                    after_callback();
                }
            }
        });
    };

    return parallel
               ? handle->QueuePQuery(std::move(task))
               : handle->QueueTQuery(std::move(task));
}

} // namespace mysqlplus::natives
