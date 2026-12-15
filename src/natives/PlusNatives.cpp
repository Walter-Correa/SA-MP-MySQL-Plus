// Natives that R41-4 does not have: bound parameters, transactions, connection state and statistics.
#include "natives/PlusNatives.hpp"

#include "amx/AmxString.hpp"
#include "amx/Callback.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Dispatcher.hpp"
#include "core/IdPool.hpp"
#include "core/Logger.hpp"
#include "core/Numeric.hpp"
#include "core/Options.hpp"
#include "core/SqlFile.hpp"
#include "core/SqlTemplate.hpp"
#include "db/Handle.hpp"
#include "db/Result.hpp"
#include "db/Transaction.hpp"
#include "natives/AsyncDispatch.hpp"
#include "natives/NativeGuard.hpp"
#include "natives/NativeTable.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mysqlplus::natives {

namespace {

struct ScriptObject {
    AMX* owner = nullptr; // nullptr: created by an AMX that is not a loaded script, lives until destroyed
    std::uint32_t handle_id = 0;
    std::weak_ptr<db::Handle> handle;

    void Init(AMX* amx, const std::shared_ptr<db::Handle>& h) {
        owner = ScriptRegistry::Instance().GetGeneration(amx) != 0 ? amx : nullptr;
        handle_id = h->Id();
        handle = h;
    }
};

struct Statement : ScriptObject {
    SqlTemplate sql;
    std::vector<std::string> values;
    bool bound = false;
};

struct Transaction : ScriptObject {
    std::vector<std::string> statements;
    bool repeatable = true;
};

template <typename T>
class ObjectStore {
public:
    std::uint32_t Add(T obj) {
        const std::uint32_t id = pool_.Acquire();
        items_.emplace(id, std::move(obj));
        return id;
    }
    T* Get(cell raw_id) {
        auto it = raw_id > 0 ? items_.find(static_cast<std::uint32_t>(raw_id)) : items_.end();
        return it != items_.end() ? &it->second : nullptr;
    }
    bool Remove(cell raw_id) {
        if (raw_id <= 0 || items_.erase(static_cast<std::uint32_t>(raw_id)) == 0) {
            return false;
        }
        pool_.Release(static_cast<std::uint32_t>(raw_id));
        return true;
    }
    void RemoveOwnedBy(AMX* amx) {
        for (auto it = items_.begin(); it != items_.end();) {
            if (it->second.owner == amx) {
                pool_.Release(it->first);
                it = items_.erase(it);
            } else {
                ++it;
            }
        }
    }
    void Clear() {
        items_.clear();
        pool_.Reset();
    }

private:
    IdPool pool_;
    std::unordered_map<std::uint32_t, T> items_;
};

// Server thread only.
ObjectStore<Statement> g_statements;
ObjectStore<Transaction> g_transactions;

void LogError(AMX* amx, std::string_view native_name, std::string_view msg) {
    Logger::Instance().LogNative(LogLevel::Error, amx, native_name, msg);
}

template <typename T>
T* RequireObject(AMX* amx, ObjectStore<T>& store, cell raw_id, std::string_view kind, std::string_view native_name) {
    T* obj = store.Get(raw_id);
    if (!obj) {
        LogError(amx, native_name, "invalid " + std::string(kind) + " id '" + std::to_string(raw_id) + "'");
    }
    return obj;
}

std::shared_ptr<db::Handle> RequireOpenHandle(AMX* amx, const ScriptObject& obj, std::string_view native_name) {
    auto handle = obj.handle.lock();
    if (!handle || db::HandleManager::Instance().Get(obj.handle_id) != handle) {
        LogError(amx, native_name, "the connection handle '" + std::to_string(obj.handle_id) + "' was closed");
        return nullptr;
    }
    return handle;
}

bool BuildStatement(AMX* amx, const Statement& stmt, std::string_view native_name, std::string& out) {
    if (stmt.sql.ParameterCount() != 0 && !stmt.bound) {
        LogError(amx, native_name,
                 "the statement has " + std::to_string(stmt.sql.ParameterCount()) +
                     " parameters without a value; call mysql_stmt_bind first");
        return false;
    }
    out = stmt.sql.Build(stmt.values);
    return true;
}

// A query that ends the transaction is refused: the database would save it and the ones before it, whatever happens
// to the rest, and a repeated transaction would save them twice.
bool AddToTransaction(AMX* amx, Transaction& tr, std::string query, std::string_view native_name) {
    const auto handle = tr.handle.lock();
    std::string keyword;
    const TransactionEffect effect =
        ClassifyForTransaction(query, !handle || handle->BackslashEscapes(), keyword);
    if (effect == TransactionEffect::Ends) {
        LogError(amx, native_name,
                 "'" + keyword + "' ends a transaction, so it can't be part of one; send it with mysql_tquery");
        return false;
    }
    if (effect == TransactionEffect::Unknown) {
        tr.repeatable = false;
    }
    tr.statements.push_back(std::move(query));
    return true;
}

bool BindValue(AMX* amx, db::Handle& handle, char spec, cell param, std::string& out, std::string& err) {
    if (spec == 's') {
        std::string text;
        std::string escaped;
        if (!amx_str::Read(amx, param, text)) {
            err = "invalid string reference passed";
            return false;
        }
        if (!handle.EscapeString(text, escaped)) {
            err = "can't escape string";
            return false;
        }
        out.reserve(escaped.size() + 2u);
        out.push_back('\'');
        out += escaped;
        out.push_back('\'');
        return true;
    }

    cell* addr = nullptr;
    if (amx_GetAddr(amx, param, &addr) != AMX_ERR_NONE || !addr) {
        err = "invalid reference passed";
        return false;
    }
    switch (spec) {
        case 'd':
        case 'i':
            out = std::to_string(static_cast<std::int32_t>(*addr));
            return true;
        case 'u':
            out = std::to_string(static_cast<std::uint32_t>(*addr));
            return true;
        case 'b':
            out = (*addr != 0) ? "1" : "0";
            return true;
        case 'f': {
            float value = 0.0f;
            std::memcpy(&value, addr, sizeof(value));
            if (!std::isfinite(value)) {
                err = "the float value is not a finite number";
                return false;
            }
            out = numeric::FormatOrmFloat(value);
            return true;
        }
        default:
            err = std::string("invalid type '") + spec + "'";
            return false;
    }
}

cell SubmitStatement(AMX* amx, cell* params, bool parallel, std::string_view native_name) {
    Statement* stmt = RequireObject(amx, g_statements, params[1], "statement", native_name);
    if (!stmt) {
        return 0;
    }
    auto handle = RequireOpenHandle(amx, *stmt, native_name);
    if (!handle) {
        return 0;
    }
    std::string callback_str;
    std::string format_str;
    if (!amx_str::Read(amx, params[2], callback_str) || !amx_str::Read(amx, params[3], format_str)) {
        LogError(amx, native_name, "invalid string parameter");
        return 0;
    }
    std::string sql;
    if (!BuildStatement(amx, *stmt, native_name, sql)) {
        return 0;
    }
    AsyncDispatchContext ctx;
    if (!AsyncDispatchContext::Prepare(amx, native_name, handle->Id(), std::move(callback_str), format_str, params, 4,
                                       ctx, /*allow_unregistered=*/true)) {
        return 0;
    }
    if (!SubmitAsyncQuery(handle, std::move(ctx), std::move(sql), parallel, /*bind_active_cache=*/true)) {
        LogError(amx, native_name, "failed to queue query");
        return 0;
    }
    LogDebugReturn(amx, native_name, 1);
    return 1;
}

// Runs on the server thread after the worker finished the transaction.
void FinishTransaction(const AsyncDispatchContext& ctx, db::TransactionOutcome& outcome) {
    if (outcome.ok && outcome.attempts > 1 && Logger::Instance().IsEnabled(LogLevel::Info)) {
        ctx.LogWithOrigin(
            LogLevel::Info,
            "transaction saved on attempt " + std::to_string(outcome.attempts) +
                " (a deadlock or a lost connection undid the earlier ones, and the plugin sent it again; "
                "nothing was lost)");
    }
    if (!outcome.ok) {
        if (outcome.commit_unknown && Logger::Instance().IsEnabled(LogLevel::Error)) {
            ctx.LogWithOrigin(
                LogLevel::Error,
                "the connection was lost during COMMIT: the database may or may not have saved the transaction");
        }
        ctx.ReportQueryError(outcome.err_no, outcome.err_msg, outcome.err_sql);
    }
    const cell success = outcome.ok ? 1 : 0;
    if (outcome.ok && ctx.callback) {
        ctx.ExecuteCallback(db::ResultSet::Merge(std::move(outcome.results)), true, &success);
    } else {
        if (ctx.callback) {
            // A cache that a script left active must not look like the result of this transaction.
            db::CacheManager::Instance().UnsetActive();
        }
        ctx.ExecuteCallback(nullptr, false, &success);
    }
}

} // namespace

