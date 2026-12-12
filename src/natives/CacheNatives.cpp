#include "natives/NativeTable.hpp"

#include "amx/AmxString.hpp"
#include "core/Logger.hpp"
#include "core/Numeric.hpp"
#include "db/Result.hpp"
#include "natives/NativeGuard.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace mysqlplus::natives {

namespace {

void LogDebugReturn(AMX* amx, std::string_view native_name, cell value) {
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     "return value: '" + std::to_string(value) + "'");
    }
}

db::ResultSet* RequireActiveResultSet(AMX* amx, std::string_view native_name) {
    db::ResultSet* rs = db::CacheManager::Instance().GetActive();
    if (!rs) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "no active cache");
        return nullptr;
    }
    return rs;
}

const db::Result* RequireActiveResult(AMX* amx, std::string_view native_name) {
    db::ResultSet* rs = RequireActiveResultSet(amx, native_name);
    if (!rs) {
        return nullptr;
    }
    const db::Result* r = rs->ActiveResult();
    if (!r) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "active cache has no results");
        return nullptr;
    }
    return r;
}

bool RequireRefCell(AMX* amx, cell amx_addr, std::string_view native_name, cell*& out_ptr) {
    if (amx_GetAddr(amx, amx_addr, &out_ptr) != AMX_ERR_NONE || !out_ptr) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid reference passed");
        return false;
    }
    return true;
}

bool FetchCellByIndex(
    AMX* amx,
    const db::Result* r,
    cell row_cell,
    cell col_cell,
    std::string_view native_name,
    const char*& out_val) {
    if (row_cell < 0 || col_cell < 0 ||
        !r->GetValueByIndex(static_cast<std::uint32_t>(row_cell),
                            static_cast<std::uint32_t>(col_cell),
                            out_val)) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            "invalid row ('" + std::to_string(row_cell) + "') or field ('" +
                std::to_string(col_cell) + "') index");
        return false;
    }
    return true;
}

bool FetchCellByName(
    AMX* amx,
    cell row_cell,
    cell name_amx_addr,
    std::string_view native_name,
    const char*& out_val) {
    std::string field_name;
    if (!amx_str::Read(amx, name_amx_addr, field_name)) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "invalid field name parameter");
        return false;
    }
    if (field_name.empty()) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "empty field name");
        return false;
    }

    db::ResultSet* rs = db::CacheManager::Instance().GetActive();
    if (!rs) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "no active cache");
        return false;
    }
    const db::Result* r = rs->ActiveResult();
    if (!r) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "active cache has no results");
        return false;
    }

    if (row_cell < 0 || static_cast<std::uint64_t>(row_cell) >= r->RowCount()) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            "invalid row index '" + std::to_string(row_cell) +
                "' (number of rows: '" + std::to_string(r->RowCount()) + "')");
        return false;
    }

    bool found = false;
    if (!r->GetValueByName(static_cast<std::uint32_t>(row_cell), field_name, out_val, found) || !found) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            "field '" + field_name + "' not found");
        return false;
    }
    return true;
}

cell AssignIntCell(AMX* amx, cell* dest_addr, const char* data, std::string_view native_name) {
    if (!data) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "value 'NULL' is not a number");
        return 0;
    }
    std::int32_t parsed = 0;
    if (!numeric::ParseInt(data, parsed)) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            std::string("value '") + data + "' is not a number");
        return 0;
    }
    *dest_addr = static_cast<cell>(parsed);
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     "assigned value: '" + std::to_string(*dest_addr) + "'");
    }
    LogDebugReturn(amx, native_name, 1);
    return 1;
}

cell AssignFloatCell(AMX* amx, cell* dest_addr, const char* data, std::string_view native_name) {
    if (!data) {
        Logger::Instance().LogNative(LogLevel::Error, amx, native_name, "value 'NULL' is not a number");
        return 0;
    }
    float parsed = 0.0f;
    if (!numeric::ParseFloat(data, parsed)) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            std::string("value '") + data + "' is not a number");
        return 0;
    }
    cell raw_cell = 0;
    std::memcpy(&raw_cell, &parsed, sizeof(float));
    *dest_addr = raw_cell;
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     "assigned value: '" + std::to_string(parsed) + "'");
    }
    LogDebugReturn(amx, native_name, 1);
    return 1;
}

