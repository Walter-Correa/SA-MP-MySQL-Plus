#include "natives/NativeTable.hpp"

#include "amx/AmxString.hpp"
#include "amx/Callback.hpp"
#include "amx/DebugTrace.hpp"
#include "core/Dispatcher.hpp"
#include "core/IniFile.hpp"
#include "core/Logger.hpp"
#include "core/Options.hpp"
#include "core/SqlFile.hpp"
#include "core/SqlFormatter.hpp"
#include "db/Handle.hpp"
#include "db/Result.hpp"
#include "natives/AsyncDispatch.hpp"
#include "natives/NativeGuard.hpp"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mysqlplus::natives {

namespace {

class AmxSqlArgSource final : public SqlArgSource {
public:
    AmxSqlArgSource(AMX* amx, const cell* params, std::size_t first_idx, std::size_t total_argc)
        : amx_(amx), params_(params), first_idx_(first_idx) {
        if (total_argc >= first_idx - 1) {
            count_ = static_cast<std::int32_t>(total_argc - (first_idx - 1));
        }
    }

    std::int32_t Count() const override { return count_; }

    bool GetInt(std::int32_t index, std::int32_t& out) const override {
        if (index < 0 || index >= count_) {
            return false;
        }
        cell* addr = nullptr;
        if (amx_GetAddr(amx_, params_[first_idx_ + static_cast<std::size_t>(index)], &addr) != AMX_ERR_NONE ||
            !addr) {
            return false;
        }
        out = static_cast<std::int32_t>(*addr);
        return true;
    }

    bool GetFloat(std::int32_t index, float& out) const override {
        if (index < 0 || index >= count_) {
            return false;
        }
        cell* addr = nullptr;
        if (amx_GetAddr(amx_, params_[first_idx_ + static_cast<std::size_t>(index)], &addr) != AMX_ERR_NONE ||
            !addr) {
            return false;
        }
        const cell raw = *addr;
        std::memcpy(&out, &raw, sizeof(float));
        return true;
    }

    bool GetString(std::int32_t index, std::string& out) const override {
        if (index < 0 || index >= count_) {
            return false;
        }
        return amx_str::Read(amx_, params_[first_idx_ + static_cast<std::size_t>(index)], out);
    }

private:
    AMX* amx_ = nullptr;
    const cell* params_ = nullptr;
    std::size_t first_idx_ = 0;
    std::int32_t count_ = 0;
};

cell DispatchAsyncQuery(AMX* amx, cell* params, bool parallel, std::string_view native_name) {
    auto handle = RequireHandle(amx, params[1], native_name);
    if (!handle) {
        return 0;
    }

    std::string query_str;
    std::string callback_str;
    std::string format_str;
    if (!amx_str::Read(amx, params[2], query_str) ||
        !amx_str::Read(amx, params[3], callback_str) ||
        !amx_str::Read(amx, params[4], format_str)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid string parameter");
        return 0;
    }

    AsyncDispatchContext ctx;
    if (!AsyncDispatchContext::Prepare(
            amx,
            native_name,
            handle->Id(),
            std::move(callback_str),
            format_str,
            params,
            5,
            ctx,
            /*allow_unregistered=*/true)) {
        return 0;
    }

    if (!SubmitAsyncQuery(
            handle,
            std::move(ctx),
            std::move(query_str),
            parallel,
            /*bind_active_cache=*/true)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "failed to queue query");
        return 0;
    }

    LogDebugReturn(amx, native_name, 1);
    return 1;
}

cell ConnectWithSpec(
    AMX* amx,
    std::string_view native_name,
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& opts) {
    if (Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().Log(LogLevel::Info, "Creating new connection handle...");
    }

    if (host.empty()) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "handle error: no hostname specified");
        return 0;
    }
    if (user.empty()) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "handle error: no username specified");
        return 0;
    }
    if (password.empty()) {
        Logger::Instance().LogNative(LogLevel::Warning, amx, native_name, "no password specified");
    }
    if (database.empty()) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "handle error: no database specified");
        return 0;
    }

    bool reused = false;
    const std::uint32_t handle_id = db::HandleManager::Instance().Connect(
        std::move(host),
        std::move(user),
        std::move(password),
        std::move(database),
        opts,
        reused);

    if (handle_id == 0) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name,
                                     "handle error: failed to create connection handle");
        return 0;
    }

    if (!reused && Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().Log(
            LogLevel::Info,
            "Connection handle with id '" + std::to_string(handle_id) + "' successfully created.");
    }

    LogDebugReturn(amx, native_name, static_cast<cell>(handle_id));
    return static_cast<cell>(handle_id);
}

} // namespace

