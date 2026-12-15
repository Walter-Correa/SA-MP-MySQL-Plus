#include "natives/NativeTable.hpp"

#include "amx/AmxString.hpp"
#include "core/Logger.hpp"
#include "db/Result.hpp"
#include "natives/AsyncDispatch.hpp"
#include "natives/NativeGuard.hpp"
#include "orm/Orm.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mysqlplus::natives {

namespace {

std::shared_ptr<orm::OrmInstance> RequireOrm(AMX* amx, cell raw_id, std::string_view native_name) {
    if (raw_id <= 0) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name,
                                     "invalid orm id '" + std::to_string(raw_id) + "'");
        return nullptr;
    }
    auto orm = orm::OrmManager::Instance().Get(static_cast<std::uint32_t>(raw_id));
    if (!orm) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name,
                                     "invalid orm id '" + std::to_string(raw_id) + "'");
        return nullptr;
    }
    return orm;
}

cell AddOrmVariable(
    AMX* amx,
    cell* params,
    orm::OrmVariableType type,
    std::string_view native_name) {

    auto orm = RequireOrm(amx, params[1], native_name);
    if (!orm) {
        return 0;
    }

    const cell var_addr = params[2];
    const cell maxlen = (type == orm::OrmVariableType::String) ? params[3] : 0;
    const cell col_param = (type == orm::OrmVariableType::String) ? params[4] : params[3];

    std::string column_name;
    if (!amx_str::Read(amx, col_param, column_name)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid string parameter");
        return 0;
    }

    std::string err;
    if (!orm->AddVariable(amx, type, column_name, var_addr, maxlen, err)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "orm error: " + err);
        return 0;
    }

    LogDebugReturn(amx, native_name, 1);
    return 1;
}

// "money, level" -> {"money", "level"}. False when a name is missing.
bool SplitColumnList(std::string_view list, std::vector<std::string>& out) {
    while (true) {
        const std::size_t comma = list.find(',');
        std::string_view name = list.substr(0, comma);
        const std::size_t first = name.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) {
            return false;
        }
        out.emplace_back(name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1u));
        if (comma == std::string_view::npos) {
            return true;
        }
        list.remove_prefix(comma + 1u);
    }
}

cell DispatchOrmQuery(
    AMX* amx,
    cell* params,
    orm::OrmQueryType op,
    std::string_view native_name,
    std::size_t callback_param = 2) {

    auto orm = RequireOrm(amx, params[1], native_name);
    if (!orm) {
        return 0;
    }

    const std::uint32_t handle_id = orm->HandleId();
    auto handle = db::HandleManager::Instance().Get(handle_id);
    if (!handle) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            "handle id '" + std::to_string(handle_id) + "' passed to orm instance is invalid");
        return 0;
    }

    std::string callback_str;
    std::string format_str;
    if (!amx_str::Read(amx, params[callback_param], callback_str) ||
        !amx_str::Read(amx, params[callback_param + 1u], format_str)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid string parameter");
        return 0;
    }

    // orm_update_columns takes the column names before the callback.
    std::vector<std::string> columns;
    const bool only_columns = callback_param > 2u;
    if (only_columns) {
        std::string list;
        if (!amx_str::Read(amx, params[2], list)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid string parameter");
            return 0;
        }
        if (!SplitColumnList(list, columns)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "empty column name in '" + list + "'");
            return 0;
        }
    }

    AsyncDispatchContext ctx;
    if (!AsyncDispatchContext::Prepare(
            amx,
            native_name,
            handle_id,
            std::move(callback_str),
            format_str,
            params,
            callback_param + 2u,
            ctx)) {
        return 0;
    }

    if (op == orm::OrmQueryType::Save) {
        op = orm->DetermineSaveQueryType();
    }

    std::string query_str;
    std::vector<std::uint64_t> bound_var_ids;
    std::string err;
    if (!orm->GenerateQuery(op, handle, query_str, bound_var_ids, err, only_columns ? &columns : nullptr)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "orm error: " + err);
        return 0;
    }

    if (Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().LogNative(LogLevel::Info, amx, native_name,
                                     "generated query \"" + query_str + "\"");
    }

    std::weak_ptr<orm::OrmInstance> weak_orm = orm;
    const bool need_result = (op == orm::OrmQueryType::Select || op == orm::OrmQueryType::Insert);

    std::function<void(const AsyncDispatchContext&, const db::QueryOutcome&)> before_cb;
    if (need_result) {
        before_cb = [weak_orm, op, bound_var_ids = std::move(bound_var_ids)](
                        const AsyncDispatchContext& /*dispatch_ctx*/,
                        const db::QueryOutcome& outcome) {
            auto inst = weak_orm.lock();
            if (!inst || inst->IsDestroyed()) {
                return;
            }
            const db::Result* active = outcome.result ? outcome.result->ActiveResult() : nullptr;
            if (op == orm::OrmQueryType::Select) {
                inst->ApplySelectResult(active, bound_var_ids, 0);
            } else {
                inst->UpdateKeyValue(active);
            }
        };
    }

    auto after_cb = [weak_orm]() {
        if (auto inst = weak_orm.lock(); inst && !inst->IsDestroyed()) {
            inst->ResetErrno();
        }
    };

    if (!SubmitAsyncQuery(
            handle,
            std::move(ctx),
            std::move(query_str),
            /*parallel=*/false,
            /*bind_active_cache=*/false,
            need_result,
            std::move(before_cb),
            std::move(after_cb))) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "failed to queue query");
        return 0;
    }

    LogDebugReturn(amx, native_name, 1);
    return 1;
}

} // namespace

