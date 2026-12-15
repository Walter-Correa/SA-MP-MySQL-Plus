# API Reference

Reference for every native, callback and constant of [`a_mysql.inc`](../a_mysql.inc) (`MYSQL_PLUS_VERSION_STRING = "1.2.1"`). It has the whole R41-4 API and more: [Migrating from R41-4](migrating-from-r41-4.md) lists the differences and the [natives that R41-4 does not have](migrating-from-r41-4.md#6-new-natives).

Every native logs its errors to `logs/plugins/mysql.log` when the log level includes `ERROR` (see [`mysql_log`](#mysql_log)); the script file and line that called it are added when the script was compiled with `-d3` (see [Getting Started](getting-started.md#7-logs)). A native called with fewer parameters than it needs logs `insufficient parameters (expected at least N, got M)` and returns its failure value.

Each entry below has the signature, the parameters, the return value, the errors, the behavior and an example. Every example on this page compiles with pawncc 3.2.3664 and pawncc 3.10. [`Examples.pwn`](../Examples.pwn) is a complete gamemode that uses all of them together.

* [1. Constants and Enums](#1-constants-and-enums)
* [2. Connections and Options](#2-connections-and-options)
* [3. Queries](#3-queries)
* [4. Statements with Parameters](#4-statements-with-parameters)
* [5. Transactions](#5-transactions)
* [6. Strings, Charset and Status](#6-strings-charset-and-status)
* [7. Cache](#7-cache)
* [8. ORM](#8-orm)
* [9. Callbacks](#9-callbacks)
* [10. `mysql_format` Specifiers](#10-mysql_format-specifiers)

### Function index

| Function | What it does |
| :--- | :--- |
| [`mysql_log`](#mysql_log) | Chooses which log levels are written. |
| [`mysql_init_options`](#mysql_init_options) | Creates a set of connection options. |
| [`mysql_set_option`](#mysql_set_option) | Changes one connection option. |
| [`mysql_destroy_options`](#mysql_destroy_options) | Destroys a set of connection options. |
| [`mysql_global_options`](#mysql_global_options) | Changes an option that applies to every connection. |
| [`mysql_connect`](#mysql_connect) | Opens a connection handle. |
| [`mysql_connect_file`](#mysql_connect_file) | Opens a connection handle from an `.ini` file. |
| [`mysql_close`](#mysql_close) | Closes a connection handle. |
| [`mysql_unprocessed_queries`](#mysql_unprocessed_queries) | Counts the background queries of a handle that have not finished. |
| [`mysql_is_connected`](#mysql_is_connected) | Whether the database connection is open. |
| [`mysql_get_statistic`](#mysql_get_statistic) | Number of queries, errors, times and reconnects of a handle. |
| [`mysql_errno`](#mysql_errno) | Error code of the last connection attempt or synchronous query. |
| [`mysql_error`](#mysql_error) | Error text of the last connection attempt or synchronous query. |
| [`mysql_tquery`](#mysql_tquery) | Runs a query in the background, in order. |
| [`mysql_pquery`](#mysql_pquery) | Runs a query in the background, in parallel. |
| [`mysql_query`](#mysql_query) | Runs a query and waits for the answer. |
| [`mysql_tquery_file`](#mysql_tquery_file) | Runs the statements of a `.sql` file in the background. |
| [`mysql_query_file`](#mysql_query_file) | Runs the statements of a `.sql` file and waits. |
| [`mysql_stmt_create`](#mysql_stmt_create) | Creates a statement with `?` parameters. |
| [`mysql_stmt_create_file`](#mysql_stmt_create_file) | Creates a statement from a `.sql` file. |
| [`mysql_stmt_destroy`](#mysql_stmt_destroy) | Destroys a statement. |
| [`mysql_stmt_bind`](#mysql_stmt_bind) | Gives the values of the parameters. |
| [`mysql_stmt_tquery`](#mysql_stmt_tquery) | Runs a statement in the background, in order. |
| [`mysql_stmt_pquery`](#mysql_stmt_pquery) | Runs a statement in the background, in parallel. |
| [`mysql_stmt_query`](#mysql_stmt_query) | Runs a statement and waits for the answer. |
| [`mysql_transaction_create`](#mysql_transaction_create) | Starts a list of queries that are saved together. |
| [`mysql_transaction_add`](#mysql_transaction_add) | Adds a query to the transaction. |
| [`mysql_transaction_add_stmt`](#mysql_transaction_add_stmt) | Adds a statement to the transaction. |
| [`mysql_transaction_commit`](#mysql_transaction_commit) | Runs the transaction: all or nothing. |
| [`mysql_transaction_destroy`](#mysql_transaction_destroy) | Gives up a transaction that was not sent. |
| [`mysql_format`](#mysql_format) | Builds a query text, escaping strings with `%e`. |
| [`mysql_escape_string`](#mysql_escape_string) | Escapes a string for SQL. |
| [`mysql_set_charset`](#mysql_set_charset) | Sets the character set of a handle. |
| [`mysql_get_charset`](#mysql_get_charset) | Reads the character set of a handle. |
| [`mysql_stat`](#mysql_stat) | Reads the status text of the database server. |
| [`cache_get_rows`](#cache_get_rows) | Returns the number of rows. |
| [`cache_get_row_count`](#cache_get_row_count) / [`cache_num_rows`](#cache_get_row_count) | Number of rows of the result. |
| [`cache_get_field_count`](#cache_get_field_count) / [`cache_num_fields`](#cache_get_field_count) | Number of columns of the result. |
| [`cache_get_result_count`](#cache_get_result_count) / [`cache_num_results`](#cache_get_result_count) | Number of results in the cache. |
| [`cache_set_result`](#cache_set_result) | Selects which result the cache natives read. |
| [`cache_get_field_name`](#cache_get_field_name) | Name of a column. |
| [`cache_get_field_type`](#cache_get_field_type) | Type of a column. |
| [`cache_get_int`](#cache_get_int) | Returns a value as an integer. |
| [`cache_get_float`](#cache_get_float) | Returns a value as a float. |
| [`cache_get_bool`](#cache_get_bool) | Returns a value as a boolean. |
| [`cache_get_string`](#cache_get_string) | Reads a value as text, with a default for NULL. |
| [`cache_get_string_length`](#cache_get_string_length) | Length of the text of a value. |
| [`cache_is_null`](#cache_is_null) | Returns whether a value is NULL. |
| [`cache_get_value_index`](#cache_get_value_index) | Value as text, column by index. |
| [`cache_get_value_index_int`](#cache_get_value_index_int) | Value as an integer, column by index. |
| [`cache_get_value_index_float`](#cache_get_value_index_float) | Value as a float, column by index. |
| [`cache_get_value_index_bool`](#cache_get_value_index_bool) | Value as a boolean, column by index. |
| [`cache_is_value_index_null`](#cache_is_value_index_null) | Whether a value is NULL, column by index. |
| [`cache_get_value_name`](#cache_get_value_name) | Value as text, column by name. |
| [`cache_get_value_name_int`](#cache_get_value_name_int) | Value as an integer, column by name. |
| [`cache_get_value_name_float`](#cache_get_value_name_float) | Value as a float, column by name. |
| [`cache_get_value_name_bool`](#cache_get_value_name_bool) | Value as a boolean, column by name. |
| [`cache_is_value_name_null`](#cache_is_value_name_null) | Whether a value is NULL, column by name. |
| [`cache_get_value`](#cache_get_value-macros) and the other macros | Pick the index or the name native by the type of the column argument. |
| [`cache_save`](#cache_save) | Keeps the active cache after its callback. |
| [`cache_delete`](#cache_delete) | Deletes a saved cache. |
| [`cache_set_active`](#cache_set_active) | Makes a saved cache the active cache. |
| [`cache_unset_active`](#cache_unset_active) | Leaves no cache active. |
| [`cache_is_any_active`](#cache_is_any_active) | Whether a cache is active. |
| [`cache_is_valid`](#cache_is_valid) | Whether a cache id is a saved cache. |
| [`cache_affected_rows`](#cache_affected_rows) | Rows changed by the query. |
| [`cache_insert_id`](#cache_insert_id) | `AUTO_INCREMENT` id created by the query. |
| [`cache_warning_count`](#cache_warning_count) | Warnings of the query. |
| [`cache_get_query_exec_time`](#cache_get_query_exec_time) | How long the query took. |
| [`cache_get_query_string`](#cache_get_query_string) | Text of the query. |
| [`orm_create`](#orm_create) | Creates an ORM instance for a table. |
| [`orm_destroy`](#orm_destroy) | Destroys an ORM instance. |
| [`orm_addvar_int`](#orm_addvar_int) | Links an integer variable to a column. |
| [`orm_addvar_float`](#orm_addvar_float) | Links a float variable to a column. |
| [`orm_addvar_string`](#orm_addvar_string) | Links a string variable to a column. |
| [`orm_setkey`](#orm_setkey) | Chooses the column of the `WHERE` clause. |
| [`orm_setnull`](#orm_setnull) | Chooses the value that stands for NULL in a column. |
| [`orm_delvar`](#orm_delvar) | Removes a linked variable. |
| [`orm_clear_vars`](#orm_clear_vars) | Resets every linked variable. |
| [`orm_select`](#orm_select) / [`orm_load`](#orm_load) | Reads a row into the variables. |
| [`orm_update`](#orm_update) | Writes the variables to their row. |
| [`orm_update_columns`](#orm_update_columns) | Writes only some of the variables to their row. |
| [`orm_insert`](#orm_insert) | Inserts the variables as a new row. |
| [`orm_delete`](#orm_delete) | Deletes the row of the key. |
| [`orm_save`](#orm_save) | Inserts or updates, depending on the key. |
| [`orm_errno`](#orm_errno) | Result of the last ORM read. |
| [`orm_apply_cache`](#orm_apply_cache) | Copies a row of the active cache into the variables. |
| [`OnQueryError`](#onqueryerror) | Callback for failed queries. |
| [`OnMySQLConnectionChange`](#onmysqlconnectionchange) | Callback for a database that went away or came back. |

---

## 1. Constants and Enums

| Name | Values |
| :--- | :--- |
| Version | `MYSQL_PLUS_VERSION_MAJOR` `1`, `MYSQL_PLUS_VERSION_MINOR` `2`, `MYSQL_PLUS_VERSION_PATCH` `1`, `MYSQL_PLUS_VERSION_STRING` `"1.2.1"` |
| Handles | `MYSQL_DEFAULT_HANDLE` = `MySQL:1`, `MYSQL_INVALID_HANDLE` = `MySQL:0`, `MYSQL_INVALID_CACHE` = `Cache:0`, `MYSQL_ACTIVE_CACHE` = `Cache:-1`, `MYSQL_INVALID_ORM` = `ORM:0`, `MYSQL_INVALID_STMT` = `MySQLStmt:0`, `MYSQL_INVALID_TRANSACTION` = `MySQLTransaction:0` |
| Error codes | `ER_DBACCESS_DENIED_ERROR` `1044`, `ER_ACCESS_DENIED_ERROR` `1045`, `ER_UNKNOWN_TABLE` `1109`, `ER_SYNTAX_ERROR` `1149`, `CR_SERVER_GONE_ERROR` `2006`, `CR_SERVER_LOST` `2013`, `CR_COMMAND_OUT_OF_SYNC` `2014`, `CR_SERVER_LOST_EXTENDED` `2055` |
| `E_LOGLEVEL` | `NONE` `0`, `DEBUG` `1`, `INFO` `2`, `WARNING` `4`, `ERROR` `8`, `ALL` `15` |
| `E_ORM_ERROR` | `ERROR_INVALID` `0`, `ERROR_OK` `1`, `ERROR_NO_DATA` `2` |
| `E_MYSQL_GLOBAL_OPTION` | `DUPLICATE_CONNECTIONS`, `DUPLICATE_CONNECTION_WARNING`, `SLOW_QUERY_MS`, `SYNC_QUERY_TIMEOUT_MS`, `SYNC_QUERY_ERROR_CALLBACK` |
| `E_MYSQL_OPTION` | `AUTO_RECONNECT`, `MULTI_STATEMENTS`, `POOL_SIZE`, `SERVER_PORT`, `SSL_ENABLE`, `SSL_KEY_FILE`, `SSL_CERT_FILE`, `SSL_CA_FILE`, `SSL_CA_PATH`, `SSL_CIPHER` |
| `E_MYSQL_STATISTIC` | `MYSQL_STAT_QUERIES`, `MYSQL_STAT_ERRORS`, `MYSQL_STAT_AVERAGE_US`, `MYSQL_STAT_MAX_US`, `MYSQL_STAT_RECONNECTS`, `MYSQL_STAT_SERVER_WAIT_MS` |
| `E_MYSQL_EXECTIME_UNIT` | `MILLISECONDS`, `MICROSECONDS` |
| `E_MYSQL_FIELD_TYPE` | `MYSQL_TYPE_INVALID` `-1`, `MYSQL_TYPE_DECIMAL` `0` up to `MYSQL_TYPE_TIME2` `19`, then `MYSQL_TYPE_JSON` `245` up to `MYSQL_TYPE_GEOMETRY` `255` (full list in the include) |

Handle, cache, option, ORM, statement and transaction ids start at `1`; a new object gets the lowest free id.

```pawn
#include <a_samp> // or <open.mp>
#include <a_mysql>

new MySQL:g_Db = MYSQL_INVALID_HANDLE;
new Cache:g_Saved = MYSQL_INVALID_CACHE;
new ORM:g_Orm = MYSQL_INVALID_ORM;

main()
{
    printf("SA-MP-MySQL-Plus %s (%d.%d.%d)", MYSQL_PLUS_VERSION_STRING, MYSQL_PLUS_VERSION_MAJOR, MYSQL_PLUS_VERSION_MINOR, MYSQL_PLUS_VERSION_PATCH);
    printf("handle %d, cache %d, orm %d", _:g_Db, _:g_Saved, _:g_Orm);
}
```

---

## 2. Connections and Options

### `mysql_log`
```pawn
native mysql_log(E_LOGLEVEL:loglevel = ERROR | WARNING);
```
| Parameter | Description |
| :--- | :--- |
| `loglevel` | Levels to write, combined with `\|`: `NONE`, `DEBUG`, `INFO`, `WARNING`, `ERROR` or `ALL`. |

* **Returns:** `1`.
* **Behavior:** sets which levels are written to the log. Levels are combined with `|`. The default is `ERROR | WARNING`.
* **Tip:** `ALL` writes a line for every native call and query; use it while you look for a problem, not on a busy server.
* **See also:** [`mysql_connect`](#mysql_connect), [Getting Started: Logs](getting-started.md#7-logs).
```pawn
mysql_log(ALL); // DEBUG, INFO, WARNING and ERROR
mysql_log(ERROR | WARNING); // back to the default
```

### `mysql_init_options`
```pawn
native MySQLOpt:mysql_init_options();
```
* **Returns:** the id of a new option set with the default values listed in [Getting Started](getting-started.md#5-connection-options).
* **Memory:** an option set stays in memory until `mysql_destroy_options` or until the plugin unloads (R41-4 has no native that destroys one). When 1000 option sets created by scripts exist at the same time, the plugin logs one WARNING `scripts have created 1000 option sets, and each one stays in memory until mysql_destroy_options; create the options once and reuse the id, or destroy them after mysql_connect`.
* **See also:** [`mysql_set_option`](#mysql_set_option), [`mysql_destroy_options`](#mysql_destroy_options), [`mysql_connect`](#mysql_connect).
```pawn
new MySQLOpt:options = mysql_init_options();
mysql_set_option(options, POOL_SIZE, 4);
new MySQL:db = mysql_connect("127.0.0.1", "samp", "secret", "samp_db", options);
```

### `mysql_set_option`
```pawn
native mysql_set_option(MySQLOpt:option_id, E_MYSQL_OPTION:type, ...);
```
| Parameter | Description |
| :--- | :--- |
| `option_id` | Option set from `mysql_init_options`, or `MySQLOpt:0` for the defaults used when `mysql_connect` gets no option set. |
| `type` | The option to change, from `E_MYSQL_OPTION`. |
| `...` | The new value: one boolean, integer or string, depending on `type`. |

* **Returns:** `1` on success, `0` on error.
* **Values:** `AUTO_RECONNECT`, `MULTI_STATEMENTS` and `SSL_ENABLE` take `true`/`false`. `POOL_SIZE` takes `0` to `32`. `SERVER_PORT` takes `0` to `65535` (`0` means `3306`). `SSL_KEY_FILE`, `SSL_CERT_FILE`, `SSL_CA_FILE`, `SSL_CA_PATH` and `SSL_CIPHER` take a string.
* **Errors (ERROR log, returns `0`):** `invalid option id '<id>'`, `no value specified`, `invalid pool size '<n>'`, `invalid MySQL server port '<n>'`, `unknown option type '<n>'`.
* **Behavior:** a handle reads its option set when `mysql_connect` is called; changing the set later does not change handles that are already open.
* **See also:** [`mysql_init_options`](#mysql_init_options), [Getting Started: Connection Options](getting-started.md#5-connection-options), [TLS](tls.md).
```pawn
mysql_set_option(opt, POOL_SIZE, 4);
mysql_set_option(opt, SSL_CA_FILE, "tls_certs/ca.pem");
```

### `mysql_destroy_options`
```pawn
native mysql_destroy_options(MySQLOpt:option_id);
```
| Parameter | Description |
| :--- | :--- |
| `option_id` | Option set from `mysql_init_options`. |

* **Returns:** `1` on success, `0` for an invalid id and for the default set `0` (ERROR `invalid option id '<id>'`).
* **Behavior:** handles opened with the option set keep their options.
* **See also:** [`mysql_init_options`](#mysql_init_options).
```pawn
new MySQLOpt:options = mysql_init_options();
mysql_set_option(options, POOL_SIZE, 4);
g_Db = mysql_connect("127.0.0.1", "samp", "secret", "samp_db", options);
mysql_destroy_options(options);
```

### `mysql_global_options`
```pawn
native mysql_global_options(E_MYSQL_GLOBAL_OPTION:type, value);
```
| Parameter | Description |
| :--- | :--- |
| `type` | `DUPLICATE_CONNECTIONS`, `DUPLICATE_CONNECTION_WARNING`, `SLOW_QUERY_MS`, `SYNC_QUERY_TIMEOUT_MS` or `SYNC_QUERY_ERROR_CALLBACK`. |
| `value` | `true` or `false`; a time in milliseconds for `SLOW_QUERY_MS` and `SYNC_QUERY_TIMEOUT_MS`. |

* **Returns:** `1` on success, `0` for an unknown option (ERROR `unknown option type '<n>'`).
* **Options:** `DUPLICATE_CONNECTIONS` (default `false`): when `false`, `mysql_connect` with the host, user, database and port of an open handle returns that handle instead of opening a new one. `DUPLICATE_CONNECTION_WARNING` (default `true`): logs the WARNING `duplicate connection detected: handle id <id> already exists with host = '...', username = '...' and database = '...'; mysql_connect returned that handle instead of opening another connection, so mysql_close on it closes it for every script that uses it (...)` when that happens.
* **`SLOW_QUERY_MS`** (default `0`, off; not in R41-4): a query that takes this many milliseconds or more logs the WARNING `slow query: <time> ms (limit <limit> ms): "<query>"` with the script file and line that sent it (compile the script with `-d3`). ` with the server waiting` follows the time when the query was synchronous, that is, when the players felt it. It applies to every query: `mysql_tquery`, `mysql_pquery`, `mysql_query`, statements, transactions, ORM and SQL files. The time goes from the start of the query to its last row, with the reconnect before it when there was one; the time waiting in the queue is not included.
* **`SYNC_QUERY_TIMEOUT_MS`** (default `0`, no limit; not in R41-4): the longest time that the server thread waits for a synchronous call: `mysql_query`, `mysql_stmt_query`, each statement of `mysql_query_file`, `mysql_set_charset` and `mysql_stat`. After that time the call fails with error `2013` (`no answer from the database in <ms> ms (SYNC_QUERY_TIMEOUT_MS); ...`) and the connection is closed; with `AUTO_RECONNECT` (the default), the next synchronous query opens it again. The database may still finish the query, so check before you send a change again. A reconnect or ping that the call needs first has its own limit, this time but not less than 1 nor more than 5 seconds, so after an outage one call can take longer. Background queries (`mysql_tquery`, `mysql_pquery`...) are not limited.
* **`SYNC_QUERY_ERROR_CALLBACK`** (default `false`; not in R41-4): when `true`, a synchronous query that fails calls [`OnQueryError`](#onqueryerror) too.
* **See also:** [`mysql_connect`](#mysql_connect), [`mysql_close`](#mysql_close).
```pawn
mysql_global_options(DUPLICATE_CONNECTIONS, true);
new MySQL:game = mysql_connect("127.0.0.1", "samp", "secret", "samp_db");
new MySQL:logs = mysql_connect("127.0.0.1", "samp", "secret", "samp_db"); // a second, separate handle

mysql_global_options(SLOW_QUERY_MS, 200); // log every query that takes 200 ms or more
mysql_global_options(SYNC_QUERY_TIMEOUT_MS, 3000); // mysql_query waits at most 3 seconds for the answer
```

### `mysql_connect`
```pawn
native MySQL:mysql_connect(const host[], const user[], const password[], const database[], MySQLOpt:option_id = MySQLOpt:0);
```
| Parameter | Description |
| :--- | :--- |
| `host` | Address of the database server, such as `127.0.0.1` or a host name. The port is set with `SERVER_PORT`. |
| `user` | Database user name. |
| `password` | Password of that user. An empty password is allowed. |
| `database` | Database to use. |
| `option_id` | Option set from `mysql_init_options`. Default: `MySQLOpt:0` (the default options). |

* **Returns:** the handle id. A handle is returned **even when the connection fails**; check `mysql_errno(handle)`, which is `0` when connected.
* **Returns `0`** (ERROR log): `invalid option id '<id>'`, `handle error: no hostname specified`, `handle error: no username specified`, `handle error: no database specified`.
* **Log:** an empty password logs the WARNING `no password specified; connecting without a password` and the connection is still attempted.
* **Behavior:** the first connection attempt waits up to 10 seconds. With `AUTO_RECONNECT` (default), a failed handle keeps trying in the background; see [Connection Behavior](connection-behavior.md).
* **See also:** [`mysql_connect_file`](#mysql_connect_file), [`mysql_errno`](#mysql_errno), [`mysql_close`](#mysql_close).
```pawn
new MySQL:db = mysql_connect("127.0.0.1", "samp", "secret", "samp_db");
if (mysql_errno(db) != 0) print("MySQL connection failed");
```

### `mysql_connect_file`
```pawn
native MySQL:mysql_connect_file(const file_name[] = "mysql.ini");
```
| Parameter | Description |
| :--- | :--- |
| `file_name` | Name of the file in the server root folder, without a path. Default: `"mysql.ini"`. |

* **Returns:** the handle id, with the same rules as `mysql_connect`.
* **Returns `0`** (ERROR log): a name with `/` or `\` (`file "<name>" not in SA-MP root folder`); a file that cannot be read or has a syntax error (`handle error: <reason> (line <n>)`); an unknown key (`handle error: unknown field in connection file (field: "<key>")`); a missing `hostname`, `username` or `database`.
* **Behavior:** the file is read from the server root folder (next to `server.cfg`). Keys and value rules are in [Getting Started](getting-started.md#6-the-mysqlini-file).
* **See also:** [`mysql_connect`](#mysql_connect).
```pawn
new MySQL:db = mysql_connect_file(); // reads mysql.ini
if (mysql_errno(db) != 0) printf("mysql.ini connection failed: %d", mysql_errno(db));
```

### `mysql_close`
```pawn
native mysql_close(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle to close. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** `1`, or `0` for an invalid handle (ERROR `invalid connection handle '<id>'`).
* **Behavior:** blocks until the queries already queued on the handle have run, for at most 10 seconds. Queries still queued after 10 seconds are dropped and logged: ERROR `forced close after 10s timeout aborted <n> pending queries`, followed by up to 20 `aborted query #<i>: "<query>"` lines. The handle id is then free for a new connection.
* **See also:** [`mysql_connect`](#mysql_connect), [`mysql_unprocessed_queries`](#mysql_unprocessed_queries).
```pawn
public OnGameModeExit() { mysql_close(g_Db); return 1; }
```

### `mysql_unprocessed_queries`
```pawn
native mysql_unprocessed_queries(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose waiting queries are counted. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** the number of background queries that have not finished: `mysql_tquery`, `mysql_pquery`, `mysql_stmt_tquery`, `mysql_stmt_pquery` and ORM queries count one each, SQL files and transactions count one per statement; `-1` for an invalid handle (ERROR `invalid connection handle '<id>'`).
* **See also:** [`mysql_close`](#mysql_close).
```pawn
printf("pending: %d", mysql_unprocessed_queries(g_Db));
```

### `mysql_is_connected`
```pawn
native bool:mysql_is_connected(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle to look at. |

* **Returns:** `true` while the `mysql_tquery` connection of the handle is open; `false` while it is not, and for an invalid handle (ERROR `invalid connection handle '<id>'`).
* **Behavior:** reads the last known state; it does not contact the database, so it costs nothing to call often.
* **See also:** [`OnMySQLConnectionChange`](#onmysqlconnectionchange).
```pawn
if (!mysql_is_connected(g_Db)) SendClientMessage(playerid, -1, "The database is offline. Try again in a moment.");
```

### `mysql_get_statistic`
```pawn
native mysql_get_statistic(E_MYSQL_STATISTIC:type, MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `type` | Number to read (table below). |
| `handle` | Handle whose connections are added up. |

| Type | Number, since the handle was opened |
| :--- | :--- |
| `MYSQL_STAT_QUERIES` | Queries sent to the database, including the failed ones and the `START TRANSACTION`, `COMMIT` and `ROLLBACK` of `mysql_transaction_commit`. |
| `MYSQL_STAT_ERRORS` | Queries that failed, including the ones that were not sent because the database was offline. |
| `MYSQL_STAT_AVERAGE_US` | Average time of a query, in microseconds, measured as in `SLOW_QUERY_MS`. |
| `MYSQL_STAT_MAX_US` | Time of the slowest query, in microseconds. |
| `MYSQL_STAT_RECONNECTS` | Times that a connection of the handle was opened again. |
| `MYSQL_STAT_SERVER_WAIT_MS` | Total time, in milliseconds, that the server stood still waiting for `mysql_query`, `mysql_stmt_query` and `mysql_query_file`. |

* **Returns:** the number; `-1` for an invalid handle or type (ERROR `invalid connection handle '<id>'`, `unknown statistic '<n>'`).
* **See also:** [`mysql_unprocessed_queries`](#mysql_unprocessed_queries), [`mysql_global_options`](#mysql_global_options) (`SLOW_QUERY_MS`).
```pawn
printf("%d queries, %d errors, average %d us", mysql_get_statistic(MYSQL_STAT_QUERIES, g_Db), mysql_get_statistic(MYSQL_STAT_ERRORS, g_Db), mysql_get_statistic(MYSQL_STAT_AVERAGE_US, g_Db));
printf("the server waited %d ms for the database", mysql_get_statistic(MYSQL_STAT_SERVER_WAIT_MS, g_Db));
```

### `mysql_errno`
```pawn
native mysql_errno(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose last error code is read. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** the error code of the main connection of the handle (`0` = no error): its last connection attempt or synchronous call (`mysql_query`, `mysql_stmt_query`, `mysql_query_file`, `mysql_set_charset`, `mysql_stat`). It is `0` again after the next successful connection or query. `-1` for an invalid handle (ERROR log).
* **Behavior:** errors of background queries (`mysql_tquery`, `mysql_pquery`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_transaction_commit`, `mysql_tquery_file` and ORM) go to `OnQueryError`, not here.
* **See also:** [`mysql_error`](#mysql_error), [`OnQueryError`](#onqueryerror), [Troubleshooting](troubleshooting.md).
```pawn
if (mysql_errno(g_Db) == 1045) print("wrong user or password");
```

### `mysql_error`
```pawn
native mysql_error(destination[], max_len = sizeof(destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Array that receives the error text. |
| `max_len` | Size of the `mysql_error` destination. Default: `sizeof(destination)`. |
| `handle` | Handle whose last error text is read. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** `1` and writes the text of the last error (empty when there is none); `0` for an invalid handle or an invalid destination (`invalid destination array or size (<n>)`).
* **See also:** [`mysql_errno`](#mysql_errno), [`OnQueryError`](#onqueryerror).
```pawn
new err[128];
mysql_error(err, sizeof(err), g_Db);
printf("MySQL error %d: %s", mysql_errno(g_Db), err);
```

---

## 3. Queries

| Native | Runs | Order | Result |
| :--- | :--- | :--- | :--- |
| `mysql_tquery` | in a background thread of the handle | queries and callbacks in the order they were sent | active cache inside the callback |
| `mysql_pquery` | in one of the `POOL_SIZE` pool connections | no order between queries | active cache inside the callback |
| `mysql_query` | in the server thread (the server waits) | immediate | returns a cache id |
| `mysql_tquery_file` | like `mysql_tquery`, one statement at a time | in order | one callback at the end of the file |
| `mysql_query_file` | like `mysql_query`, one statement at a time | immediate | returns a cache id when `use_cache` is `true` |

A failed asynchronous query logs ERROR `error #<code> while executing query "<query>": <message>` and calls [`OnQueryError`](#onqueryerror); its callback is not called. With `MULTI_STATEMENTS`, when a statement after the first fails, `OnQueryError` is called and then the callback runs with the results that arrived.

The background natives take the same last three parameters:

| Parameter | Description |
| :--- | :--- |
| `callback` | Name of a `public` function to call with the result. Default: `""` (no callback). |
| `format` | One letter per value passed to the callback (see [Callback format specifiers](#callback-format-specifiers)). Default: `""`. |
| `{MySQL, Float, _}:...` | The values passed to the callback. |

### `mysql_tquery`
```pawn
native mysql_tquery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the query of `mysql_tquery`. |
| `query` | The SQL text. Build it with `mysql_format` when it contains values. |

* **Returns:** `1` when the query was queued, `0` otherwise.
* **Returns `0`** (ERROR log, query not sent): `invalid connection handle '<id>'`; `callback error: <reason>` (see [Callbacks](#9-callbacks)); `failed to queue query` (65536 queries already waiting on that connection).
* **Behavior:** the callback runs in the server thread with the result as the active cache. After the callback returns, the cache is deleted.
* **Use it for:** most queries, and always when one query depends on the one before. For a transaction, use [`mysql_transaction_create`](#mysql_transaction_create).
* **See also:** [`mysql_pquery`](#mysql_pquery), [`mysql_format`](#mysql_format), [`cache_save`](#cache_save), [`OnQueryError`](#onqueryerror).
```pawn
forward OnPlayerLoaded(playerid);
public OnPlayerLoaded(playerid)
{
    if (cache_num_rows() == 0) return SendClientMessage(playerid, -1, "No account found.");

    new score;
    cache_get_value_name_int(0, "score", score);
    SetPlayerScore(playerid, score);
    return 1;
}

LoadPlayer(playerid)
{
    new query[128];
    mysql_format(g_Db, query, sizeof(query), "SELECT score FROM players WHERE id = %d", g_PlayerDbId[playerid]);
    mysql_tquery(g_Db, query, "OnPlayerLoaded", "d", playerid);
}
```

### `mysql_pquery`
```pawn
native mysql_pquery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose pool runs the query. |
| `query` | The SQL text that `mysql_pquery` sends. |

* **Returns and errors:** as `mysql_tquery`.
* **Behavior:** runs on the connected pool connection with the fewest waiting queries (on any pool connection when none is connected). With `POOL_SIZE` `0` the query runs on the `mysql_tquery` thread. Use it for independent queries (for example loading many players); do not use it when one query depends on another.
* **See also:** [`mysql_tquery`](#mysql_tquery), [`mysql_set_option`](#mysql_set_option) (`POOL_SIZE`).
```pawn
forward OnHousesLoaded();
public OnHousesLoaded()
{
    printf("%d houses loaded", cache_num_rows());
    return 1;
}

forward OnVehiclesLoaded();
public OnVehiclesLoaded()
{
    printf("%d vehicles loaded", cache_num_rows());
    return 1;
}

LoadWorld()
{
    // Two independent tables: they load at the same time on two pool connections.
    mysql_pquery(g_Db, "SELECT * FROM houses", "OnHousesLoaded");
    mysql_pquery(g_Db, "SELECT * FROM vehicles", "OnVehiclesLoaded");
}
```

### `mysql_query`
```pawn
native Cache:mysql_query(MySQL:handle, const query[], bool:use_cache = true);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the query of `mysql_query`. |
| `query` | The SQL text that `mysql_query` sends. |
| `use_cache` | `true` to get the result as a cache. Default: `true`. |

* **Returns:** with `use_cache = true`, a cache id that is already active; delete it with `cache_delete` when done. With `use_cache = false`, `0` (also on success, as in R41-4).
* **On error:** logs ERROR `error #<code> while executing query "<query>": <message>` and returns `0`; with `use_cache = true` there is no active cache after it. `OnQueryError` is called only with the global option `SYNC_QUERY_ERROR_CALLBACK`; read `mysql_errno`. With `MULTI_STATEMENTS`, an error after the first statement returns the cache with the results that arrived.
* **Behavior:** the server thread waits for the answer. Avoid it in gameplay code. The global option `SYNC_QUERY_TIMEOUT_MS` limits the wait.
* **See also:** [`mysql_global_options`](#mysql_global_options), [`mysql_tquery`](#mysql_tquery), [`cache_delete`](#cache_delete), [`mysql_errno`](#mysql_errno).
```pawn
new Cache:c = mysql_query(g_Db, "SELECT COUNT(*) FROM players");
new total;
cache_get_value_index_int(0, 0, total);
cache_delete(c);
printf("%d players", total);
```

### `mysql_tquery_file`
```pawn
native mysql_tquery_file(MySQL:handle, const file_path[], const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the statements of `mysql_tquery_file`. |
| `file_path` | Path of the file inside `scriptfiles/`, such as `"sql/schema.sql"`. |

* **Returns:** `1` when queued; `0` for an invalid handle, a path with `..` (`invalid file path '<path>'`), a file that cannot be opened (`can't open file 'scriptfiles/<path>'`), a callback error or a full queue.
* **Behavior:** reads `scriptfiles/<file_path>`, splits it into statements (`DELIMITER` lines are handled; the last statement may end without `;`) and runs them in order. A failed statement calls `OnQueryError` and the next statement still runs. The callback is called once at the end, with one result per statement that ran without error (`cache_get_result_count`, `cache_set_result`); a statement such as `INSERT` gives a result with no rows.
* **See also:** [`mysql_query_file`](#mysql_query_file), [`cache_set_result`](#cache_set_result).
```pawn
forward OnSchemaReady();
public OnSchemaReady()
{
    printf("schema.sql: %d statements ran", cache_num_results());
    return 1;
}

CreateSchema()
{
    mysql_tquery_file(g_Db, "schema.sql", "OnSchemaReady");
}
```

### `mysql_query_file`
```pawn
native Cache:mysql_query_file(MySQL:handle, const file_path[], bool:use_cache = false);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the statements of `mysql_query_file`. |
| `file_path` | Path of the file inside `scriptfiles/`. |
| `use_cache` | `true` to get the results as a cache. Default: `false`. |

* **Returns:** with `use_cache = true`, a cache id holding one result per statement; otherwise `0`.
* **On error:** stops at the first failed statement, logs `failed to execute query '<statement>'` and returns `0`; with `use_cache = true` there is no active cache after it. Path errors are as in `mysql_tquery_file`.
* **See also:** [`mysql_tquery_file`](#mysql_tquery_file), [`mysql_errno`](#mysql_errno).
```pawn
mysql_query_file(g_Db, "seed.sql");
if (mysql_errno(g_Db) != 0) print("seed.sql failed");
```

---

## 4. Statements with Parameters

A statement is a query with a `?` in place of each value. The plugin writes the values into the query text: it escapes and quotes the strings, so there is no buffer to size, no `%e` to remember and no quotes to write. A `?` inside quotes, backticks or a comment is normal text. Table and column names cannot be parameters.

Create each statement once (for example in `OnGameModeInit`) and bind it again for every use. The database receives a normal query; the statement is not prepared on the server side. Statements and transactions are destroyed when the script that created them unloads. They belong to one handle: after `mysql_close`, create them again for the new handle.

### `mysql_stmt_create`
```pawn
native MySQLStmt:mysql_stmt_create(MySQL:handle, const query[]);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the statement. |
| `query` | The SQL text with a `?` for each value. |

* **Returns:** the statement id; `MYSQL_INVALID_STMT` on error (`invalid connection handle '<id>'`, `empty query`).
* **Behavior:** quotes are read with the `sql_mode` that the handle has at that moment: with `NO_BACKSLASH_ESCAPES`, a `\` inside quotes is a normal character.
* **See also:** [`mysql_stmt_create_file`](#mysql_stmt_create_file), [`mysql_stmt_bind`](#mysql_stmt_bind), [`mysql_stmt_destroy`](#mysql_stmt_destroy).
```pawn
new MySQLStmt:g_SaveStmt = MYSQL_INVALID_STMT;

CreateStatements()
{
    g_SaveStmt = mysql_stmt_create(g_Db, "UPDATE players SET money = ?, pos_x = ?, name = ? WHERE id = ?");
}
```

### `mysql_stmt_create_file`
```pawn
native MySQLStmt:mysql_stmt_create_file(MySQL:handle, const file_path[]);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the statement read from the file. |
| `file_path` | Path inside `scriptfiles/` of a file with one query, such as `"sql/find_players.sql"`. |

* **Returns:** the statement id; `MYSQL_INVALID_STMT` for an invalid handle, a path with `..` (`invalid file path '<path>'`), a file that cannot be opened (`can't open file 'scriptfiles/<path>'`) or a file that does not have exactly one query (`the file 'scriptfiles/<path>' has <n> queries, but a statement is one query`).
* **Behavior:** the same as `mysql_stmt_create` with the text of the file. Comments are left out, so a `?` in a comment is not a parameter; the `;` at the end is optional. The file is read once: create the statement when the gamemode starts and use it as many times as you want.
* **See also:** [`mysql_stmt_create`](#mysql_stmt_create), [`mysql_query_file`](#mysql_query_file).
```sql
-- scriptfiles/sql/find_players.sql: lowest score, number of rows
SELECT id, name, score
FROM players
WHERE score >= ?
ORDER BY score DESC
LIMIT ?;
```
```pawn
new MySQLStmt:stmt = mysql_stmt_create_file(g_Db, "sql/find_players.sql");
mysql_stmt_bind(stmt, "dd", 50, 10);
mysql_stmt_tquery(stmt, "OnPlayersFound");
```

### `mysql_stmt_destroy`
```pawn
native mysql_stmt_destroy(MySQLStmt:stmt_id);
```
| Parameter | Description |
| :--- | :--- |
| `stmt_id` | Statement to destroy. |

* **Returns:** `1` on success, `0` for an invalid id (ERROR `invalid statement id '<id>'`).
* **Behavior:** queries of the statement that were already sent still run.
* **See also:** [`mysql_stmt_create`](#mysql_stmt_create).
```pawn
new MySQLStmt:stmt = mysql_stmt_create(g_Db, "DELETE FROM logs WHERE day < ?");
mysql_stmt_bind(stmt, "d", 100);
mysql_stmt_tquery(stmt);
mysql_stmt_destroy(stmt);
```

### `mysql_stmt_bind`
```pawn
native mysql_stmt_bind(MySQLStmt:stmt_id, const types[] = "", {Float, bool, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `stmt_id` | Statement that receives the values. |
| `types` | One letter per `?`, in order (table below). |
| `{Float, bool, _}:...` | The values, in the same order. |

| Type | Value |
| :--- | :--- |
| `d`, `i` | integer |
| `u` | integer as unsigned |
| `f` | float, written with every digit needed to read the same float back |
| `b` | boolean, written as `1` or `0` |
| `s` | string, escaped with the handle charset and written between quotes |
| `n` | `NULL`; takes no value from the list |

* **Returns:** `1` on success, `0` on error.
* **Errors:** `the statement has <n> parameters, but <m> types were given`, `parameter <i>: no value given`, `parameter <i>: invalid type '<c>'`, `parameter <i>: the float value is not a finite number`, `<n> values were given, but the types use <m>`, `invalid statement id '<id>'`, `the connection handle '<id>' was closed`. After an error the statement has no values, so it cannot run with the old ones.
* **Behavior:** all values are copied at once and stay until the next `mysql_stmt_bind`. A query that was already sent keeps the values it was sent with. Strings are escaped by this call, so call `mysql_set_charset` before it.
* **See also:** [`mysql_stmt_tquery`](#mysql_stmt_tquery), [`mysql_stmt_query`](#mysql_stmt_query).
```pawn
new MySQLStmt:stmt = mysql_stmt_create(g_Db, "INSERT INTO players (name, money, pos_x, clan) VALUES (?, ?, ?, ?)");
mysql_stmt_bind(stmt, "sdfn", name, money, x); // clan is NULL
mysql_stmt_tquery(stmt);
```

### `mysql_stmt_tquery`
```pawn
native mysql_stmt_tquery(MySQLStmt:stmt_id, const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `stmt_id` | Statement to run with its current values. |
| `callback`, `format`, `...` | As in [`mysql_tquery`](#mysql_tquery). |

* **Returns:** `1` when the query was queued, `0` otherwise: the errors of `mysql_tquery`, `invalid statement id '<id>'`, `the connection handle '<id>' was closed` or `the statement has <n> parameters without a value; call mysql_stmt_bind first`.
* **Behavior:** same queue, order, callback and `OnQueryError` as `mysql_tquery`.
* **See also:** [`mysql_stmt_pquery`](#mysql_stmt_pquery), [`mysql_stmt_query`](#mysql_stmt_query).
```pawn
new MySQLStmt:g_LoginStmt = MYSQL_INVALID_STMT;

forward OnLogin(playerid);
public OnLogin(playerid)
{
    if (cache_get_rows() == 0) return SendClientMessage(playerid, -1, "No account found.");
    SetPlayerScore(playerid, cache_get_int(0, "score"));
    return 1;
}

Login(playerid)
{
    if (g_LoginStmt == MYSQL_INVALID_STMT)
    {
        g_LoginStmt = mysql_stmt_create(g_Db, "SELECT score FROM players WHERE name = ? LIMIT 1");
    }
    mysql_stmt_bind(g_LoginStmt, "s", name);
    mysql_stmt_tquery(g_LoginStmt, "OnLogin", "d", playerid);
}
```

### `mysql_stmt_pquery`
```pawn
native mysql_stmt_pquery(MySQLStmt:stmt_id, const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `stmt_id` | Statement to run on a pool connection. |
| `callback`, `format`, `...` | As in [`mysql_pquery`](#mysql_pquery). |

* **Returns and errors:** as `mysql_stmt_tquery`.
* **Behavior:** as `mysql_pquery`: parallel, without order between queries.
* **See also:** [`mysql_stmt_tquery`](#mysql_stmt_tquery).
```pawn
new MySQLStmt:stmt = mysql_stmt_create(g_Db, "INSERT INTO logs (day, text) VALUES (?, ?)");
mysql_stmt_bind(stmt, "ds", 120, "server started");
mysql_stmt_pquery(stmt);
```

### `mysql_stmt_query`
```pawn
native Cache:mysql_stmt_query(MySQLStmt:stmt_id, bool:use_cache = true);
```
| Parameter | Description |
| :--- | :--- |
| `stmt_id` | Statement to run while the server waits. |
| `use_cache` | As in [`mysql_query`](#mysql_query). |

* **Returns:** as `mysql_query`: the cache id, or `0` on error and with `use_cache` `false`. Delete the cache with `cache_delete`.
* **See also:** [`mysql_query`](#mysql_query), [`mysql_stmt_tquery`](#mysql_stmt_tquery).
```pawn
new MySQLStmt:stmt = mysql_stmt_create(g_Db, "SELECT COUNT(*) AS total FROM players WHERE money > ?");
mysql_stmt_bind(stmt, "d", money);
new Cache:result = mysql_stmt_query(stmt);
printf("%d players", cache_get_int(0, "total"));
cache_delete(result);
```

---

## 5. Transactions

A transaction saves all its queries or none of them. The plugin sends `START TRANSACTION`, the queries in the order they were added and `COMMIT` on the `mysql_tquery` connection, with no other query in between.

* When a query fails, the rest is not sent and `ROLLBACK` undoes the ones before it.
* When the database stops the transaction because of a deadlock (`1213`) or because another connection changed a row that it had read (`1020`, MariaDB), or the connection is lost before `COMMIT`, everything was undone, so the plugin runs the whole transaction again, up to 3 times in total. A transaction that needed more than one try was saved and lost nothing, so the line `transaction saved on attempt <n> (...)` is INFO (shown only with `mysql_log(INFO)`).
* When the connection is lost during `COMMIT`, the plugin cannot know whether the data was saved. It does not repeat the transaction, logs ERROR `the connection was lost during COMMIT: the database may or may not have saved the transaction` and reports a failure.
* Only tables with transactions (InnoDB) can be undone; a MyISAM table keeps the changes, and a repeated transaction makes them again.
* Queries that end a transaction in the database cannot be part of one: `CREATE`, `ALTER`, `DROP`, `TRUNCATE`, `RENAME`, `BEGIN`, `START TRANSACTION`, `COMMIT`, `ROLLBACK`, `LOCK TABLES`, `GRANT`, `SET autocommit` and the like. `mysql_transaction_add` and `mysql_transaction_add_stmt` refuse them and return `0`. `SAVEPOINT` and `ROLLBACK TO` work.
* A `CALL`, a temporary table or several queries in one text may save data by themselves, so a transaction with one of them is not repeated. When such a query ends the transaction, the plugin stops and reports error `2000`: that query and the ones before it are already saved.
* An `UPDATE` that finds no row is not an error. To refuse a purchase without money, check the balance first or make the column `UNSIGNED`: the query that would make it negative then fails and everything is undone.
* A transaction opened by the script with `mysql_tquery` and still open on the same handle is saved by the new `START TRANSACTION`; the plugin logs WARNING `a transaction opened with mysql_tquery was still open on this connection; START TRANSACTION saves it before the new one begins`.

### `mysql_transaction_create`
```pawn
native MySQLTransaction:mysql_transaction_create(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the transaction. |

* **Returns:** the transaction id; `MYSQL_INVALID_TRANSACTION` for an invalid handle.
* **Behavior:** nothing is sent to the database until `mysql_transaction_commit`.
* **See also:** [`mysql_transaction_add`](#mysql_transaction_add), [`mysql_transaction_commit`](#mysql_transaction_commit).
```pawn
new MySQLTransaction:transfer = mysql_transaction_create(g_Db);
mysql_transaction_add(transfer, "UPDATE players SET money = money - 100 WHERE id = 1");
mysql_transaction_add(transfer, "UPDATE players SET money = money + 100 WHERE id = 2");
mysql_transaction_commit(transfer);
```

### `mysql_transaction_add`
```pawn
native mysql_transaction_add(MySQLTransaction:transaction_id, const query[]);
```
| Parameter | Description |
| :--- | :--- |
| `transaction_id` | Transaction that receives the query. |
| `query` | The SQL text. Build it with `mysql_format` when it contains values. |

* **Returns:** `1` on success, `0` on error (`invalid transaction id '<id>'`, `empty query`, `'<word>' ends a transaction, so it can't be part of one; send it with mysql_tquery`).
* **See also:** [`mysql_transaction_add_stmt`](#mysql_transaction_add_stmt).
```pawn
new MySQLTransaction:shop = mysql_transaction_create(g_Db);
mysql_format(g_Db, q, sizeof(q), "UPDATE players SET money = money - %d WHERE name = '%e'", money, name);
mysql_transaction_add(shop, q);
mysql_transaction_commit(shop);
```

### `mysql_transaction_add_stmt`
```pawn
native mysql_transaction_add_stmt(MySQLTransaction:transaction_id, MySQLStmt:stmt_id);
```
| Parameter | Description |
| :--- | :--- |
| `transaction_id` | Transaction that receives the statement. |
| `stmt_id` | Statement to add with its current values. |

* **Returns:** `1` on success, `0` on error: an invalid id, a statement without values, a query that ends a transaction, or `the statement and the transaction belong to different connection handles`.
* **Behavior:** the values are copied, so the same statement can be bound again and added more than once.
* **See also:** [`mysql_stmt_bind`](#mysql_stmt_bind), [`mysql_transaction_commit`](#mysql_transaction_commit).
```pawn
new MySQLStmt:pay = mysql_stmt_create(g_Db, "UPDATE players SET money = money + ? WHERE id = ?");
new MySQLTransaction:transfer = mysql_transaction_create(g_Db);
mysql_stmt_bind(pay, "dd", -money, 1);
mysql_transaction_add_stmt(transfer, pay);
mysql_stmt_bind(pay, "dd", money, 2);
mysql_transaction_add_stmt(transfer, pay);
mysql_transaction_commit(transfer);
```

### `mysql_transaction_commit`
```pawn
native mysql_transaction_commit(MySQLTransaction:transaction_id, const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `transaction_id` | Transaction to run. The id is gone after a successful call. |
| `callback` | `public` function called when the transaction ends. Its first parameter is `bool:success`. |
| `format`, `...` | The other callback parameters, as in [`mysql_tquery`](#mysql_tquery). |

* **Returns:** `1` when the transaction was queued; `0` on error (`the transaction has no queries`, `invalid transaction id '<id>'`, `the connection handle '<id>' was closed` or the errors of `mysql_tquery`). After an error the transaction still exists.
* **Callback:** unlike the other queries, it is called in both cases. With `success` `true`, the active cache has one result per query (`cache_set_result`). With `success` `false`, `OnQueryError` is called first with the query that failed, and there is no active cache.
* **See also:** [`mysql_transaction_create`](#mysql_transaction_create), [`cache_set_result`](#cache_set_result), [`OnQueryError`](#onqueryerror).
```pawn
forward OnCarBought(bool:success, playerid);
public OnCarBought(bool:success, playerid)
{
    if (!success) return SendClientMessage(playerid, -1, "The purchase failed. Nothing was charged.");

    cache_set_result(1); // the INSERT
    printf("player %d bought car %d", playerid, cache_insert_id());
    return 1;
}

BuyCar(playerid, price)
{
    new MySQLTransaction:buy = mysql_transaction_create(g_Db);
    mysql_format(g_Db, q, sizeof(q), "UPDATE players SET money = money - %d WHERE id = %d", price, g_PlayerDbId[playerid]);
    mysql_transaction_add(buy, q);
    mysql_format(g_Db, q, sizeof(q), "INSERT INTO cars (owner) VALUES (%d)", g_PlayerDbId[playerid]);
    mysql_transaction_add(buy, q);
    mysql_transaction_commit(buy, "OnCarBought", "d", playerid);
}
```

### `mysql_transaction_destroy`
```pawn
native mysql_transaction_destroy(MySQLTransaction:transaction_id);
```
| Parameter | Description |
| :--- | :--- |
| `transaction_id` | Transaction to give up before `mysql_transaction_commit`. |

* **Returns:** `1` on success, `0` for an invalid id (ERROR `invalid transaction id '<id>'`).
* **Behavior:** nothing was sent yet, so there is nothing to undo in the database.
* **See also:** [`mysql_transaction_create`](#mysql_transaction_create).
```pawn
new MySQLTransaction:sale = mysql_transaction_create(g_Db);
mysql_transaction_add(sale, "DELETE FROM cars WHERE id = 5");
if (money < 100) mysql_transaction_destroy(sale);
else mysql_transaction_commit(sale);
```

---

## 6. Strings, Charset and Status

### `mysql_format`
```pawn
native mysql_format(MySQL:handle, output[], max_len, const format[], {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose charset `%e` uses. |
| `output` | Array that receives the text. |
| `max_len` | Size of `output`. |
| `format` | The text with specifiers (see [section 10](#10-mysql_format-specifiers)). |
| `{MySQL, Float, _}:...` | One value per specifier. |

* **Returns:** the length of the text written to `output`, or `0` on error.
* **On error** the destination is emptied and an ERROR is logged: `destination size '<n>' is too small`, `invalid format string or destination size (<n>)`, `trailing '%' in format string`, `invalid format specifier '%<c>'`, `invalid format specifier` (for `%*d`), `incomplete format specifier` (a `%` with a width but no letter at the end), `no value for specifier '%<c>' passed`, `format width exceeds maximum allowed`, `format precision exceeds maximum allowed`, `invalid connection handle '<id>'`.
* **Specifiers:** see [section 10](#10-mysql_format-specifiers). `%e` escapes with the charset of the handle.
* **Tip:** use `%e` for every string that comes from a player; `%s` puts the text in the query as it is.
* **See also:** [`mysql_escape_string`](#mysql_escape_string), [`mysql_tquery`](#mysql_tquery).
```pawn
new query[128];
mysql_format(g_Db, query, sizeof(query), "SELECT * FROM players WHERE name = '%e'", name);
mysql_tquery(g_Db, query, "OnPlayerLoaded", "d", playerid);
```

### `mysql_escape_string`
```pawn
native mysql_escape_string(const source[], destination[], max_len = sizeof(destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `source` | Text to escape. |
| `destination` | Array that receives the escaped text. It can be up to twice as long as `source`. |
| `max_len` | Size of the `mysql_escape_string` destination. Default: `sizeof(destination)`. |
| `handle` | Handle whose charset is used. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** the length of the escaped text, or `-1` on error.
* **Errors (ERROR log, `-1`):** `invalid connection handle '<id>'`, `invalid destination size (<n>)` (zero or negative `max_len`), `destination array too small (needs at least '<n>' cells; has only '<m>')`.
* **Behavior:** escapes with the charset of the connection. While the handle is disconnected it uses the charset given to `mysql_set_charset`, else the charset of its last connection, or `latin1` when it never connected.
* **See also:** [`mysql_format`](#mysql_format) (`%e` does the same inside a format).
```pawn
new safe[64];
mysql_escape_string(input, safe, sizeof(safe), g_Db);
format(q, sizeof(q), "SELECT id FROM players WHERE name = '%s'", safe);
```

### `mysql_set_charset`
```pawn
native mysql_set_charset(const charset[], MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `charset` | Character set name, such as `"utf8mb4"` or `"latin1"`. |
| `handle` | Handle to change. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** `1` when the connection accepted the charset; `0` for an invalid handle, an unknown charset or a disconnected handle.
* **Behavior:** while disconnected, the charset is stored, used by `mysql_escape_string`/`%e`, and applied when the connection comes back. Every connection of the handle gets it, also after a reconnect.
* **Default:** without `mysql_set_charset`, a new connection uses the `character_set_server` of the database on Windows and `latin1` on Linux.
* **See also:** [`mysql_get_charset`](#mysql_get_charset), [FAQ](faq.md).
```pawn
mysql_set_charset("utf8mb4", g_Db);
```

### `mysql_get_charset`
```pawn
native mysql_get_charset(destination[], max_len = sizeof(destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Array that receives the charset name. |
| `max_len` | Size of the `mysql_get_charset` destination. Default: `sizeof(destination)`. |
| `handle` | Handle to read. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** `1` and writes the charset name; `0` on error: `invalid destination size (<n>)`, `destination array too small (...)`, `can't retrieve character set`, invalid handle.
* **See also:** [`mysql_set_charset`](#mysql_set_charset).
```pawn
new cs[32];
mysql_get_charset(cs, sizeof(cs), g_Db);
printf("charset: %s", cs);
```

### `mysql_stat`
```pawn
native mysql_stat(destination[], max_len = sizeof(destination), MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Array that receives the status text (uptime, threads, questions, slow queries...). |
| `max_len` | Size of the `mysql_stat` destination. Default: `sizeof(destination)`. |
| `handle` | Handle to ask. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** `1` and writes the status text of the database server; `0` on error: `invalid destination size (<n>)`, `destination array too small (...)`, `can't retrieve status` (for example while disconnected), invalid handle.
* **Behavior:** the server waits for the status, as with `mysql_query`.
* **See also:** [`mysql_errno`](#mysql_errno), [`mysql_get_charset`](#mysql_get_charset).
```pawn
new st[256];
mysql_stat(st, sizeof(st), g_Db);
printf("database: %s", st);
```

---

## 7. Cache

A cache is the result of a query. Inside a `mysql_tquery`/`mysql_pquery` callback the result is the **active cache** and is deleted after the callback. `mysql_query` and `cache_save` give a **saved cache**, which lives until `cache_delete`.

When 1000 caches are saved at the same time, and again at each doubling, the plugin logs the WARNING `<n> caches are saved at the same time and use memory until cache_delete; <n> of the last <n> were created by the same script line`, with that script line (compile the script with `-d3`): a `cache_delete` is probably missing there.

Errors shared by the cache natives (ERROR log): `no active cache`, `active cache has no results` (the active cache holds no result), `invalid row ('<r>') or field ('<c>') index`, `invalid row index '<r>' (number of rows: '<n>')`, `field '<name>' not found`, `empty field name`.

Rows, columns and results are counted from `0`.

### `cache_get_rows`
```pawn
native cache_get_rows(Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `cache_id` | Saved cache to count. Default: the active cache. |

* **Returns:** the number of rows; `0` on error (`no active cache`, `invalid cache id '<id>'`, `no results in cache id '<id>'`).
* **Behavior:** `MYSQL_INVALID_CACHE` is an error, not the active cache, so a variable that holds no cache never reads the result of another query. The same applies to the other natives with a `cache_id`.
* **See also:** [`cache_get_row_count`](#cache_get_row_count), [`cache_get_int`](#cache_get_int).
```pawn
for (new i = 0, rows = cache_get_rows(); i < rows; i++)
{
    printf("house %d costs %d", cache_get_int(i, "id"), cache_get_int(i, "price"));
}
```

### `cache_get_row_count`
```pawn
native cache_get_row_count(&destination);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Variable that receives the number of rows. |

* **Returns:** `1`, or `0` on error. `cache_num_rows()` wraps it and returns the count (`0` on error).
* **See also:** [`cache_get_field_count`](#cache_get_field_count), [`cache_get_value_name`](#cache_get_value_name).
```pawn
new rows;
cache_get_row_count(rows);
for (new i = 0; i < cache_num_rows(); i++) {
    new id;
    cache_get_value_name_int(i, "id", id);
    printf("row %d of %d: id %d", i, rows, id);
}
```

### `cache_get_field_count`
```pawn
native cache_get_field_count(&destination);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Variable that receives the number of columns. |

* **Returns:** `1`, or `0` on error. `cache_num_fields()` wraps it and returns the count.
* **See also:** [`cache_get_field_name`](#cache_get_field_name), [`cache_get_field_type`](#cache_get_field_type).
```pawn
new fields;
cache_get_field_count(fields);
printf("%d columns (%d)", fields, cache_num_fields());
```

### `cache_get_result_count`
```pawn
native cache_get_result_count(&destination);
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Variable that receives the number of results. |

* **Returns:** `1`, or `0` on error. More than one result with `MULTI_STATEMENTS`, `mysql_tquery_file` or `mysql_query_file`. `cache_num_results()` wraps it.
* **See also:** [`cache_set_result`](#cache_set_result).
```pawn
new results;
cache_get_result_count(results);
printf("%d results (%d)", results, cache_num_results());
```

### `cache_set_result`
```pawn
native cache_set_result(result_index);
```
| Parameter | Description |
| :--- | :--- |
| `result_index` | Result to read, from `0` to `cache_num_results() - 1`. |

* **Returns:** `1`, or `0` for an index out of range. Selects which result the other natives read (starts at `0`).
* **See also:** [`cache_get_result_count`](#cache_get_result_count), [`mysql_tquery_file`](#mysql_tquery_file).
```pawn
forward OnStatsLoaded();
public OnStatsLoaded()
{
    // Query sent with MULTI_STATEMENTS: "SELECT COUNT(*) FROM players; SELECT COUNT(*) FROM houses"
    new players, houses;
    cache_set_result(0);
    cache_get_value_index_int(0, 0, players);
    cache_set_result(1);
    cache_get_value_index_int(0, 0, houses);
    printf("%d players, %d houses", players, houses);
    return 1;
}
```

### `cache_get_field_name`
```pawn
native cache_get_field_name(field_index, destination[], max_len = sizeof(destination));
```
| Parameter | Description |
| :--- | :--- |
| `field_index` | Column that `cache_get_field_name` describes, from `0`. |
| `destination` | Array that receives the column name. |
| `max_len` | Size of the `cache_get_field_name` destination. Default: `sizeof(destination)`. |

* **Returns:** `1`, or `0`. Errors: `invalid index '<n>'`, `invalid destination array or size (<n>)`.
* **See also:** [`cache_get_field_type`](#cache_get_field_type), [`cache_get_field_count`](#cache_get_field_count).
```pawn
for (new f = 0; f < cache_num_fields(); f++) {
    new field[32];
    cache_get_field_name(f, field);
    printf("column %d: %s", f, field);
}
```

### `cache_get_field_type`
```pawn
native E_MYSQL_FIELD_TYPE:cache_get_field_type(field_index);
```
| Parameter | Description |
| :--- | :--- |
| `field_index` | Column that `cache_get_field_type` describes, from `0`. |

* **Returns:** an `E_MYSQL_FIELD_TYPE`; `MYSQL_TYPE_INVALID` (`-1`) with `invalid index '<n>'`.
* **See also:** [`cache_get_field_name`](#cache_get_field_name), [Constants and Enums](#1-constants-and-enums).
```pawn
if (cache_get_field_type(0) == MYSQL_TYPE_LONG) print("column 0 is an INT");
```

### Values as return values

The entries below that have a `default_value` return the value itself. A NULL gives the default value with no log line. An error (no such row, column or cache, or a text that is not a number) is logged and also gives the default value. The last parameter reads a saved cache without making it active. `cache_get_rows` and `cache_is_null` take it too.

### `cache_get_int`
```pawn
native cache_get_int(row_idx, const column_name[], default_value = 0, Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_int` reads, from `0`. |
| `column_name` | Column that `cache_get_int` reads, by name. |
| `default_value` | Integer returned for NULL or after an error. Default: `0`. |
| `cache_id` | Saved cache for `cache_get_int` to read. Default: the active cache. |

* **Returns:** the value as a 32-bit integer, or `default_value`.
* **See also:** [`cache_get_value_name_int`](#cache_get_value_name_int), [`cache_is_null`](#cache_is_null).
```pawn
GivePlayerMoney(playerid, cache_get_int(0, "money"));
SetPlayerSkin(playerid, cache_get_int(0, "skin", 299)); // 299 when the column is NULL
```

### `cache_get_float`
```pawn
native Float:cache_get_float(row_idx, const column_name[], Float:default_value = 0.0, Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_float` reads, from `0`. |
| `column_name` | Column that `cache_get_float` reads, by name. |
| `default_value` | Float returned for NULL or after an error. Default: `0.0`. |
| `cache_id` | Saved cache for `cache_get_float` to read. Default: the active cache. |

* **Returns:** the value as a float, or `default_value`.
* **See also:** [`cache_get_value_name_float`](#cache_get_value_name_float).
```pawn
SetPlayerPos(playerid, cache_get_float(0, "pos_x"), cache_get_float(0, "pos_y"), cache_get_float(0, "pos_z"));
SetPlayerHealth(playerid, cache_get_float(0, "health", 100.0));
```

### `cache_get_bool`
```pawn
native bool:cache_get_bool(row_idx, const column_name[], bool:default_value = false, Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_bool` reads, from `0`. |
| `column_name` | Column that `cache_get_bool` reads, by name. |
| `default_value` | Boolean returned for NULL or after an error. Default: `false`. |
| `cache_id` | Saved cache for `cache_get_bool` to read. Default: the active cache. |

* **Returns:** `true` for any number other than `0`, `false` for `0`, or `default_value`.
* **See also:** [`cache_get_value_name_bool`](#cache_get_value_name_bool).
```pawn
if (cache_get_bool(0, "banned")) Kick(playerid);
```

### `cache_get_string`
```pawn
native cache_get_string(row_idx, const column_name[], destination[], max_len = sizeof(destination), const default_value[] = "", Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_string` reads, from `0`. |
| `column_name` | Column that `cache_get_string` reads, by name. |
| `destination` | Array in which `cache_get_string` writes the text. |
| `max_len` | Size of the `cache_get_string` destination. Default: `sizeof(destination)`. |
| `default_value` | Text written for NULL or after an error. Default: an empty text. |
| `cache_id` | Saved cache for `cache_get_string` to read. Default: the active cache. |

* **Returns:** `1` when the column has a value, `0` when the default was written.
* **NULL:** writes `default_value`, not the text `NULL` that `cache_get_value_name` writes.
* **See also:** [`cache_get_string_length`](#cache_get_string_length), [`cache_get_value_name`](#cache_get_value_name).
```pawn
new clan[32];
cache_get_string(0, "clan", clan, sizeof(clan), "no clan");
```

### `cache_get_string_length`
```pawn
native cache_get_string_length(row_idx, const column_name[], Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row of the text to measure, from `0`. |
| `column_name` | Column of the text to measure, by name. |
| `cache_id` | Saved cache with the text. Default: the active cache. |

* **Returns:** how many cells the text takes without the end of the string; `0` for an empty text, for NULL and after an error. An array needs one cell more than this number.
* **Accents:** with `utf8mb4`, a letter with an accent counts as `2` or more. With `latin1` or `cp1251`, every character counts as `1`.
* **See also:** [`cache_get_string`](#cache_get_string).
```pawn
new text[256];
if (cache_get_string_length(0, "rules") >= sizeof(text)) print("the rules do not fit in the array");
else cache_get_string(0, "rules", text);
```

### `cache_is_null`
```pawn
native bool:cache_is_null(row_idx, const column_name[], Cache:cache_id = MYSQL_ACTIVE_CACHE);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_is_null` checks, from `0`. |
| `column_name` | Column that `cache_is_null` checks, by name. |
| `cache_id` | Saved cache for `cache_is_null` to check. Default: the active cache. |

* **Returns:** `true` for NULL and after an error, `false` when the column has a value.
* **See also:** [`cache_is_value_name_null`](#cache_is_value_name_null).
```pawn
if (cache_is_null(0, "email")) SendClientMessage(playerid, -1, "Add an e-mail to protect your account.");
```

### Values by index and by name

These natives write the value into a variable and return whether it worked.

### `cache_get_value_index`
```pawn
native cache_get_value_index(row_idx, column_idx, destination[], max_len = sizeof(destination));
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_index` reads, from `0`. |
| `column_idx` | Column index, from `0`, in the order of the `SELECT`. |
| `destination` | Array in which `cache_get_value_index` writes the value as text. |
| `max_len` | Size of the `cache_get_value_index` destination. Default: `sizeof(destination)`. |

* **Returns:** `1` on success; `0` on error, and the destination is not changed.
* **NULL:** writes the text `NULL` and returns `1`.
* **Behavior:** a value longer than the array is cut to fit.
* **See also:** [`cache_get_value_name`](#cache_get_value_name), [`cache_is_value_index_null`](#cache_is_value_index_null).
```pawn
new player_name[MAX_PLAYER_NAME];
cache_get_value_index(0, 1, player_name); // "SELECT id, name FROM ..."
```

### `cache_get_value_index_int`
```pawn
native cache_get_value_index_int(row_idx, column_idx, &destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_index_int` reads, from `0`. |
| `column_idx` | Column that `cache_get_value_index_int` reads, by index from `0`. |
| `destination` | Variable in which `cache_get_value_index_int` writes the value as a 32-bit integer. |

* **Returns:** `1` when the integer was written; `0` on error.
* **NULL:** returns `0`, logs ERROR `value 'NULL' is not a number`, leaves the variable unchanged.
* A field that is not a number, or does not fit in 32 bits, makes the `_int` native return `0` with ERROR `value '<text>' is not a number` and leaves the variable unchanged.
* **See also:** [`cache_get_value_name_int`](#cache_get_value_name_int), [`cache_is_value_index_null`](#cache_is_value_index_null).
```pawn
new count;
cache_get_value_index_int(0, 0, count); // "SELECT COUNT(*) FROM ..."
```

### `cache_get_value_index_float`
```pawn
native cache_get_value_index_float(row_idx, column_idx, &Float:destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_index_float` reads, from `0`. |
| `column_idx` | Column that `cache_get_value_index_float` reads, by index from `0`. |
| `destination` | Float variable in which `cache_get_value_index_float` writes the value. |

* **Returns:** `1` on success; `0` on error. A NULL or a text that is not a number works as for `cache_get_value_index_int`.
* **See also:** [`cache_get_value_name_float`](#cache_get_value_name_float).
```pawn
new Float:pos_x, Float:pos_y, Float:pos_z;
cache_get_value_index_float(0, 0, pos_x); // "SELECT x, y, z FROM ..."
cache_get_value_index_float(0, 1, pos_y);
cache_get_value_index_float(0, 2, pos_z);
```

### `cache_get_value_index_bool`
```pawn
native cache_get_value_index_bool(row_idx, column_idx, &bool:destination) = cache_get_value_index_int;
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_index_bool` reads, from `0`. |
| `column_idx` | Column that `cache_get_value_index_bool` reads, by index from `0`. |
| `destination` | Boolean variable in which `cache_get_value_index_bool` writes the value. |

* **Returns:** as `cache_get_value_index_int`, which this native is an alias of: `0` is `false`, any other number is `true`.
* **See also:** [`cache_get_value_name_bool`](#cache_get_value_name_bool).
```pawn
new bool:banned;
cache_get_value_index_bool(0, 3, banned);
if (banned) print("this account is banned");
```

### `cache_is_value_index_null`
```pawn
native cache_is_value_index_null(row_idx, column_idx, &bool:destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_is_value_index_null` reads, from `0`. |
| `column_idx` | Column that `cache_is_value_index_null` reads, by index from `0`. |
| `destination` | Receives `true` when the value is NULL. |

* **Returns:** `1` on success; `0` on error (no active cache, invalid row or column index).
* **Tip:** check a column that can be NULL before reading it as a number.
* **See also:** [`cache_is_value_name_null`](#cache_is_value_name_null).
```pawn
new bool:is_null, clan_id = -1;
cache_is_value_index_null(0, 2, is_null);
if (!is_null) cache_get_value_index_int(0, 2, clan_id);
```

### `cache_get_value_name`
```pawn
native cache_get_value_name(row_idx, const column_name[], destination[], max_len = sizeof(destination));
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_name` reads, from `0`. |
| `column_name` | Column name, as it appears in the result (use `AS` to rename an expression). |
| `destination` | Array in which `cache_get_value_name` writes the value as text. |
| `max_len` | Size of the `cache_get_value_name` destination. Default: `sizeof(destination)`. |

* **Returns:** `1` on success; `0` on error (`field '<name>' not found`, `empty field name`, invalid row), and the destination is not changed.
* **NULL:** same as `cache_get_value_index` (the text `NULL`).
* **See also:** [`cache_get_value_index`](#cache_get_value_index), [`cache_get_value`](#cache_get_value-macros).
```pawn
new email[64];
cache_get_value_name(0, "email", email);
```

### `cache_get_value_name_int`
```pawn
native cache_get_value_name_int(row_idx, const column_name[], &destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_name_int` reads, from `0`. |
| `column_name` | Column that `cache_get_value_name_int` reads, by name. |
| `destination` | Variable in which `cache_get_value_name_int` writes the value as a 32-bit integer. |

* **Returns:** `1` on success; `0` on error; a NULL or a text that is not a number is handled as in `cache_get_value_index_int`.
* **See also:** [`cache_get_value_index_int`](#cache_get_value_index_int).
```pawn
cache_get_value_name_int(0, "money", money);
```

### `cache_get_value_name_float`
```pawn
native cache_get_value_name_float(row_idx, const column_name[], &Float:destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_name_float` reads, from `0`. |
| `column_name` | Column that `cache_get_value_name_float` reads, by name. |
| `destination` | Float variable in which `cache_get_value_name_float` writes the value. |

* **Returns:** `1` on success; `0` on error, as `cache_get_value_index_float`.
* **See also:** [`cache_get_value_index_float`](#cache_get_value_index_float).
```pawn
cache_get_value_name_float(0, "pos_x", x);
```

### `cache_get_value_name_bool`
```pawn
native cache_get_value_name_bool(row_idx, const column_name[], &bool:destination) = cache_get_value_name_int;
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_get_value_name_bool` reads, from `0`. |
| `column_name` | Column that `cache_get_value_name_bool` reads, by name. |
| `destination` | Boolean variable in which `cache_get_value_name_bool` writes the value. |

* **Returns:** as `cache_get_value_name_int`, which this native is an alias of.
* **See also:** [`cache_get_value_index_bool`](#cache_get_value_index_bool).
```pawn
new bool:vip;
cache_get_value_name_bool(0, "is_vip", vip);
```

### `cache_is_value_name_null`
```pawn
native cache_is_value_name_null(row_idx, const column_name[], &bool:destination);
```
| Parameter | Description |
| :--- | :--- |
| `row_idx` | Row that `cache_is_value_name_null` reads, from `0`. |
| `column_name` | Column that `cache_is_value_name_null` reads, by name. |
| `destination` | Receives `true` for a NULL value. |

* **Returns:** `1` on success; `0` on error (no active cache, invalid row, column not found).
* **See also:** [`cache_is_value_index_null`](#cache_is_value_index_null).
```pawn
new bool:never, last_login[24] = "never";
cache_is_value_name_null(0, "last_login", never);
if (!never) cache_get_value_name(0, "last_login", last_login);
```

### `cache_get_value` (macros)

`cache_get_value`, `cache_get_value_int`, `cache_get_value_float`, `cache_get_value_bool` and `cache_is_value_null` are macros: a column name (string) calls the `_name_` native, a number calls the `_index_` native.

| Macro | With a column name | With a column index |
| :--- | :--- | :--- |
| `cache_get_value(row, column, destination)` | `cache_get_value_name` | `cache_get_value_index` |
| `cache_get_value_int(row, column, destination)` | `cache_get_value_name_int` | `cache_get_value_index_int` |
| `cache_get_value_float(row, column, destination)` | `cache_get_value_name_float` | `cache_get_value_index_float` |
| `cache_get_value_bool(row, column, destination)` | `cache_get_value_name_int` | `cache_get_value_index_int` |
| `cache_is_value_null(row, column, destination)` | `cache_is_value_name_null` | `cache_is_value_index_null` |

```pawn
new score, player_name[24];
cache_get_value_name_int(0, "score", score);
cache_get_value_name(0, "name", player_name);
cache_get_value(0, "name", player_name); // same as the line above
cache_get_value_int(0, 2, score); // same as cache_get_value_index_int(0, 2, score)
```

### `cache_save`
```pawn
native Cache:cache_save();
```
* **Returns:** the id under which the active cache is saved (its own id when it is already saved), or `0` with `no active cache`.
* **Behavior:** a saved cache lives until `cache_delete`; read it later with `cache_set_active`.
* **See also:** [`cache_set_active`](#cache_set_active), [`cache_delete`](#cache_delete), [`cache_is_valid`](#cache_is_valid).
```pawn
forward OnPlayerDataLoaded(playerid);
public OnPlayerDataLoaded(playerid)
{
    g_PlayerCache[playerid] = cache_save(); // keep it after the callback
    return 1;
}

ReadSavedData(playerid) // later, outside the callback
{
    cache_set_active(g_PlayerCache[playerid]);
    new player_name[24];
    cache_get_value_name(0, "name", player_name);
    cache_delete(g_PlayerCache[playerid]);
    g_PlayerCache[playerid] = MYSQL_INVALID_CACHE;
}
```

### `cache_delete`
```pawn
native cache_delete(Cache:cache_id);
```
| Parameter | Description |
| :--- | :--- |
| `cache_id` | Saved cache to delete (from `cache_save` or `mysql_query`). |

* **Returns:** `1`, or `0` with `invalid cache id '<id>'`.
* **Tip:** set your variable to `MYSQL_INVALID_CACHE` after deleting, so it is never used again.
* **See also:** [`cache_save`](#cache_save), [`mysql_query`](#mysql_query).
```pawn
if (cache_is_valid(g_PlayerCache[playerid])) {
    cache_delete(g_PlayerCache[playerid]);
    g_PlayerCache[playerid] = MYSQL_INVALID_CACHE;
}
```

### `cache_set_active`
```pawn
native cache_set_active(Cache:cache_id);
```
| Parameter | Description |
| :--- | :--- |
| `cache_id` | Saved cache that the cache natives read from now on. |

* **Returns:** `1` when the cache is now active, or `0` with `invalid cache id '<id>'`.
* **See also:** [`cache_unset_active`](#cache_unset_active), [`cache_save`](#cache_save).
```pawn
cache_set_active(g_PlayerCache[playerid]);
printf("%d rows saved", cache_num_rows());
cache_unset_active();
```

### `cache_unset_active`
```pawn
native cache_unset_active();
```
* **Returns:** always `1`. After it, no cache is active until the next callback, `mysql_query` or `cache_set_active`.
* **See also:** [`cache_set_active`](#cache_set_active), [`cache_is_any_active`](#cache_is_any_active).
```pawn
cache_unset_active();
```

### `cache_is_any_active`
```pawn
native bool:cache_is_any_active();
```
* **Returns:** `true` when a cache is active.
* **See also:** [`cache_is_valid`](#cache_is_valid).
```pawn
if (!cache_is_any_active()) print("no result to read here");
```

### `cache_is_valid`
```pawn
native bool:cache_is_valid(Cache:cache_id);
```
| Parameter | Description |
| :--- | :--- |
| `cache_id` | Cache id to check. |

* **Returns:** `true` for a saved cache id.
* **See also:** [`cache_save`](#cache_save), [`cache_delete`](#cache_delete).
```pawn
if (cache_is_valid(g_PlayerCache[playerid])) print("the saved result is still there");
```

### `cache_affected_rows`
```pawn
native cache_affected_rows();
```
* **Returns:** rows changed by `INSERT`/`UPDATE`/`DELETE`, or `-1` without an active cache.
* **See also:** [`cache_insert_id`](#cache_insert_id).
```pawn
forward OnPlayerUnbanned(playerid);
public OnPlayerUnbanned(playerid)
{
    if (cache_affected_rows() == 0) return SendClientMessage(playerid, -1, "That name was not banned.");
    return SendClientMessage(playerid, -1, "Ban removed.");
}
```

### `cache_insert_id`
```pawn
native cache_insert_id();
```
* **Returns:** the `AUTO_INCREMENT` id of an `INSERT`, or `-1` without an active cache.
* **See also:** [`cache_affected_rows`](#cache_affected_rows), [`orm_insert`](#orm_insert).
```pawn
forward OnPlayerRegistered(playerid);
public OnPlayerRegistered(playerid)
{
    g_PlayerDbId[playerid] = cache_insert_id();
    return 1;
}
```

### `cache_warning_count`
```pawn
native cache_warning_count();
```
* **Returns:** the number of warnings of the query, or `-1` without an active cache.
* **Tip:** `INSERT IGNORE` adds one warning for each row it skips.
* **See also:** [`cache_affected_rows`](#cache_affected_rows).
```pawn
forward OnImportDone();
public OnImportDone()
{
    printf("%d rows imported, %d warnings", cache_affected_rows(), cache_warning_count());
    return 1;
}
```

### `cache_get_query_exec_time`
```pawn
native cache_get_query_exec_time(E_MYSQL_EXECTIME_UNIT:unit = MICROSECONDS);
```
| Parameter | Description |
| :--- | :--- |
| `unit` | `MILLISECONDS` or `MICROSECONDS`. Default: `MICROSECONDS`. |

* **Returns:** the execution time of the query, or `-1` without an active cache.
* **See also:** [`cache_get_query_string`](#cache_get_query_string).
```pawn
forward OnReportLoaded();
public OnReportLoaded()
{
    if (cache_get_query_exec_time(MILLISECONDS) > 100) print("slow report query");
    return 1;
}
```

### `cache_get_query_string`
```pawn
native cache_get_query_string(destination[], max_len = sizeof(destination));
```
| Parameter | Description |
| :--- | :--- |
| `destination` | Array that receives the text of the query. |
| `max_len` | Size of the `cache_get_query_string` destination. Default: `sizeof(destination)`. |

* **Returns:** `1` and writes the query text, or `0`.
* **See also:** [`cache_get_query_exec_time`](#cache_get_query_exec_time).
```pawn
new sql[256];
cache_get_query_string(sql);
printf("%s took %d us", sql, cache_get_query_exec_time());
```

---

## 8. ORM

The ORM links script variables to the columns of one table row. The plugin builds the SQL:

| Native | SQL |
| :--- | :--- |
| `orm_select` / `orm_load` | ``SELECT `col1`,`col2`,... FROM `table` WHERE `key`='value' LIMIT 1`` |
| `orm_update` | ``UPDATE `table` SET `col1`='value1',... WHERE `key`='value' LIMIT 1`` |
| `orm_insert` | ``INSERT INTO `table` (`col1`,...) VALUES ('value1',...)`` |
| `orm_delete` | ``DELETE FROM `table` WHERE `key`='value' LIMIT 1`` |
| `orm_save` | `orm_update` when the key variable is not `0`, otherwise `orm_insert` |

ORM queries run on the `mysql_tquery` thread of the handle, in order with `mysql_tquery`. Their callbacks have no active cache. An ORM is destroyed when the script that created it unloads, unless its variables belong to another script that is still loaded.

Register global variables (or `static` ones): the ORM writes to them later, when a query answers. The SQL of `orm_update`, `orm_insert`, `orm_delete` and `orm_save` is built with the values the variables have when the native is called.

The query natives take the same last three parameters as `mysql_tquery`: `callback`, `format` and the values (see [Callbacks](#9-callbacks)).

### `orm_create`
```pawn
native ORM:orm_create(const table[], MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `table` | Name of the table. |
| `handle` | Handle that runs the ORM queries. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** the ORM id, or `0` with ERROR `orm error: <reason>` (invalid handle, empty table name).
* **See also:** [`orm_destroy`](#orm_destroy), [`orm_addvar_int`](#orm_addvar_int).
```pawn
new ORM:o = orm_create("players", g_Db);
gPlayer[playerid][pOrm] = o;
```

### `orm_destroy`
```pawn
native orm_destroy(ORM:id);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM to destroy. |

* **Returns:** `1` when the ORM was destroyed, or `0` with ERROR `invalid orm id '<id>'`.
* **Behavior:** a query already sent by the ORM still runs, but its answer is no longer written into the variables.
* **See also:** [`orm_create`](#orm_create), [`orm_save`](#orm_save).
```pawn
public OnPlayerDisconnect(playerid, reason)
{
    printf("player %d left (reason %d)", playerid, reason);
    orm_save(gPlayer[playerid][pOrm]); // the UPDATE is built now and sent
    orm_destroy(gPlayer[playerid][pOrm]);
    gPlayer[playerid][pOrm] = MYSQL_INVALID_ORM;
    return 1;
}
```

### `orm_addvar_int`
```pawn
native orm_addvar_int(ORM:id, &var, const columnname[]);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_addvar_int`. |
| `var` | Integer variable to link. |
| `columnname` | Column of the table that `orm_addvar_int` links the variable to. |

* **Returns:** `1`, or `0` with ERROR `orm error: <reason>`: `variable is already registered`, `empty variable name`, `invalid maximal length for string type variable` (zero or negative `var_maxlen`), `calling AMX is not a loaded script`.
* **See also:** [`orm_addvar_float`](#orm_addvar_float), [`orm_addvar_string`](#orm_addvar_string), [`orm_setkey`](#orm_setkey).
```pawn
orm_addvar_int(o, gPlayer[playerid][pId], "id");
```

### `orm_addvar_float`
```pawn
native orm_addvar_float(ORM:id, &Float:var, const columnname[]);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_addvar_float`. |
| `var` | Float variable to link. |
| `columnname` | Column of the table that `orm_addvar_float` links the variable to. |

* **Returns:** `1` when `orm_addvar_float` linked the variable, or `0` on error, as `orm_addvar_int`.
* **See also:** [`orm_addvar_int`](#orm_addvar_int), [`orm_addvar_string`](#orm_addvar_string).
```pawn
orm_addvar_float(o, gPlayer[playerid][pHealth], "health");
```

### `orm_addvar_string`
```pawn
native orm_addvar_string(ORM:id, var[], var_maxlen, const columnname[]);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_addvar_string`. |
| `var` | String array to link. |
| `var_maxlen` | Size of `var` (for an enum field, the size given in the enum). |
| `columnname` | Column of the table that `orm_addvar_string` links the variable to. |

* **Returns:** `1` when `orm_addvar_string` linked the variable, or `0` on error, as `orm_addvar_int`.
* **See also:** [`orm_addvar_int`](#orm_addvar_int), [`orm_addvar_float`](#orm_addvar_float).
```pawn
orm_addvar_string(o, gPlayer[playerid][pName], 24, "name");
```

### `orm_setkey`
```pawn
native orm_setkey(ORM:id, const columnname[]);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_setkey`. |
| `columnname` | Column of a registered variable that becomes the key. |

* **Returns:** `1` when the column is now the key, or `0` with ERROR `empty column name`, `orm error: variable not found` or `invalid orm id '<id>'`.
* **Behavior:** the key is the column of the `WHERE` clause. A previous key goes back to the normal variables.
* **Tip:** load an account by name (`orm_setkey(o, "name")`), then switch the key to `"id"` for the updates.
* **See also:** [`orm_select`](#orm_select), [`orm_save`](#orm_save).
```pawn
orm_setkey(o, "id");
```

### `orm_setnull`
```pawn
native orm_setnull(ORM:id, const columnname[], {_, Float}:null_value = 0);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_setnull`. |
| `columnname` | Column of a registered variable. |
| `null_value` | Value of the variable that stands for NULL. Default: `0`. Not used for strings: there, the empty text is NULL. |

* **Returns:** `1` on success, or `0` with ERROR `orm error: variable not found`, `orm error: the key variable can't be NULL` or `invalid orm id '<id>'`.
* **Writing:** `orm_insert`, `orm_update`, `orm_update_columns` and `orm_save` send `NULL` when the variable has `null_value`.
* **Reading:** `orm_select`, `orm_load` and `orm_apply_cache` write `null_value` into the variable when the column is NULL.
* **Clearing:** `orm_clear_vars` writes `null_value` instead of `0`.
* **Choose a value that is never real data:** with `null_value` `0`, a real `0` is saved as NULL too. For a float variable, write it with a decimal point, such as `-1.0`.
* Without `orm_setnull` the ORM never writes NULL, as in R41-4. Call it once, after `orm_addvar_*`; `orm_delvar` forgets it. A column that becomes the key with `orm_setkey` does not use it.
* **See also:** [`orm_addvar_int`](#orm_addvar_int), [`orm_select`](#orm_select).
```pawn
orm_addvar_int(o, gPlayer[playerid][pFaction], "faction_id"); // FOREIGN KEY, NULL without a faction
orm_setnull(o, "faction_id", -1);
gPlayer[playerid][pFaction] = -1;
orm_save(o); // faction_id = NULL
```

### `orm_delvar`
```pawn
native orm_delvar(ORM:id, const columnname[]);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_delvar`. |
| `columnname` | Column of the variable to remove. |

* **Returns:** `1` when `orm_delvar` removed the variable (or the key), or `0` with the errors of `orm_setkey`.
* **See also:** [`orm_addvar_int`](#orm_addvar_int), [`orm_clear_vars`](#orm_clear_vars).
```pawn
orm_delvar(o, "health"); // the next queries leave this column alone
```

### `orm_clear_vars`
```pawn
native orm_clear_vars(ORM:id);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_clear_vars`. |

* **Returns:** `1` when the variables were cleared, or `0` with ERROR `invalid orm id '<id>'`.
* **Behavior:** sets every registered variable and the key to `0` (strings become empty); a variable with `orm_setnull` gets its `null_value`. The variables stay registered.
* **See also:** [`orm_delvar`](#orm_delvar), [`orm_setnull`](#orm_setnull).
```pawn
orm_clear_vars(gPlayer[playerid][pOrm]); // ready for the next player in this slot
```

### `orm_select`
```pawn
native orm_select(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance for `orm_select`, with a key and at least one other variable. |
| `callback`, `format`, `...` | Callback called after the variables were written. |

* **Returns:** `1` when queued, `0` otherwise.
* **Errors (ERROR log, `0`):** `invalid orm id '<id>'`, `orm error: no registered variables` (select, update and insert need at least one variable besides the key), `orm error: no key variable set`, `handle id '<id>' passed to orm instance is invalid`, `callback error: <reason>`, `calling AMX is not a loaded script`, `failed to queue query`.
* `orm_select` writes the first row into the variables before the callback. With no row, the variables are unchanged and `orm_errno` is `ERROR_NO_DATA` inside the callback. A NULL field leaves an integer or float variable unchanged and writes the text `NULL` to a string variable; [`orm_setnull`](#orm_setnull) changes that for a column.
* A SQL error calls `OnQueryError` with the ORM callback name; the ORM callback is not called and `orm_errno` is not changed.
* **See also:** [`orm_load`](#orm_load), [`orm_errno`](#orm_errno).
```pawn
orm_setkey(o, "name");
orm_select(o, "OnPlayerDataLoaded", "d", playerid);
```

### `orm_load`
```pawn
native orm_load(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...) = orm_select;
```
* **Behavior:** another name for `orm_select`; parameters, return values and errors are the same.
* **See also:** [`orm_select`](#orm_select), [`orm_errno`](#orm_errno).
```pawn
forward OnPlayerDataLoaded(playerid);
public OnPlayerDataLoaded(playerid)
{
    if (orm_errno(gPlayer[playerid][pOrm]) == ERROR_NO_DATA) return SendClientMessage(playerid, -1, "Please register.");
    return SendClientMessage(playerid, -1, "Welcome back!");
}

LoadAccount(playerid)
{
    orm_setkey(gPlayer[playerid][pOrm], "id");
    orm_load(gPlayer[playerid][pOrm], "OnPlayerDataLoaded", "d", playerid);
}
```

### `orm_update`
```pawn
native orm_update(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance for `orm_update`, with a key and at least one other variable. |
| `callback`, `format`, `...` | Optional callback, called after `orm_update`. |

* **Returns:** `1` when the `orm_update` query is queued, `0` otherwise; errors as `orm_select`.
* **See also:** [`orm_update_columns`](#orm_update_columns), [`orm_save`](#orm_save), [`orm_insert`](#orm_insert).
```pawn
gPlayer[playerid][pHealth] = 50.0;
orm_update(gPlayer[playerid][pOrm]); // UPDATE players SET ... WHERE id = ...
```

### `orm_update_columns`
```pawn
native orm_update_columns(ORM:id, const columns[], const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance for `orm_update_columns`, with a key and at least one other variable. |
| `columns` | Columns to write, separated by commas. Spaces around a name are ignored. |
| `callback`, `format`, `...` | Optional callback, called after `orm_update_columns`. |

* **Returns:** `1` when the `orm_update_columns` query is queued, `0` otherwise. Errors as `orm_select`, plus `empty column name in '<list>'`, `orm error: no variable is linked to the column '<name>'` and `orm error: the key variable '<name>' can't be updated`.
* **Behavior:** the same as `orm_update`, but the other columns of the row keep what is in the database. Use it for a value that changes often, or when another script writes to the other columns. Names must be written as in `orm_addvar_*`.
* **See also:** [`orm_update`](#orm_update).
```pawn
gPlayer[playerid][pMoney] += 500;
orm_update_columns(gPlayer[playerid][pOrm], "money"); // UPDATE players SET money = ... WHERE id = ...
```

### `orm_insert`
```pawn
native orm_insert(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance for `orm_insert`, with a key and at least one other variable. |
| `callback`, `format`, `...` | Callback called after the key variable got the new id. |

* **Returns:** `1` when the `orm_insert` query is queued, `0` otherwise; errors as `orm_select`.
* `orm_insert` (and `orm_save` when it inserts) writes the new `AUTO_INCREMENT` id into the key variable before the callback.
* A float that is NaN or infinite is sent as `0` with a WARNING.
* **See also:** [`orm_save`](#orm_save), [`cache_insert_id`](#cache_insert_id).
```pawn
forward OnAccountCreated(playerid);
public OnAccountCreated(playerid)
{
    printf("account %d created", gPlayer[playerid][pId]);
    return 1;
}

CreateAccount(playerid)
{
    orm_setkey(gPlayer[playerid][pOrm], "id");
    orm_insert(gPlayer[playerid][pOrm], "OnAccountCreated", "d", playerid);
}
```

### `orm_delete`
```pawn
native orm_delete(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance with a key. |
| `callback`, `format`, `...` | Optional callback, called after `orm_delete`. |

* **Returns:** `1` when queued, `0` otherwise; errors as `orm_select` (no other variable is needed).
* **See also:** [`orm_destroy`](#orm_destroy).
```pawn
orm_delete(gPlayer[playerid][pOrm]); // DELETE FROM players WHERE id = ... LIMIT 1
```

### `orm_save`
```pawn
native orm_save(ORM:id, const callback[] = "", const format[] = "", {ORM, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance for `orm_save`, with a key and at least one other variable. |
| `callback`, `format`, `...` | Optional callback, called after `orm_save`. |

* **Returns:** `1` when the `orm_save` query is queued, `0` otherwise; errors as `orm_select`.
* **Behavior:** runs an UPDATE when the key variable is not `0`, and an INSERT when it is `0`.
* **See also:** [`orm_update`](#orm_update), [`orm_insert`](#orm_insert).
```pawn
orm_save(gPlayer[playerid][pOrm], "OnPlayerSaved", "d", playerid);
```

### `orm_errno`
```pawn
native E_ORM_ERROR:orm_errno(ORM:id);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_errno`. |

* **Returns:** `ERROR_OK`, or `ERROR_NO_DATA` inside the callback of an `orm_select`/`orm_load` that found no row. After the callback it is `ERROR_OK` again. `ERROR_INVALID` for an invalid id (ERROR `invalid orm id '<id>'`).
* **See also:** [`orm_select`](#orm_select), [`orm_load`](#orm_load).
```pawn
forward OnOrmLoaded(playerid);
public OnOrmLoaded(playerid)
{
    if (orm_errno(gPlayer[playerid][pOrm]) == ERROR_NO_DATA) { /* new account */ }
    return 1;
}
```

### `orm_apply_cache`
```pawn
native orm_apply_cache(ORM:id, row_idx, result_idx = 0);
```
| Parameter | Description |
| :--- | :--- |
| `id` | ORM instance passed to `orm_apply_cache`. |
| `row_idx` | Row of the active cache, from `0`. |
| `result_idx` | Result of the active cache. Default: `0`. |

* **Returns:** `1` after writing row `row_idx` of the active cache into the ORM variables; `0` with ERROR `no active resultset`, `invalid resultset index '<n>'`, `invalid row index index '<n>'` (text kept from R41-4).
* **Behavior:** columns are matched to the variables by name; a variable whose column is not in the result logs a WARNING and keeps its value.
* **See also:** [`orm_select`](#orm_select), [`mysql_tquery`](#mysql_tquery).
```pawn
forward OnPlayerRowLoaded(playerid);
public OnPlayerRowLoaded(playerid)
{
    // inside a mysql_tquery callback: "SELECT * FROM players WHERE id = ..."
    orm_apply_cache(gPlayer[playerid][pOrm], 0);
    return 1;
}
```

---

## 9. Callbacks

### Callback format specifiers

`mysql_tquery`, `mysql_pquery`, `mysql_tquery_file`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_transaction_commit` and the ORM natives take a callback name, a format and the values to pass:

| Specifier | Passes |
| :--- | :--- |
| `d`, `i` | an integer |
| `f` | a float |
| `b` | a boolean (integer) |
| `s` | a string (copied when the query is sent) |
| `a` | an array (copied when the query is sent); must be followed by `d` or `i` with its size |
| `r` | a reference to the variable itself (read when the callback runs) |

When the callback cannot be prepared, the query is **not sent**, the native returns `0` and ERROR `callback error: <reason>` is logged: `callback "<name>" does not exist`, `parameter count does not match format specifier length`, `invalid format specifier '<c>'`, `no array size specified after 'a' specifier`, `expected 'd'/'i' specifier for array size (got '<c>' instead)`, `invalid array size '<n>'`.

```pawn
mysql_tquery(g_Db, q, "OnLoad", "dsa d", playerid, name, data, sizeof(data)); // wrong: spaces count as specifiers
mysql_tquery(g_Db, q, "OnLoad", "dsad", playerid, name, data, sizeof(data));  // right
```

A callback with every kind of value:

```pawn
forward OnLoad(playerid, const player_name[], const values[], size);
public OnLoad(playerid, const player_name[], const values[], size)
{
    printf("player %d (%s): %d values, first %d", playerid, player_name, size, values[0]);
    return 1;
}

SendLoad(playerid)
{
    mysql_tquery(g_Db, "SELECT 1", "OnLoad", "dsad", playerid, name, data, sizeof(data));
}
```

### Scripts that are no longer loaded

* A callback whose script was unloaded (filterscript unloaded, `gmx`) before the answer arrives is skipped with INFO `Discarding callback '<name>' because its script is no longer loaded.`
* A query sent from an AMX that the server did not load (for example a PawnPlus `amx_forked` copy) still runs, as in R41-4; its callback is dropped with WARNING `callback '<name>' ignored: calling AMX is not a loaded script`. ORM natives refuse such calls.

### `OnQueryError`
```pawn
forward OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle);
```
| Parameter | Description |
| :--- | :--- |
| `errorid` | Error code from the database (for example `1064` for a syntax error) or from the client library (for example `2013` for a lost connection). |
| `error` | Error text. |
| `callback` | Callback name given to the native that sent the query (empty when none). |
| `query` | The query that failed. |
| `handle` | Handle that ran the query. |

* Called in the script that sent a background query that failed: `mysql_tquery`, `mysql_pquery`, `mysql_tquery_file`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_transaction_commit` or ORM. `callback` is the callback name given to the native (empty when none).
* For `mysql_query`, `mysql_stmt_query` and `mysql_query_file` it is called only after `mysql_global_options(SYNC_QUERY_ERROR_CALLBACK, true)`: in the script that ran the query, before the native returns, with an empty `callback`. After it, the script has the same active cache and `mysql_errno` as without it.
* A query sent from inside `OnQueryError` that fails again calls `OnQueryError` again. The fifth failure in such a chain does not call it; the chain stops with `OnQueryError recursion limit (5) reached; stopping error callback chain.`
* **See also:** [`mysql_errno`](#mysql_errno), [Troubleshooting](troubleshooting.md).
```pawn
public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
    printf("MySQL error %d in %s (handle %d): %s", errorid, callback, _:handle, error);
    printf("query: %s", query);
    return 1;
}
```

### `OnMySQLConnectionChange`
```pawn
forward OnMySQLConnectionChange(MySQL:handle, bool:connected);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that changed. |
| `connected` | `false` when the database went away, `true` when the connection is back. |

* Called in every loaded script that has the `public`, once per change.
* The loss is noticed even without queries: an idle `mysql_tquery` connection is looked at every 5 seconds.
* `false` comes after the first failed attempt to connect again, so a connection that only had to be opened again (`wait_timeout`, `KILL`) does not call it. With `AUTO_RECONNECT` `false` it comes as soon as the loss is noticed.
* A handle whose first connection failed starts as disconnected: the first call is the one with `true`.
* **See also:** [`mysql_is_connected`](#mysql_is_connected), [Connection Behavior](connection-behavior.md#3-lost-connections-and-reconnecting).
```pawn
public OnMySQLConnectionChange(MySQL:handle, bool:connected)
{
    if (connected) SendClientMessageToAll(-1, "The database is back. Your progress is being saved again.");
    else SendClientMessageToAll(-1, "The database is offline. Please wait before trading.");
    return 1;
}
```

---

## 10. `mysql_format` Specifiers

| Specifier | Output |
| :--- | :--- |
| `%d`, `%i` | integer |
| `%u` | integer as unsigned |
| `%o`, `%x`, `%X` | integer in octal / hex / upper-case hex |
| `%b` | integer in binary |
| `%f`, `%F`, `%g`, `%G` | float |
| `%a`, `%A` | float in hex (`0x1.8p+0`) |
| `%s` | string as is (**not** escaped) |
| `%e` | string escaped for SQL with the handle charset |
| `%%` | a `%` |

Flags (`-`, `+`, space, `#`, `0`), a width and a precision are accepted, such as `%05d`, `%-10s` or `%.2f`. A width or precision given as `*` is refused.

```pawn
mysql_format(g_Db, q, sizeof(q), "UPDATE players SET money = %d, pos_x = %.4f WHERE name = '%e'", money, x, name);
```