cell AMX_NATIVE_CALL mysql_stmt_create(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_create", 2, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_stmt_create");
        if (!handle) {
            return 0;
        }
        std::string query;
        if (!amx_str::Read(amx, params[2], query)) {
            LogError(amx, "mysql_stmt_create", "invalid string parameter");
            return 0;
        }
        if (query.empty()) {
            LogError(amx, "mysql_stmt_create", "empty query");
            return 0;
        }
        Statement stmt;
        stmt.Init(amx, handle);
        stmt.sql = ParseSqlTemplate(query, handle->BackslashEscapes());
        const cell id = static_cast<cell>(g_statements.Add(std::move(stmt)));
        LogDebugReturn(amx, "mysql_stmt_create", id);
        return id;
    }, "ds");
}

cell AMX_NATIVE_CALL mysql_stmt_create_file(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_create_file", 2, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_stmt_create_file");
        if (!handle) {
            return 0;
        }
        std::string file_path;
        if (!amx_str::Read(amx, params[2], file_path)) {
            LogError(amx, "mysql_stmt_create_file", "invalid string parameter");
            return 0;
        }
        if (file_path.find("..") != std::string::npos) {
            LogError(amx, "mysql_stmt_create_file", "invalid file path '" + file_path + "'");
            return 0;
        }
        const std::string full_path = "scriptfiles/" + file_path;
        std::vector<std::string> queries;
        if (!SplitSqlFile(full_path, queries, handle->BackslashEscapes())) {
            LogError(amx, "mysql_stmt_create_file", "can't open file '" + full_path + "'");
            return 0;
        }
        if (queries.size() != 1) {
            LogError(amx, "mysql_stmt_create_file",
                     "the file '" + full_path + "' has " + std::to_string(queries.size()) +
                         " queries, but a statement is one query");
            return 0;
        }
        std::string& query = queries.front();
        if (query.back() == ';') {
            query.pop_back();
        }
        Statement stmt;
        stmt.Init(amx, handle);
        stmt.sql = ParseSqlTemplate(query, handle->BackslashEscapes());
        const cell id = static_cast<cell>(g_statements.Add(std::move(stmt)));
        LogDebugReturn(amx, "mysql_stmt_create_file", id);
        return id;
    }, "ds");
}