cell AMX_NATIVE_CALL mysql_log(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_log", 1, [&]() -> cell {
        Logger::Instance().SetLogLevel(static_cast<std::uint32_t>(params[1]));
        return 1;
    });
}

cell AMX_NATIVE_CALL mysql_init_options(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_init_options", 0, [&]() -> cell {
        bool many = false;
        const std::uint32_t id = Options::Instance().Create(&many);
        if (many && Logger::Instance().IsEnabled(LogLevel::Warning)) {
            Logger::Instance().LogNative(
                LogLevel::Warning, amx, "mysql_init_options",
                "scripts have created " + std::to_string(Options::kManyInstancesWarnAt) +
                    " option sets, and each one stays in memory until the plugin unloads; "
                    "create the options once and reuse the id");
        }
        if (Logger::Instance().IsEnabled(LogLevel::Info)) {
            Logger::Instance().Log(
                LogLevel::Info,
                "Options instance with id '" + std::to_string(id) + "' successfully created.");
        }
        LogDebugReturn(amx, "mysql_init_options", static_cast<cell>(id));
        return static_cast<cell>(id);
    }, "");
}

cell AMX_NATIVE_CALL mysql_set_option(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_set_option", 2, [&]() -> cell {
        const std::uint32_t options_id = static_cast<std::uint32_t>(params[1]);
        if (!Options::Instance().IsValid(options_id)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_option",
                                         "invalid option id '" + std::to_string(params[1]) + "'");
            return 0;
        }

        const std::size_t argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
        if (argc < 3) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_option", "no value specified");
            return 0;
        }

        const OptionType option = static_cast<OptionType>(params[2]);
        std::string err;
        bool ok = false;

        if (Options::IsStringOption(option)) {
            std::string str_val;
            if (!amx_str::Read(amx, params[3], str_val)) {
                Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_option",
                                             "invalid string parameter");
                return 0;
            }
            ok = Options::Instance().SetString(options_id, option, str_val, err);
        } else if (Options::IsBoolOption(option) || Options::IsIntOption(option)) {
            cell* val_addr = nullptr;
            if (amx_GetAddr(amx, params[3], &val_addr) != AMX_ERR_NONE || !val_addr) {
                Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_option",
                                             "invalid value reference");
                return 0;
            }
            ok = Options::Instance().SetInt(options_id, option, static_cast<std::int32_t>(*val_addr), err);
        } else {
            err = "unknown option type '" + std::to_string(params[2]) + "'";
        }

        if (!ok) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_option", err);
            return 0;
        }

        LogDebugReturn(amx, "mysql_set_option", 1);
        return 1;
    }, "dd");
}

cell AMX_NATIVE_CALL mysql_global_options(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_global_options", 2, [&]() -> cell {
        const GlobalOption opt = static_cast<GlobalOption>(params[1]);
        if (!Options::Instance().SetGlobal(opt, params[2] != 0)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_global_options",
                                         "unknown option type '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "mysql_global_options", 1);
        return 1;
    }, "dd");
}

cell AMX_NATIVE_CALL mysql_connect(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_connect", 5, [&]() -> cell {
        const cell raw_opt_id = params[5];
        ConnectionOptions opts;
        if (raw_opt_id < 0 ||
            !Options::Instance().GetCopy(static_cast<std::uint32_t>(raw_opt_id), opts)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_connect",
                                         "invalid option id '" + std::to_string(raw_opt_id) + "'");
            return 0;
        }

        std::string host;
        std::string user;
        std::string password;
        std::string database;
        if (!amx_str::Read(amx, params[1], host) ||
            !amx_str::Read(amx, params[2], user) ||
            !amx_str::Read(amx, params[3], password) ||
            !amx_str::Read(amx, params[4], database)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_connect",
                                         "invalid string parameter");
            return 0;
        }

        return ConnectWithSpec(
            amx,
            "mysql_connect",
            std::move(host),
            std::move(user),
            std::move(password),
            std::move(database),
            opts);
    }, "ss*sd");
}