cell AssignStringCell(AMX* amx, cell dest_amx_addr, cell max_len, const char* data, std::string_view native_name) {
    const char* text = data ? data : "NULL";
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     std::string("assigned value: '") + text + "'");
    }
    if (!amx_str::WriteCString(amx, dest_amx_addr, text, max_len)) {
        Logger::Instance().LogNative(
            LogLevel::Error,
            amx,
            native_name,
            "invalid destination array or size (" + std::to_string(max_len) + ")");
        return 0;
    }
    LogDebugReturn(amx, native_name, 1);
    return 1;
}

cell AssignNullFlag(AMX* amx, cell* dest_addr, const char* data, std::string_view native_name) {
    *dest_addr = (data == nullptr) ? 1 : 0;
    if (Logger::Instance().IsEnabled(LogLevel::Debug)) {
        Logger::Instance().LogNative(LogLevel::Debug, amx, native_name,
                                     "assigned value: '" + std::to_string(*dest_addr) + "'");
    }
    LogDebugReturn(amx, native_name, 1);
    return 1;
}

} // namespace

cell AMX_NATIVE_CALL cache_get_row_count(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_row_count", 1, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_row_count") ||
            !RequireRefCell(amx, params[1], "cache_get_row_count", dest)) {
            return 0;
        }
        const db::Result* r = RequireActiveResult(amx, "cache_get_row_count");
        if (!r) {
            return 0;
        }
        *dest = static_cast<cell>(r->RowCount());
        LogDebugReturn(amx, "cache_get_row_count", 1);
        return 1;
    }, "r");
}

cell AMX_NATIVE_CALL cache_get_field_count(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_field_count", 1, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_field_count") ||
            !RequireRefCell(amx, params[1], "cache_get_field_count", dest)) {
            return 0;
        }
        const db::Result* r = RequireActiveResult(amx, "cache_get_field_count");
        if (!r) {
            return 0;
        }
        *dest = static_cast<cell>(r->FieldCount());
        LogDebugReturn(amx, "cache_get_field_count", 1);
        return 1;
    }, "r");
}

cell AMX_NATIVE_CALL cache_get_result_count(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_result_count", 1, [&]() -> cell {
        db::ResultSet* rs = RequireActiveResultSet(amx, "cache_get_result_count");
        if (!rs) {
            return 0;
        }
        cell* dest = nullptr;
        if (!RequireRefCell(amx, params[1], "cache_get_result_count", dest)) {
            return 0;
        }
        *dest = static_cast<cell>(rs->ResultCount());
        LogDebugReturn(amx, "cache_get_result_count", 1);
        return 1;
    }, "r");
}

cell AMX_NATIVE_CALL cache_get_field_name(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_field_name", 3, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_get_field_name");
        if (!r) {
            return 0;
        }
        std::string field_name;
        if (params[1] < 0 || !r->GetFieldName(static_cast<std::uint32_t>(params[1]), field_name)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "cache_get_field_name",
                                         "invalid index '" + std::to_string(params[1]) + "'");
            return 0;
        }
        if (!amx_str::Write(amx, params[2], field_name, params[3])) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "cache_get_field_name",
                "invalid destination array or size (" + std::to_string(params[3]) + ")");
            return 0;
        }
        LogDebugReturn(amx, "cache_get_field_name", 1);
        return 1;
    }, "drd");
}

cell AMX_NATIVE_CALL cache_get_field_type(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "cache_get_field_type", 1, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_get_field_type");
        if (!r) {
            return -1;
        }
        enum_field_types field_type = MYSQL_TYPE_NULL;
        if (params[1] < 0 || !r->GetFieldType(static_cast<std::uint32_t>(params[1]), field_type)) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "cache_get_field_type",
                                         "invalid index '" + std::to_string(params[1]) + "'");
            return -1;
        }
        const cell ret_val = static_cast<cell>(field_type);
        LogDebugReturn(amx, "cache_get_field_type", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL cache_set_result(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_set_result", 1, [&]() -> cell {
        db::ResultSet* rs = RequireActiveResultSet(amx, "cache_set_result");
        if (!rs) {
            return 0;
        }
        const bool ok = params[1] >= 0 && rs->SetActiveResult(static_cast<std::size_t>(params[1]));
        const cell ret_val = ok ? 1 : 0;
        LogDebugReturn(amx, "cache_set_result", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL cache_get_value_index(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_index", 4, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_get_value_index");
        if (!r) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByIndex(amx, r, params[1], params[2], "cache_get_value_index", data)) {
            return 0;
        }
        return AssignStringCell(amx, params[3], params[4], data, "cache_get_value_index");
    }, "ddrd");
}