cell AMX_NATIVE_CALL mysql_stmt_destroy(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_destroy", 1, [&]() -> cell {
        if (!g_statements.Remove(params[1])) {
            LogError(amx, "mysql_stmt_destroy", "invalid statement id '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "mysql_stmt_destroy", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_stmt_bind(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_bind", 2, [&]() -> cell {
        Statement* stmt = RequireObject(amx, g_statements, params[1], "statement", "mysql_stmt_bind");
        if (!stmt) {
            return 0;
        }
        // A failed bind must not leave the values of the previous one behind.
        stmt->bound = false;
        stmt->values.clear();
        auto handle = RequireOpenHandle(amx, *stmt, "mysql_stmt_bind");
        if (!handle) {
            return 0;
        }
        std::string types;
        if (!amx_str::Read(amx, params[2], types)) {
            LogError(amx, "mysql_stmt_bind", "invalid string parameter");
            return 0;
        }
        if (types.size() != stmt->sql.ParameterCount()) {
            LogError(amx, "mysql_stmt_bind",
                     "the statement has " + std::to_string(stmt->sql.ParameterCount()) + " parameters, but " +
                         std::to_string(types.size()) + " types were given");
            return 0;
        }
        const std::size_t argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
        std::size_t next_arg = 3;
        std::vector<std::string> values(types.size());
        for (std::size_t i = 0; i < types.size(); ++i) {
            if (types[i] == 'n') {
                values[i] = "NULL";
                continue;
            }
            std::string err = "no value given";
            if (next_arg > argc || !BindValue(amx, *handle, types[i], params[next_arg], values[i], err)) {
                LogError(amx, "mysql_stmt_bind", "parameter " + std::to_string(i + 1) + ": " + err);
                return 0;
            }
            ++next_arg;
        }
        if (next_arg <= argc) {
            LogError(amx, "mysql_stmt_bind",
                     std::to_string(argc - 2u) + " values were given, but the types use " +
                         std::to_string(next_arg - 3u));
            return 0;
        }
        stmt->values = std::move(values);
        stmt->bound = true;
        LogDebugReturn(amx, "mysql_stmt_bind", 1);
        return 1;
    }, "ds");
}

cell AMX_NATIVE_CALL mysql_stmt_tquery(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_tquery", 3, [&]() -> cell {
        return SubmitStatement(amx, params, false, "mysql_stmt_tquery");
    }, "dss");
}