cell AMX_NATIVE_CALL mysql_connect_file(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_connect_file", 1, [&]() -> cell {
        std::string file_name;
        if (!amx_str::Read(amx, params[1], file_name)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_connect_file",
                                         "invalid string parameter");
            return 0;
        }

        if (file_name.find_first_of("/\\") != std::string::npos) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_connect_file",
                "file \"" + file_name + "\" not in SA-MP root folder");
            return 0;
        }

        const IniParseResult parsed = ParseIniFile(file_name);
        if (!parsed.ok) {
            std::string msg = parsed.error;
            if (parsed.error_line > 0) {
                msg += " (line " + std::to_string(parsed.error_line) + ")";
            }
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_connect_file", "handle error: " + msg);
            return 0;
        }

        IniConnectionSpec spec;
        std::string err;
        std::vector<std::string> warnings;
        const bool applied = ApplyIniEntries(parsed, spec, err, &warnings);
        for (const auto& w : warnings) {
            Logger::Instance().LogNative(LogLevel::Warning, amx, "mysql_connect_file", w);
        }
        if (!applied) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_connect_file", "handle error: " + err);
            return 0;
        }

        return ConnectWithSpec(
            amx,
            "mysql_connect_file",
            std::move(spec.hostname),
            std::move(spec.username),
            std::move(spec.password),
            std::move(spec.database),
            spec.options);
    }, "s");
}

cell AMX_NATIVE_CALL mysql_close(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_close", 1, [&]() -> cell {
        const cell raw_id = params[1];
        if (raw_id <= 0 || !db::HandleManager::Instance().Close(static_cast<std::uint32_t>(raw_id))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_close",
                                         "invalid connection handle '" + std::to_string(raw_id) + "'");
            return 0;
        }
        LogDebugReturn(amx, "mysql_close", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_unprocessed_queries(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "mysql_unprocessed_queries", 1, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_unprocessed_queries");
        if (!handle) {
            return -1;
        }
        const cell count = static_cast<cell>(handle->UnprocessedQueries());
        LogDebugReturn(amx, "mysql_unprocessed_queries", count);
        return count;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_pquery(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_pquery", 4, [&]() -> cell {
        return DispatchAsyncQuery(amx, params, true, "mysql_pquery");
    }, "dsss");
}

cell AMX_NATIVE_CALL mysql_tquery(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_tquery", 4, [&]() -> cell {
        return DispatchAsyncQuery(amx, params, false, "mysql_tquery");
    }, "dsss");
}

cell AMX_NATIVE_CALL mysql_query(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_query", 3, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_query");
        if (!handle) {
            return 0;
        }

        std::string query_str;
        if (!amx_str::Read(amx, params[2], query_str)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_query", "invalid string parameter");
            return 0;
        }

        const bool use_cache = (params[3] != 0);
        db::QueryOutcome outcome = handle->ExecuteSync(query_str, use_cache, &query_str);

        if (outcome.err_no != 0) {
            if (Logger::Instance().IsEnabled(LogLevel::Error)) {
                const std::string trace = debug_trace::CaptureAndResolve(amx);
                Logger::Instance().Log(LogLevel::Error, FormatQueryErrorLog(outcome), trace);
            }
            if (!(outcome.partial_with_error && use_cache && outcome.result)) {
                if (use_cache) {
                    db::CacheManager::Instance().UnsetActive();
                }
                LogDebugReturn(amx, "mysql_query", 0);
                return 0;
            }
        }

        cell ret_val = 0;
        if (use_cache && outcome.result) {
            ret_val = static_cast<cell>(
                db::CacheManager::Instance().SavePersistentAndActivate(std::move(outcome.result)));
        }

        LogDebugReturn(amx, "mysql_query", ret_val);
        return ret_val;
    }, "dsd");
}

