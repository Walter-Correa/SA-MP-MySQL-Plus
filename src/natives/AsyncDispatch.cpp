#include "natives/AsyncDispatch.hpp"

#include "amx/DebugTrace.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Dispatcher.hpp"
#include "core/Logger.hpp"
#include "core/Options.hpp"

#include <utility>

namespace mysqlplus::natives {

void LogDebugReturn(AMX* amx, std::string_view native_name, cell value) {
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     "return value: '" + std::to_string(value) + "'");
    }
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
        if (Logger::Instance().IsLogCoreTraceActive()) {
            out.deferred_logcore_trace = Logger::Instance().CaptureLogCoreTrace(amx);
        } else {
            out.deferred_trace = debug_trace::CaptureAddresses(amx);
        }
    }
    return true;
}

void AsyncDispatchContext::LogWithOrigin(LogLevel level, const std::string& msg) const {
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

void ReportSlowSyncQuery(AMX* amx, const db::QueryOutcome& outcome, std::string_view sql) {
    if (!Options::Instance().IsSlow(outcome.total_ns) || !Logger::Instance().IsEnabled(LogLevel::Warning)) {
        return;
    }
    Logger::Instance().Log(LogLevel::Warning,
                           FormatSlowQuery(outcome.total_ns, OutcomeSql(outcome, sql), true),
                           debug_trace::CaptureAndResolve(amx));
}

void PostSlowQuery(const AsyncDispatchContext& ctx, const db::QueryOutcome& outcome, const std::string& sql) {
    if (!Options::Instance().IsSlow(outcome.total_ns) || !Logger::Instance().IsEnabled(LogLevel::Warning)) {
        return;
    }
    Dispatcher::Instance().Post([ctx, msg = FormatSlowQuery(outcome.total_ns, OutcomeSql(outcome, sql), false)]() {
        ctx.LogWithOrigin(LogLevel::Warning, msg);
    });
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
    ReportSlowSyncQuery(amx, outcome, query);

    if (outcome.err_no != 0) {
        if (Logger::Instance().IsEnabled(LogLevel::Error)) {
            const std::string trace = debug_trace::CaptureAndResolve(amx);
            Logger::Instance().Log(LogLevel::Error, FormatQueryErrorLog(outcome), trace);
        }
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
        ret_val = static_cast<cell>(
            db::CacheManager::Instance().SavePersistentAndActivate(std::move(outcome.result)));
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
        if (outcome.err_no == 0 && !has_post_action && !slow) {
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