cell AMX_NATIVE_CALL mysql_stmt_pquery(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_pquery", 3, [&]() -> cell {
        return SubmitStatement(amx, params, true, "mysql_stmt_pquery");
    }, "dss");
}

cell AMX_NATIVE_CALL mysql_stmt_query(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_stmt_query", 2, [&]() -> cell {
        Statement* stmt = RequireObject(amx, g_statements, params[1], "statement", "mysql_stmt_query");
        if (!stmt) {
            return 0;
        }
        auto handle = RequireOpenHandle(amx, *stmt, "mysql_stmt_query");
        std::string sql;
        if (!handle || !BuildStatement(amx, *stmt, "mysql_stmt_query", sql)) {
            return 0;
        }
        return RunSyncQuery(amx, *handle, std::move(sql), params[2] != 0, "mysql_stmt_query");
    }, "dd");
}

cell AMX_NATIVE_CALL mysql_transaction_create(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_transaction_create", 1, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_transaction_create");
        if (!handle) {
            return 0;
        }
        Transaction tr;
        tr.Init(amx, handle);
        const cell id = static_cast<cell>(g_transactions.Add(std::move(tr)));
        LogDebugReturn(amx, "mysql_transaction_create", id);
        return id;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_transaction_add(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_transaction_add", 2, [&]() -> cell {
        Transaction* tr = RequireObject(amx, g_transactions, params[1], "transaction", "mysql_transaction_add");
        if (!tr) {
            return 0;
        }
        std::string query;
        if (!amx_str::Read(amx, params[2], query)) {
            LogError(amx, "mysql_transaction_add", "invalid string parameter");
            return 0;
        }
        if (query.empty()) {
            LogError(amx, "mysql_transaction_add", "empty query");
            return 0;
        }
        if (!AddToTransaction(amx, *tr, std::move(query), "mysql_transaction_add")) {
            return 0;
        }
        LogDebugReturn(amx, "mysql_transaction_add", 1);
        return 1;
    }, "ds");
}

cell AMX_NATIVE_CALL mysql_transaction_add_stmt(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_transaction_add_stmt", 2, [&]() -> cell {
        Transaction* tr = RequireObject(amx, g_transactions, params[1], "transaction", "mysql_transaction_add_stmt");
        Statement* stmt =
            tr ? RequireObject(amx, g_statements, params[2], "statement", "mysql_transaction_add_stmt") : nullptr;
        if (!stmt) {
            return 0;
        }
        // Strings were escaped with the charset of the handle of the statement.
        if (stmt->handle_id != tr->handle_id || stmt->handle.lock() != tr->handle.lock()) {
            LogError(amx, "mysql_transaction_add_stmt",
                     "the statement and the transaction belong to different connection handles");
            return 0;
        }
        std::string query;
        if (!BuildStatement(amx, *stmt, "mysql_transaction_add_stmt", query)) {
            return 0;
        }
        if (!AddToTransaction(amx, *tr, std::move(query), "mysql_transaction_add_stmt")) {
            return 0;
        }
        LogDebugReturn(amx, "mysql_transaction_add_stmt", 1);
        return 1;
    }, "dd");
}