cell AMX_NATIVE_CALL mysql_tquery_file(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_tquery_file", 4, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_tquery_file");
        if (!handle) {
            return 0;
        }

        std::string file_path;
        std::string callback_str;
        std::string format_str;
        if (!amx_str::Read(amx, params[2], file_path) ||
            !amx_str::Read(amx, params[3], callback_str) ||
            !amx_str::Read(amx, params[4], format_str)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_tquery_file", "invalid string parameter");
            return 0;
        }

        if (file_path.find("..") != std::string::npos) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_tquery_file",
                "invalid file path '" + file_path + "'");
            return 0;
        }

        const std::string full_path = "scriptfiles/" + file_path;
        auto raw_stmts = std::make_shared<std::vector<std::string>>();
        if (!SplitSqlFile(full_path, *raw_stmts)) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_tquery_file",
                "can't open file '" + full_path + "'");
            return 0;
        }
        std::shared_ptr<const std::vector<std::string>> stmts = std::move(raw_stmts);

        if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
            Logger::Instance().LogNative(
                LogLevel::Debug,
                amx,
                "mysql_tquery_file",
                "parsed " + std::to_string(stmts->size()) + " queries for file '" + full_path + "'");
        }

        AsyncDispatchContext ctx;
        if (!AsyncDispatchContext::Prepare(
                amx,
                "mysql_tquery_file",
                handle->Id(),
                std::move(callback_str),
                format_str,
                params,
                5,
                ctx,
                /*allow_unregistered=*/true)) {
            return 0;
        }

        db::QueryTask task;
        task.sql = full_path;
        task.want_data = (ctx.callback != nullptr);
        task.batch_statements = stmts;
        task.batch_runner = [stmts, ctx = std::move(ctx)](
                                db::Connection& conn,
                                db::WorkerProgress& progress) mutable {
            const bool has_callback = (ctx.callback != nullptr);
            std::vector<std::shared_ptr<db::ResultSet>> results;
            if (has_callback && !stmts->empty()) {
                results.reserve(stmts->size());
            }

            bool first = true;
            for (const std::string& stmt : *stmts) {
                if (conn.IsCancelRequested()) {
                    return;
                }
                // The statements of one file follow each other on this connection with no idle time;
                // from the second one on, the idle-socket check is skipped when the previous statement
                // succeeded less than 10 ms ago (Connection::EnsureReadyForQuery).
                db::QueryOutcome outcome =
                    conn.ExecuteQuery(stmt, has_callback, nullptr, false, nullptr, /*back_to_back=*/!first);
                first = false;
                if (conn.IsCancelRequested()) {
                    return;
                }
                if (outcome.err_no != 0) {
                    Dispatcher::Instance().Post([ctx,
                                                 err_no = outcome.err_no,
                                                 err_msg = std::move(outcome.err_msg),
                                                 sql = std::move(outcome.sql)]() {
                        ctx.ReportQueryError(err_no, err_msg, sql);
                    });
                } else if (has_callback && outcome.result) {
                    results.push_back(std::move(outcome.result));
                }
                progress.AdvanceStatement();
            }

            if (has_callback && !conn.IsCancelRequested()) {
                auto merged = db::ResultSet::Merge(std::move(results));
                Dispatcher::Instance().Post([ctx = std::move(ctx), merged = std::move(merged)]() mutable {
                    ctx.ExecuteCallback(std::move(merged), true);
                });
            }
        };

        if (!handle->QueueTQuery(std::move(task))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_tquery_file", "failed to queue query");
            return 0;
        }

        LogDebugReturn(amx, "mysql_tquery_file", 1);
        return 1;
    }, "dsss");
}