cell AMX_NATIVE_CALL orm_create(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_create", 2, [&]() -> cell {
        std::string table;
        if (!amx_str::Read(amx, params[1], table)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_create", "invalid string parameter");
            return 0;
        }
        const cell raw_handle = params[2];
        const std::uint32_t handle_id = raw_handle > 0 ? static_cast<std::uint32_t>(raw_handle) : 0u;
        std::string err;
        const std::uint32_t orm_id = orm::OrmManager::Instance().Create(amx, handle_id, std::move(table), err);
        if (orm_id == 0) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_create", "orm error: " + err);
            return 0;
        }
        const cell ret_val = static_cast<cell>(orm_id);
        LogDebugReturn(amx, "orm_create", ret_val);
        return ret_val;
    }, "sd");
}

cell AMX_NATIVE_CALL orm_destroy(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_destroy", 1, [&]() -> cell {
        const cell raw_id = params[1];
        if (raw_id <= 0 || !orm::OrmManager::Instance().Destroy(static_cast<std::uint32_t>(raw_id))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_destroy",
                                         "invalid orm id '" + std::to_string(raw_id) + "'");
            return 0;
        }
        LogDebugReturn(amx, "orm_destroy", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL orm_errno(AMX* amx, cell* params) {
    constexpr cell kInvalidOrmError = static_cast<cell>(orm::OrmErrno::Invalid);
    return GuardNative<kInvalidOrmError>(amx, params, "orm_errno", 1, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_errno");
        if (!orm) {
            return kInvalidOrmError;
        }
        const cell ret_val = static_cast<cell>(orm->LastErrno());
        LogDebugReturn(amx, "orm_errno", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL orm_apply_cache(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_apply_cache", 3, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_apply_cache");
        if (!orm) {
            return 0;
        }

        db::ResultSet* rs = db::CacheManager::Instance().GetActive();
        if (!rs) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_apply_cache", "no active resultset");
            return 0;
        }

        const cell result_idx = params[3];
        const db::Result* res = (result_idx >= 0)
            ? rs->ResultAt(static_cast<std::size_t>(result_idx))
            : nullptr;
        if (!res) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_apply_cache",
                                         "invalid resultset index '" + std::to_string(result_idx) + "'");
            return 0;
        }

        const cell row_idx = params[2];
        if (row_idx < 0 || !orm->ApplyCacheResult(res, static_cast<std::uint32_t>(row_idx))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_apply_cache",
                                         "invalid row index index '" + std::to_string(row_idx) + "'");
            return 0;
        }

        LogDebugReturn(amx, "orm_apply_cache", 1);
        return 1;
    }, "ddd");
}

