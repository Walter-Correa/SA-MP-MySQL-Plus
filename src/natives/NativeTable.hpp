#pragma once

#include <amx/amx.h>
#include <cstddef>

namespace mysqlplus {

const AMX_NATIVE_INFO* GetNativeTable();
std::size_t GetNativeCount();

namespace natives {

// Core option & logging natives
cell AMX_NATIVE_CALL mysql_log(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_init_options(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_set_option(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_global_options(AMX* amx, cell* params);

// Connection & query natives
cell AMX_NATIVE_CALL mysql_connect(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_connect_file(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_close(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_unprocessed_queries(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_pquery(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_tquery(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_query(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_tquery_file(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_query_file(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_errno(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_error(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_escape_string(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_format(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_get_charset(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_set_charset(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stat(AMX* amx, cell* params);

// Cache natives
cell AMX_NATIVE_CALL cache_get_row_count(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_field_count(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_result_count(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_field_name(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_field_type(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_set_result(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_index(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_index_int(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_index_float(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_is_value_index_null(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_name(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_name_int(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_value_name_float(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_is_value_name_null(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_save(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_delete(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_set_active(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_unset_active(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_is_any_active(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_is_valid(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_affected_rows(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_insert_id(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_warning_count(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_query_exec_time(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_query_string(AMX* amx, cell* params);

// ORM natives
cell AMX_NATIVE_CALL orm_create(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_destroy(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_errno(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_apply_cache(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_select(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_update(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_insert(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_delete(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_save(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_addvar_int(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_addvar_float(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_addvar_string(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_clear_vars(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_delvar(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_setkey(AMX* amx, cell* params);

// Natives that R41-4 does not have
cell AMX_NATIVE_CALL mysql_stmt_create(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_destroy(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_bind(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_tquery(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_pquery(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_query(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_transaction_create(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_transaction_add(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_transaction_add_stmt(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_transaction_commit(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_transaction_destroy(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_is_connected(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_get_statistic(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_destroy_options(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_rows(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_int(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_float(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_bool(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_string(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_is_null(AMX* amx, cell* params);
cell AMX_NATIVE_CALL mysql_stmt_create_file(AMX* amx, cell* params);
cell AMX_NATIVE_CALL cache_get_string_length(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_update_columns(AMX* amx, cell* params);
cell AMX_NATIVE_CALL orm_setnull(AMX* amx, cell* params);

} // namespace natives

} // namespace mysqlplus