cell AMX_NATIVE_CALL mysql_query_file(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_query_file", 3, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_query_file");
        if (!handle) {
            return 0;
        }

        std::string file_path;
        if (!amx_str::Read(amx, params[2], file_path)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_query_file", "invalid string parameter");
            return 0;
        }
        if (file_path.find("..") != std::string::npos) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_query_file",
                "invalid file path '" + file_path + "'");
            return 0;
        }

        const std::string full_path = "scriptfiles/" + file_path;
        std::vector<std::string> statements;
        if (!SplitSqlFile(full_path, statements)) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_query_file",
                "can't open file '" + full_path + "'");
            return 0;
        }

        if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
            Logger::Instance().LogNative(
                LogLevel::Debug,
                amx,
                "mysql_query_file",
                "parsed " + std::to_string(statements.size()) + " queries for file '" + full_path + "'");
        }

        const bool use_cache = (params[3] != 0);
        std::vector<std::shared_ptr<db::ResultSet>> results;
        if (use_cache) {
            results.reserve(statements.size());
        }

        bool first = true;
        for (auto& stmt : statements) {
            if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
                Logger::Instance().LogNative(LogLevel::Debug, amx, "mysql_query_file",
                                             "executing query '" + stmt + "'");
            }
            // Same rule as mysql_tquery_file: from the second statement on, no idle-socket check when the
            // previous statement succeeded less than 10 ms ago.
            db::QueryOutcome outcome = handle->ExecuteSync(stmt, use_cache, nullptr, /*back_to_back=*/!first);
            first = false;
            if (outcome.err_no != 0) {
                if (Logger::Instance().IsEnabled(LogLevel::Error)) {
                    const std::string trace = debug_trace::CaptureAndResolve(amx);
                    Logger::Instance().Log(LogLevel::Error, FormatQueryErrorLog(outcome), trace);
                }
                Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_query_file",
                                             "failed to execute query '" + stmt + "'");
                if (use_cache) {
                    db::CacheManager::Instance().UnsetActive();
                }
                return 0;
            }
            if (use_cache && outcome.result) {
                results.push_back(std::move(outcome.result));
            }
        }

        cell ret_val = 0;
        if (use_cache) {
            auto merged = db::ResultSet::Merge(std::move(results));
            ret_val = static_cast<cell>(
                db::CacheManager::Instance().SavePersistentAndActivate(std::move(merged)));
        }
        LogDebugReturn(amx, "mysql_query_file", ret_val);
        return ret_val;
    }, "dsd");
}

cell AMX_NATIVE_CALL mysql_errno(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "mysql_errno", 1, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_errno");
        if (!handle) {
            return -1;
        }
        unsigned int err_no = 0;
        std::string err_msg;
        handle->GetLastError(err_no, err_msg);
        const cell ret_val = static_cast<cell>(err_no);
        LogDebugReturn(amx, "mysql_errno", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_error(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_error", 3, [&]() -> cell {
        auto handle = RequireHandle(amx, params[3], "mysql_error");
        if (!handle) {
            return 0;
        }
        unsigned int err_no = 0;
        std::string err_msg;
        handle->GetLastError(err_no, err_msg);
        if (!amx_str::Write(amx, params[1], err_msg, params[2])) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_error",
                "invalid destination array or size (" + std::to_string(params[2]) + ")");
            return 0;
        }
        LogDebugReturn(amx, "mysql_error", 1);
        return 1;
    }, "rdd");
}

cell AMX_NATIVE_CALL mysql_escape_string(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "mysql_escape_string", 4, [&]() -> cell {
        auto handle = RequireHandle(amx, params[4], "mysql_escape_string");
        if (!handle) {
            return -1;
        }

        std::string source;
        if (!amx_str::Read(amx, params[1], source)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_escape_string",
                                         "invalid string parameter");
            return -1;
        }

        const cell max_len = params[3];
        if (max_len <= 0) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_escape_string",
                "invalid destination size (" + std::to_string(max_len) + ")");
            return -1;
        }

        std::string escaped;
        if (!handle->EscapeString(source, escaped)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_escape_string",
                                         "can't escape string");
            return -1;
        }

        const std::size_t max_chars = static_cast<std::size_t>(max_len) - 1;
        if (escaped.size() > max_chars) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_escape_string",
                "destination array too small (needs at least '" +
                    std::to_string(escaped.size() + 1) + "' cells; has only '" +
                    std::to_string(max_len) + "')");
            return -1;
        }

        if (!amx_str::Write(amx, params[2], escaped, max_len)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_escape_string",
                                         "invalid destination array");
            return -1;
        }

        const cell ret_val = static_cast<cell>(escaped.size());
        LogDebugReturn(amx, "mysql_escape_string", ret_val);
        return ret_val;
    }, "srdd");
}