cell AMX_NATIVE_CALL orm_select(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_select", 3, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Select, "orm_select");
    }, "dss");
}

cell AMX_NATIVE_CALL orm_update(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_update", 3, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Update, "orm_update");
    }, "dss");
}

cell AMX_NATIVE_CALL orm_update_columns(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_update_columns", 4, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Update, "orm_update_columns", 3);
    }, "dsss");
}

cell AMX_NATIVE_CALL orm_insert(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_insert", 3, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Insert, "orm_insert");
    }, "dss");
}

cell AMX_NATIVE_CALL orm_delete(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_delete", 3, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Delete, "orm_delete");
    }, "dss");
}

cell AMX_NATIVE_CALL orm_save(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_save", 3, [&]() -> cell {
        return DispatchOrmQuery(amx, params, orm::OrmQueryType::Save, "orm_save");
    }, "dss");
}

cell AMX_NATIVE_CALL orm_addvar_int(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_addvar_int", 3, [&]() -> cell {
        return AddOrmVariable(amx, params, orm::OrmVariableType::Int, "orm_addvar_int");
    }, "drs");
}

cell AMX_NATIVE_CALL orm_addvar_float(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_addvar_float", 3, [&]() -> cell {
        return AddOrmVariable(amx, params, orm::OrmVariableType::Float, "orm_addvar_float");
    }, "drs");
}

cell AMX_NATIVE_CALL orm_addvar_string(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_addvar_string", 4, [&]() -> cell {
        return AddOrmVariable(amx, params, orm::OrmVariableType::String, "orm_addvar_string");
    }, "drds");
}

cell AMX_NATIVE_CALL orm_clear_vars(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_clear_vars", 1, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_clear_vars");
        if (!orm) {
            return 0;
        }
        orm->ClearAllVariables();
        LogDebugReturn(amx, "orm_clear_vars", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL orm_delvar(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_delvar", 2, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_delvar");
        if (!orm) {
            return 0;
        }
        std::string column_name;
        if (!amx_str::Read(amx, params[2], column_name)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_delvar", "invalid string parameter");
            return 0;
        }
        if (column_name.empty()) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_delvar", "empty column name");
            return 0;
        }
        std::string err;
        if (!orm->RemoveVariable(column_name, err)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_delvar", "orm error: " + err);
            return 0;
        }
        LogDebugReturn(amx, "orm_delvar", 1);
        return 1;
    }, "ds");
}

cell AMX_NATIVE_CALL orm_setkey(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_setkey", 2, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_setkey");
        if (!orm) {
            return 0;
        }
        std::string column_name;
        if (!amx_str::Read(amx, params[2], column_name)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_setkey", "invalid string parameter");
            return 0;
        }
        if (column_name.empty()) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_setkey", "empty column name");
            return 0;
        }
        std::string err;
        if (!orm->SetKeyVariable(column_name, err)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_setkey", "orm error: " + err);
            return 0;
        }
        LogDebugReturn(amx, "orm_setkey", 1);
        return 1;
    }, "ds");
}

cell AMX_NATIVE_CALL orm_setnull(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "orm_setnull", 3, [&]() -> cell {
        auto orm = RequireOrm(amx, params[1], "orm_setnull");
        if (!orm) {
            return 0;
        }
        std::string column_name;
        if (!amx_str::Read(amx, params[2], column_name)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_setnull", "invalid string parameter");
            return 0;
        }
        std::string err;
        if (!orm->SetNullValue(column_name, params[3], err)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "orm_setnull", "orm error: " + err);
            return 0;
        }
        LogDebugReturn(amx, "orm_setnull", 1);
        return 1;
    }, "dsd");
}

} // namespace mysqlplus::natives