cell AMX_NATIVE_CALL cache_get_value_index_int(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_index_int", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_value_index_int") ||
            !RequireRefCell(amx, params[3], "cache_get_value_index_int", dest)) {
            return 0;
        }
        const db::Result* r = RequireActiveResult(amx, "cache_get_value_index_int");
        if (!r) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByIndex(amx, r, params[1], params[2], "cache_get_value_index_int", data)) {
            return 0;
        }
        return AssignIntCell(amx, dest, data, "cache_get_value_index_int");
    }, "ddr");
}

cell AMX_NATIVE_CALL cache_get_value_index_float(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_index_float", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_value_index_float") ||
            !RequireRefCell(amx, params[3], "cache_get_value_index_float", dest)) {
            return 0;
        }
        const db::Result* r = RequireActiveResult(amx, "cache_get_value_index_float");
        if (!r) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByIndex(amx, r, params[1], params[2], "cache_get_value_index_float", data)) {
            return 0;
        }
        return AssignFloatCell(amx, dest, data, "cache_get_value_index_float");
    }, "ddr");
}

cell AMX_NATIVE_CALL cache_is_value_index_null(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_is_value_index_null", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_is_value_index_null") ||
            !RequireRefCell(amx, params[3], "cache_is_value_index_null", dest)) {
            return 0;
        }
        const db::Result* r = RequireActiveResult(amx, "cache_is_value_index_null");
        if (!r) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByIndex(amx, r, params[1], params[2], "cache_is_value_index_null", data)) {
            return 0;
        }
        return AssignNullFlag(amx, dest, data, "cache_is_value_index_null");
    }, "ddr");
}

cell AMX_NATIVE_CALL cache_get_value_name(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_name", 4, [&]() -> cell {
        const char* data = nullptr;
        if (!FetchCellByName(amx, params[1], params[2], "cache_get_value_name", data)) {
            return 0;
        }
        return AssignStringCell(amx, params[3], params[4], data, "cache_get_value_name");
    }, "dsrd");
}

cell AMX_NATIVE_CALL cache_get_value_name_int(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_name_int", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_value_name_int") ||
            !RequireRefCell(amx, params[3], "cache_get_value_name_int", dest)) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByName(amx, params[1], params[2], "cache_get_value_name_int", data)) {
            return 0;
        }
        return AssignIntCell(amx, dest, data, "cache_get_value_name_int");
    }, "dsr");
}

cell AMX_NATIVE_CALL cache_get_value_name_float(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_value_name_float", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_get_value_name_float") ||
            !RequireRefCell(amx, params[3], "cache_get_value_name_float", dest)) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByName(amx, params[1], params[2], "cache_get_value_name_float", data)) {
            return 0;
        }
        return AssignFloatCell(amx, dest, data, "cache_get_value_name_float");
    }, "dsr");
}

cell AMX_NATIVE_CALL cache_is_value_name_null(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_is_value_name_null", 3, [&]() -> cell {
        cell* dest = nullptr;
        if (!RequireActiveResultSet(amx, "cache_is_value_name_null") ||
            !RequireRefCell(amx, params[3], "cache_is_value_name_null", dest)) {
            return 0;
        }
        const char* data = nullptr;
        if (!FetchCellByName(amx, params[1], params[2], "cache_is_value_name_null", data)) {
            return 0;
        }
        return AssignNullFlag(amx, dest, data, "cache_is_value_name_null");
    }, "dsr");
}

cell AMX_NATIVE_CALL cache_save(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_save", 0, [&]() -> cell {
        bool had_active = false;
        const std::uint32_t id = db::CacheManager::Instance().SaveActive(had_active);
        if (!had_active) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "cache_save", "no active cache");
            return 0;
        }
        const cell ret_val = static_cast<cell>(id);
        LogDebugReturn(amx, "cache_save", ret_val);
        return ret_val;
    }, "");
}