cell AMX_NATIVE_CALL mysql_format(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_format", 4, [&]() -> cell {
        const cell max_len = params[3];
        auto clear_dest = [&]() {
            if (max_len >= 1) {
                amx_str::Write(amx, params[2], "", max_len);
            }
        };

        auto handle = RequireHandle(amx, params[1], "mysql_format");
        if (!handle) {
            clear_dest();
            return 0;
        }

        std::string format_str;
        if (!amx_str::Read(amx, params[4], format_str) || max_len <= 0) {
            clear_dest();
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_format",
                "invalid format string or destination size (" + std::to_string(max_len) + ")");
            return 0;
        }

        const std::size_t total_argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
        AmxSqlArgSource args(amx, params, 5, total_argc);
        const SqlFormatResult res = FormatSql(
            format_str,
            static_cast<std::int32_t>(max_len),
            args,
            [&handle](std::string_view src, std::string& dest) {
                return handle->EscapeString(src, dest);
            });

        if (!res.ok) {
            clear_dest();
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_format", res.error);
            return 0;
        }

        if (!amx_str::WriteCString(amx, params[2], res.output.c_str(), max_len)) {
            clear_dest();
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_format",
                                         "invalid destination array");
            return 0;
        }

        const cell ret_val = static_cast<cell>(res.output.size());
        LogDebugReturn(amx, "mysql_format", ret_val);
        return ret_val;
    }, "drds");
}

cell AMX_NATIVE_CALL mysql_get_charset(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_get_charset", 3, [&]() -> cell {
        auto handle = RequireHandle(amx, params[3], "mysql_get_charset");
        if (!handle) {
            return 0;
        }

        const cell max_len = params[2];
        if (max_len <= 0) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_get_charset",
                "invalid destination size (" + std::to_string(max_len) + ")");
            return 0;
        }

        std::string charset;
        if (!handle->GetCharset(charset)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_get_charset",
                                         "can't retrieve character set");
            return 0;
        }

        const std::size_t max_chars = static_cast<std::size_t>(max_len) - 1;
        if (charset.size() > max_chars) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_get_charset",
                "destination array too small (needs at least '" +
                    std::to_string(charset.size() + 1) + "' cells; has only '" +
                    std::to_string(max_len) + "')");
            return 0;
        }

        if (!amx_str::Write(amx, params[1], charset, max_len)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_get_charset",
                                         "invalid destination array");
            return 0;
        }

        LogDebugReturn(amx, "mysql_get_charset", 1);
        return 1;
    }, "rdd");
}

cell AMX_NATIVE_CALL mysql_set_charset(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_set_charset", 2, [&]() -> cell {
        auto handle = RequireHandle(amx, params[2], "mysql_set_charset");
        if (!handle) {
            return 0;
        }

        std::string charset;
        if (!amx_str::Read(amx, params[1], charset)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_set_charset",
                                         "invalid string parameter");
            return 0;
        }

        const bool ok = handle->SetCharset(charset);
        const cell ret_val = ok ? 1 : 0;
        LogDebugReturn(amx, "mysql_set_charset", ret_val);
        return ret_val;
    }, "sd");
}

cell AMX_NATIVE_CALL mysql_stat(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stat", 3, [&]() -> cell {
        auto handle = RequireHandle(amx, params[3], "mysql_stat");
        if (!handle) {
            return 0;
        }

        const cell max_len = params[2];
        if (max_len <= 0) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_stat",
                "invalid destination size (" + std::to_string(max_len) + ")");
            return 0;
        }

        std::string status;
        if (!handle->GetStatus(status)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_stat",
                                         "can't retrieve status");
            return 0;
        }

        const std::size_t max_chars = static_cast<std::size_t>(max_len) - 1;
        if (status.size() > max_chars) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "mysql_stat",
                "destination array too small (needs at least '" +
                    std::to_string(status.size() + 1) + "' cells; has only '" +
                    std::to_string(max_len) + "')");
            return 0;
        }

        if (!amx_str::Write(amx, params[1], status, max_len)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "mysql_stat",
                                         "invalid destination array");
            return 0;
        }

        LogDebugReturn(amx, "mysql_stat", 1);
        return 1;
    }, "rdd");
}

} // namespace mysqlplus::natives