cell AMX_NATIVE_CALL mysql_transaction_destroy(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_transaction_destroy", 1, [&]() -> cell {
        if (!g_transactions.Remove(params[1])) {
            LogError(amx, "mysql_transaction_destroy",
                     "invalid transaction id '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "mysql_transaction_destroy", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_transaction_commit(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_transaction_commit", 3, [&]() -> cell {
        Transaction* tr = RequireObject(amx, g_transactions, params[1], "transaction", "mysql_transaction_commit");
        if (!tr) {
            return 0;
        }
        auto handle = RequireOpenHandle(amx, *tr, "mysql_transaction_commit");
        if (!handle) {
            return 0;
        }
        if (tr->statements.empty()) {
            LogError(amx, "mysql_transaction_commit", "the transaction has no queries");
            return 0;
        }
        std::string callback_str;
        std::string format_str;
        if (!amx_str::Read(amx, params[2], callback_str) || !amx_str::Read(amx, params[3], format_str)) {
            LogError(amx, "mysql_transaction_commit", "invalid string parameter");
            return 0;
        }
        AsyncDispatchContext ctx;
        if (!AsyncDispatchContext::Prepare(amx, "mysql_transaction_commit", handle->Id(), std::move(callback_str),
                                           format_str, params, 4, ctx, /*allow_unregistered=*/true)) {
            return 0;
        }

        auto stmts = std::make_shared<const std::vector<std::string>>(tr->statements);
        db::QueryTask task;
        task.sql = "START TRANSACTION";
        task.batch_statements = stmts;
        task.batch_runner = [stmts, repeatable = tr->repeatable,
                             ctx = std::move(ctx)](db::Connection& conn, db::WorkerProgress&) mutable {
            auto outcome = std::make_shared<db::TransactionOutcome>(db::RunTransaction(
                conn, *stmts, repeatable, ctx.callback != nullptr,
                [&ctx](const db::QueryOutcome& q, const std::string& sql) { PostQueryWarnings(ctx, q, sql); }));
            if (outcome->cancelled) {
                return;
            }
            Dispatcher::Instance().Post(
                [ctx = std::move(ctx), outcome = std::move(outcome)]() { FinishTransaction(ctx, *outcome); });
        };
        if (!handle->QueueTQuery(std::move(task))) {
            LogError(amx, "mysql_transaction_commit", "failed to queue query");
            return 0;
        }
        // Only a queued transaction is consumed, so the script can try again after an error above.
        g_transactions.Remove(params[1]);
        LogDebugReturn(amx, "mysql_transaction_commit", 1);
        return 1;
    }, "dss");
}

cell AMX_NATIVE_CALL mysql_is_connected(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_is_connected", 1, [&]() -> cell {
        auto handle = RequireHandle(amx, params[1], "mysql_is_connected");
        const cell ret_val = handle && handle->IsConnected() ? 1 : 0;
        LogDebugReturn(amx, "mysql_is_connected", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL mysql_get_statistic(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "mysql_get_statistic", 2, [&]() -> cell {
        auto handle = RequireHandle(amx, params[2], "mysql_get_statistic");
        if (!handle) {
            return -1;
        }
        const db::Handle::Statistics s = handle->GetStatistics();
        std::uint32_t value = 0;
        switch (params[1]) {
            case 0: value = s.queries; break;
            case 1: value = s.errors; break;
            case 2: value = s.average_us; break;
            case 3: value = s.max_us; break;
            case 4: value = s.reconnects; break;
            case 5: value = s.wait_ms; break;
            default:
                LogError(amx, "mysql_get_statistic", "unknown statistic '" + std::to_string(params[1]) + "'");
                return -1;
        }
        const cell ret_val = static_cast<cell>(value & 0x7FFFFFFFu);
        LogDebugReturn(amx, "mysql_get_statistic", ret_val);
        return ret_val;
    }, "dd");
}

cell AMX_NATIVE_CALL mysql_destroy_options(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "mysql_destroy_options", 1, [&]() -> cell {
        if (params[1] <= 0 || !Options::Instance().Destroy(static_cast<std::uint32_t>(params[1]))) {
            LogError(amx, "mysql_destroy_options", "invalid option id '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "mysql_destroy_options", 1);
        return 1;
    }, "d");
}

void PollConnectionChanges() {
    std::vector<std::pair<std::shared_ptr<db::Handle>, bool>> changes;
    db::HandleManager::Instance().PollStateChanges(changes);
    if (changes.empty()) {
        return;
    }
    static constexpr char kPublic[] = "OnMySQLConnectionChange";
    const auto scripts = ScriptRegistry::Instance().Snapshot();
    for (const auto& [handle, connected] : changes) {
        for (const auto& [amx, generation] : scripts) {
            // A script called before this one may have closed the handle, and another one may have its id now.
            if (db::HandleManager::Instance().Get(handle->Id()) != handle) {
                break;
            }
            int index = -1;
            if (!ScriptRegistry::Instance().IsValid(amx, generation) ||
                amx_FindPublic(amx, kPublic, &index) != AMX_ERR_NONE || index < 0) {
                continue;
            }
            std::vector<Callback::ArgVariant> args;
            args.emplace_back(Callback::CellArg{static_cast<cell>(handle->Id())});
            args.emplace_back(Callback::CellArg{connected ? 1 : 0});
            Callback(amx, generation, index, kPublic, std::move(args)).Execute();
        }
    }
}

void ReleaseScriptObjects(AMX* amx) {
    if (amx) {
        g_statements.RemoveOwnedBy(amx);
        g_transactions.RemoveOwnedBy(amx);
    }
}

void ReleaseAllScriptObjects() {
    g_statements.Clear();
    g_transactions.Clear();
    ForgetSavedCaches();
}

} // namespace mysqlplus::natives