cell AMX_NATIVE_CALL cache_delete(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_delete", 1, [&]() -> cell {
        if (params[1] <= 0 || !db::CacheManager::Instance().Delete(static_cast<std::uint32_t>(params[1]))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "cache_delete",
                                         "invalid cache id '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "cache_delete", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL cache_set_active(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_set_active", 1, [&]() -> cell {
        if (params[1] <= 0 || !db::CacheManager::Instance().SetActive(static_cast<std::uint32_t>(params[1]))) {
            Logger::Instance().LogNative(LogLevel::Error, amx, "cache_set_active",
                                         "invalid cache id '" + std::to_string(params[1]) + "'");
            return 0;
        }
        LogDebugReturn(amx, "cache_set_active", 1);
        return 1;
    }, "d");
}

cell AMX_NATIVE_CALL cache_unset_active(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_unset_active", 0, [&]() -> cell {
        db::CacheManager::Instance().UnsetActive();
        LogDebugReturn(amx, "cache_unset_active", 1);
        return 1;
    }, "");
}

cell AMX_NATIVE_CALL cache_is_any_active(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_is_any_active", 0, [&]() -> cell {
        const cell ret_val = db::CacheManager::Instance().IsAnyActive() ? 1 : 0;
        LogDebugReturn(amx, "cache_is_any_active", ret_val);
        return ret_val;
    }, "");
}

cell AMX_NATIVE_CALL cache_is_valid(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_is_valid", 1, [&]() -> cell {
        const bool valid =
            params[1] > 0 && db::CacheManager::Instance().IsValid(static_cast<std::uint32_t>(params[1]));
        const cell ret_val = valid ? 1 : 0;
        LogDebugReturn(amx, "cache_is_valid", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL cache_affected_rows(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "cache_affected_rows", 0, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_affected_rows");
        if (!r) {
            return -1;
        }
        const cell ret_val = static_cast<cell>(r->AffectedRows());
        LogDebugReturn(amx, "cache_affected_rows", ret_val);
        return ret_val;
    }, "");
}

cell AMX_NATIVE_CALL cache_insert_id(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "cache_insert_id", 0, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_insert_id");
        if (!r) {
            return -1;
        }
        const cell ret_val = static_cast<cell>(r->InsertId());
        LogDebugReturn(amx, "cache_insert_id", ret_val);
        return ret_val;
    }, "");
}

cell AMX_NATIVE_CALL cache_warning_count(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "cache_warning_count", 0, [&]() -> cell {
        const db::Result* r = RequireActiveResult(amx, "cache_warning_count");
        if (!r) {
            return -1;
        }
        const cell ret_val = static_cast<cell>(r->WarningCount());
        LogDebugReturn(amx, "cache_warning_count", ret_val);
        return ret_val;
    }, "");
}

cell AMX_NATIVE_CALL cache_get_query_exec_time(AMX* amx, cell* params) {
    return GuardNative<-1>(amx, params, "cache_get_query_exec_time", 1, [&]() -> cell {
        db::ResultSet* rs = RequireActiveResultSet(amx, "cache_get_query_exec_time");
        if (!rs) {
            return -1;
        }
        const db::ExecTimeUnit unit =
            (params[1] == 0) ? db::ExecTimeUnit::Milliseconds : db::ExecTimeUnit::Microseconds;
        const cell ret_val = static_cast<cell>(rs->ExecutionTime(unit));
        LogDebugReturn(amx, "cache_get_query_exec_time", ret_val);
        return ret_val;
    }, "d");
}

cell AMX_NATIVE_CALL cache_get_query_string(AMX* amx, cell* params) {
    return GuardNative<0>(amx, params, "cache_get_query_string", 2, [&]() -> cell {
        db::ResultSet* rs = RequireActiveResultSet(amx, "cache_get_query_string");
        if (!rs) {
            return 0;
        }
        if (!amx_str::Write(amx, params[1], rs->ExecutedQuery(), params[2])) {
            Logger::Instance().LogNative(
                LogLevel::Error,
                amx,
                "cache_get_query_string",
                "invalid destination array or size (" + std::to_string(params[2]) + ")");
            return 0;
        }
        LogDebugReturn(amx, "cache_get_query_string", 1);
        return 1;
    }, "rd");
}

} // namespace mysqlplus::natives
