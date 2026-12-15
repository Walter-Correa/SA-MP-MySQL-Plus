#include "natives/NativeTable.hpp"

namespace mysqlplus {

namespace {

#define MYSQLPLUS_NATIVE_ENTRY(name) { #name, &natives::name }

const AMX_NATIVE_INFO kNativeList[] = {
    MYSQLPLUS_NATIVE_ENTRY(orm_create),
    MYSQLPLUS_NATIVE_ENTRY(orm_destroy),
    MYSQLPLUS_NATIVE_ENTRY(orm_errno),
    MYSQLPLUS_NATIVE_ENTRY(orm_apply_cache),
    MYSQLPLUS_NATIVE_ENTRY(orm_select),
    MYSQLPLUS_NATIVE_ENTRY(orm_update),
    MYSQLPLUS_NATIVE_ENTRY(orm_insert),
    MYSQLPLUS_NATIVE_ENTRY(orm_delete),
    MYSQLPLUS_NATIVE_ENTRY(orm_save),
    MYSQLPLUS_NATIVE_ENTRY(orm_addvar_int),
    MYSQLPLUS_NATIVE_ENTRY(orm_addvar_float),
    MYSQLPLUS_NATIVE_ENTRY(orm_addvar_string),
    MYSQLPLUS_NATIVE_ENTRY(orm_clear_vars),
    MYSQLPLUS_NATIVE_ENTRY(orm_delvar),
    MYSQLPLUS_NATIVE_ENTRY(orm_setkey),

    MYSQLPLUS_NATIVE_ENTRY(mysql_log),
    MYSQLPLUS_NATIVE_ENTRY(mysql_connect),
    MYSQLPLUS_NATIVE_ENTRY(mysql_connect_file),
    MYSQLPLUS_NATIVE_ENTRY(mysql_close),
    MYSQLPLUS_NATIVE_ENTRY(mysql_unprocessed_queries),
    MYSQLPLUS_NATIVE_ENTRY(mysql_global_options),
    MYSQLPLUS_NATIVE_ENTRY(mysql_init_options),
    MYSQLPLUS_NATIVE_ENTRY(mysql_set_option),
    MYSQLPLUS_NATIVE_ENTRY(mysql_pquery),
    MYSQLPLUS_NATIVE_ENTRY(mysql_tquery),
    MYSQLPLUS_NATIVE_ENTRY(mysql_query),
    MYSQLPLUS_NATIVE_ENTRY(mysql_tquery_file),
    MYSQLPLUS_NATIVE_ENTRY(mysql_query_file),
    MYSQLPLUS_NATIVE_ENTRY(mysql_errno),
    MYSQLPLUS_NATIVE_ENTRY(mysql_error),
    MYSQLPLUS_NATIVE_ENTRY(mysql_escape_string),
    MYSQLPLUS_NATIVE_ENTRY(mysql_format),
    MYSQLPLUS_NATIVE_ENTRY(mysql_get_charset),
    MYSQLPLUS_NATIVE_ENTRY(mysql_set_charset),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stat),

    MYSQLPLUS_NATIVE_ENTRY(cache_get_row_count),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_field_count),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_result_count),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_field_name),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_field_type),
    MYSQLPLUS_NATIVE_ENTRY(cache_set_result),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_index),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_index_int),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_index_float),
    MYSQLPLUS_NATIVE_ENTRY(cache_is_value_index_null),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_name),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_name_int),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_value_name_float),
    MYSQLPLUS_NATIVE_ENTRY(cache_is_value_name_null),
    MYSQLPLUS_NATIVE_ENTRY(cache_save),
    MYSQLPLUS_NATIVE_ENTRY(cache_delete),
    MYSQLPLUS_NATIVE_ENTRY(cache_set_active),
    MYSQLPLUS_NATIVE_ENTRY(cache_unset_active),
    MYSQLPLUS_NATIVE_ENTRY(cache_is_any_active),
    MYSQLPLUS_NATIVE_ENTRY(cache_is_valid),
    MYSQLPLUS_NATIVE_ENTRY(cache_affected_rows),
    MYSQLPLUS_NATIVE_ENTRY(cache_insert_id),
    MYSQLPLUS_NATIVE_ENTRY(cache_warning_count),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_query_exec_time),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_query_string),

    // Natives that R41-4 does not have
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_create),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_destroy),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_bind),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_tquery),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_pquery),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_query),
    MYSQLPLUS_NATIVE_ENTRY(mysql_transaction_create),
    MYSQLPLUS_NATIVE_ENTRY(mysql_transaction_add),
    MYSQLPLUS_NATIVE_ENTRY(mysql_transaction_add_stmt),
    MYSQLPLUS_NATIVE_ENTRY(mysql_transaction_commit),
    MYSQLPLUS_NATIVE_ENTRY(mysql_transaction_destroy),
    MYSQLPLUS_NATIVE_ENTRY(mysql_is_connected),
    MYSQLPLUS_NATIVE_ENTRY(mysql_get_statistic),
    MYSQLPLUS_NATIVE_ENTRY(mysql_destroy_options),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_rows),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_int),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_float),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_bool),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_string),
    MYSQLPLUS_NATIVE_ENTRY(cache_is_null),
    MYSQLPLUS_NATIVE_ENTRY(mysql_stmt_create_file),
    MYSQLPLUS_NATIVE_ENTRY(cache_get_string_length),
    MYSQLPLUS_NATIVE_ENTRY(orm_update_columns),
    MYSQLPLUS_NATIVE_ENTRY(orm_setnull),
    {nullptr, nullptr}
};

#undef MYSQLPLUS_NATIVE_ENTRY

static_assert((sizeof(kNativeList) / sizeof(kNativeList[0])) - 1 == 60 + 24,
              "the 60 natives of R41-4 plus the newer ones");

} // namespace

const AMX_NATIVE_INFO* GetNativeTable() {
    return kNativeList;
}

std::size_t GetNativeCount() {
    return (sizeof(kNativeList) / sizeof(kNativeList[0])) - 1;
}

} // namespace mysqlplus
