# API Reference

Reference for every native, callback and constant of [`a_mysql.inc`](../a_mysql.inc) (`MYSQL_PLUS_VERSION_STRING = "1.0.0"`). The API is the R41-4 API; the differences from R41-4 are listed in [Migrating from R41-4](migrating-from-r41-4.md).

Every native logs its errors to `logs/plugins/mysql.log` when the log level includes `ERROR` (see [`mysql_log`](#mysql_log)); the script file and line that called it are added when the script was compiled with `-d3` (see [Getting Started](getting-started.md#7-logs)). A native called with fewer parameters than it needs logs `insufficient parameters (expected at least N, got M)` and returns its failure value.

Each entry below has the signature, the parameters, the return value, the errors, the behavior and an example. Every example on this page compiles with pawncc 3.2.3664 and pawncc 3.10. [`Examples.pwn`](../Examples.pwn) is a complete gamemode that uses all of them together.

* [1. Constants and Enums](#1-constants-and-enums)
* [2. Connections and Options](#2-connections-and-options)
* [3. Queries](#3-queries)
* [4. Strings, Charset and Status](#4-strings-charset-and-status)
* [5. Cache](#5-cache)
* [6. ORM](#6-orm)
* [7. Callbacks](#7-callbacks)
* [8. `mysql_format` Specifiers](#8-mysql_format-specifiers)

### Function index

| Function | What it does |
| :--- | :--- |
| [`mysql_log`](#mysql_log) | Chooses which log levels are written. |
| [`mysql_init_options`](#mysql_init_options) | Creates a set of connection options. |
| [`mysql_set_option`](#mysql_set_option) | Changes one connection option. |
| [`mysql_global_options`](#mysql_global_options) | Changes an option that applies to every connection. |
| [`mysql_connect`](#mysql_connect) | Opens a connection handle. |
| [`mysql_connect_file`](#mysql_connect_file) | Opens a connection handle from an `.ini` file. |
| [`mysql_close`](#mysql_close) | Closes a connection handle. |
| [`mysql_unprocessed_queries`](#mysql_unprocessed_queries) | Counts the background queries of a handle that have not finished. |
| [`mysql_errno`](#mysql_errno) | Error code of the last connection attempt or synchronous query. |
| [`mysql_error`](#mysql_error) | Error text of the last connection attempt or synchronous query. |
| [`mysql_tquery`](#mysql_tquery) | Runs a query in the background, in order. |
| [`mysql_pquery`](#mysql_pquery) | Runs a query in the background, in parallel. |
| [`mysql_query`](#mysql_query) | Runs a query and waits for the answer. |
| [`mysql_tquery_file`](#mysql_tquery_file) | Runs the statements of a `.sql` file in the background. |
| [`mysql_query_file`](#mysql_query_file) | Runs the statements of a `.sql` file and waits. |
| [`mysql_format`](#mysql_format) | Builds a query text, escaping strings with `%e`. |
| [`mysql_escape_string`](#mysql_escape_string) | Escapes a string for SQL. |
| [`mysql_set_charset`](#mysql_set_charset) | Sets the character set of a handle. |
| [`mysql_get_charset`](#mysql_get_charset) | Reads the character set of a handle. |
| [`mysql_stat`](#mysql_stat) | Reads the status text of the database server. |
| [`cache_get_row_count`](#cache_get_row_count) / [`cache_num_rows`](#cache_get_row_count) | Number of rows of the result. |
| [`cache_get_field_count`](#cache_get_field_count) / [`cache_num_fields`](#cache_get_field_count) | Number of columns of the result. |
| [`cache_get_result_count`](#cache_get_result_count) / [`cache_num_results`](#cache_get_result_count) | Number of results in the cache. |
| [`cache_set_result`](#cache_set_result) | Selects which result the cache natives read. |
| [`cache_get_field_name`](#cache_get_field_name) | Name of a column. |
| [`cache_get_field_type`](#cache_get_field_type) | Type of a column. |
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
| [`orm_delvar`](#orm_delvar) | Removes a linked variable. |
| [`orm_clear_vars`](#orm_clear_vars) | Sets every linked variable to `0`. |
| [`orm_select`](#orm_select) / [`orm_load`](#orm_load) | Reads a row into the variables. |
| [`orm_update`](#orm_update) | Writes the variables to their row. |
| [`orm_insert`](#orm_insert) | Inserts the variables as a new row. |
| [`orm_delete`](#orm_delete) | Deletes the row of the key. |
| [`orm_save`](#orm_save) | Inserts or updates, depending on the key. |
| [`orm_errno`](#orm_errno) | Result of the last ORM read. |
| [`orm_apply_cache`](#orm_apply_cache) | Copies a row of the active cache into the variables. |
| [`OnQueryError`](#onqueryerror) | Callback for failed background queries. |

---

## 1. Constants and Enums

| Name | Values |
| :--- | :--- |
| Version | `MYSQL_PLUS_VERSION_MAJOR` `1`, `MYSQL_PLUS_VERSION_MINOR` `0`, `MYSQL_PLUS_VERSION_PATCH` `0`, `MYSQL_PLUS_VERSION_STRING` `"1.0.0"` |
| Handles | `MYSQL_DEFAULT_HANDLE` = `MySQL:1`, `MYSQL_INVALID_HANDLE` = `MySQL:0`, `MYSQL_INVALID_CACHE` = `Cache:0`, `MYSQL_INVALID_ORM` = `ORM:0` |
| Error codes | `ER_DBACCESS_DENIED_ERROR` `1044`, `ER_ACCESS_DENIED_ERROR` `1045`, `ER_UNKNOWN_TABLE` `1109`, `ER_SYNTAX_ERROR` `1149`, `CR_SERVER_GONE_ERROR` `2006`, `CR_SERVER_LOST` `2013`, `CR_COMMAND_OUT_OF_SYNC` `2014`, `CR_SERVER_LOST_EXTENDED` `2055` |
| `E_LOGLEVEL` | `NONE` `0`, `DEBUG` `1`, `INFO` `2`, `WARNING` `4`, `ERROR` `8`, `ALL` `15` |
| `E_ORM_ERROR` | `ERROR_INVALID` `0`, `ERROR_OK` `1`, `ERROR_NO_DATA` `2` |
| `E_MYSQL_GLOBAL_OPTION` | `DUPLICATE_CONNECTIONS`, `DUPLICATE_CONNECTION_WARNING` |
| `E_MYSQL_OPTION` | `AUTO_RECONNECT`, `MULTI_STATEMENTS`, `POOL_SIZE`, `SERVER_PORT`, `SSL_ENABLE`, `SSL_KEY_FILE`, `SSL_CERT_FILE`, `SSL_CA_FILE`, `SSL_CA_PATH`, `SSL_CIPHER` |
| `E_MYSQL_EXECTIME_UNIT` | `MILLISECONDS`, `MICROSECONDS` |
| `E_MYSQL_FIELD_TYPE` | `MYSQL_TYPE_INVALID` `-1`, `MYSQL_TYPE_DECIMAL` `0` up to `MYSQL_TYPE_TIME2` `19`, then `MYSQL_TYPE_JSON` `245` up to `MYSQL_TYPE_GEOMETRY` `255` (full list in the include) |

Handle, cache, option and ORM ids start at `1`; a new object gets the lowest free id.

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
* **Memory:** an option set stays in memory until the plugin unloads, as in R41-4; there is no native that deletes one. When scripts have created 1000 option sets, the plugin logs one WARNING `scripts have created 1000 option sets, and each one stays in memory until the plugin unloads; create the options once and reuse the id`. Create the options once, for example in `OnGameModeInit`, and reuse the id.
* **See also:** [`mysql_set_option`](#mysql_set_option), [`mysql_connect`](#mysql_connect).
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
* **Errors (ERROR log, returns `0`):** `invalid option id '<id>'`, `no value specified`, `invalid pool size '<n>'`, `invalid MySQL server port '<n>'`, `unknown option type '<n>'`, `option does not accept a string value`.
* **Behavior:** a handle reads its option set when `mysql_connect` is called; changing the set later does not change handles that are already open.
* **See also:** [`mysql_init_options`](#mysql_init_options), [Getting Started: Connection Options](getting-started.md#5-connection-options), [TLS](tls.md).
```pawn
mysql_set_option(opt, POOL_SIZE, 4);
mysql_set_option(opt, SSL_CA_FILE, "tls_certs/ca.pem");
```

### `mysql_global_options`
```pawn
native mysql_global_options(E_MYSQL_GLOBAL_OPTION:type, value);
```
| Parameter | Description |
| :--- | :--- |
| `type` | `DUPLICATE_CONNECTIONS` or `DUPLICATE_CONNECTION_WARNING`. |
| `value` | `true` or `false`. |

* **Returns:** `1` on success, `0` for an unknown option (ERROR `unknown option type '<n>'`).
* **Options:** `DUPLICATE_CONNECTIONS` (default `false`): when `false`, `mysql_connect` with the host, user, database and port of an open handle returns that handle instead of opening a new one. `DUPLICATE_CONNECTION_WARNING` (default `true`): logs the WARNING `duplicate connection detected: handle id <id> already exists with host = '...', username = '...' and database = '...'` when that happens.
* **See also:** [`mysql_connect`](#mysql_connect), [`mysql_close`](#mysql_close).
```pawn
mysql_global_options(DUPLICATE_CONNECTIONS, true);
new MySQL:game = mysql_connect("127.0.0.1", "samp", "secret", "samp_db");
new MySQL:logs = mysql_connect("127.0.0.1", "samp", "secret", "samp_db"); // a second, separate handle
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
* **Log:** an empty password logs the WARNING `no password specified` and the connection is still attempted.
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

* **Returns:** the number of queued `mysql_tquery`, `mysql_pquery`, `mysql_tquery_file` and ORM queries that have not finished, or `-1` for an invalid handle (ERROR `invalid connection handle '<id>'`).
* **See also:** [`mysql_close`](#mysql_close).
```pawn
printf("pending: %d", mysql_unprocessed_queries(g_Db));
```

### `mysql_errno`
```pawn
native mysql_errno(MySQL:handle = MYSQL_DEFAULT_HANDLE);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose last error code is read. Default: `MYSQL_DEFAULT_HANDLE`. |

* **Returns:** the error code of the main connection of the handle (`0` = no error): its last connection attempt or synchronous call (`mysql_query`, `mysql_query_file`, `mysql_set_charset`, `mysql_stat`). It is `0` again after the next successful connection or query. `-1` for an invalid handle (ERROR log).
* **Behavior:** errors of `mysql_tquery`, `mysql_pquery`, `mysql_tquery_file` and ORM queries go to `OnQueryError`, not here.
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
| `{Float, _}:...` | The values passed to the callback. |

### `mysql_tquery`
```pawn
native mysql_tquery(MySQL:handle, const query[], const callback[] = "", const format[] = "", {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle that runs the query of `mysql_tquery`. |
| `query` | The SQL text. Build it with `mysql_format` when it contains values. |

* **Returns:** `1` when the query was queued, `0` otherwise.
* **Returns `0`** (ERROR log, query not sent): `invalid connection handle '<id>'`; `callback error: <reason>` (see [Callbacks](#7-callbacks)); `failed to queue query` (65536 queries already waiting on that connection).
* **Behavior:** the callback runs in the server thread with the result as the active cache. After the callback returns, the cache is deleted.
* **Use it for:** most queries, and always when one query depends on the one before (for example a transaction).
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
* **On error:** logs ERROR `error #<code> while executing query "<query>": <message>`, leaves no active cache and returns `0`. `OnQueryError` is not called; read `mysql_errno`. With `MULTI_STATEMENTS`, an error after the first statement returns the cache with the results that arrived.
* **Behavior:** the server thread waits for the answer. Avoid it in gameplay code.
* **See also:** [`mysql_tquery`](#mysql_tquery), [`cache_delete`](#cache_delete), [`mysql_errno`](#mysql_errno).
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
* **On error:** stops at the first failed statement, logs `failed to execute query '<statement>'`, leaves no active cache and returns `0`. Path errors are as in `mysql_tquery_file`.
* **See also:** [`mysql_tquery_file`](#mysql_tquery_file), [`mysql_errno`](#mysql_errno).
```pawn
mysql_query_file(g_Db, "seed.sql");
if (mysql_errno(g_Db) != 0) print("seed.sql failed");
```

---

## 4. Strings, Charset and Status

### `mysql_format`
```pawn
native mysql_format(MySQL:handle, output[], max_len, const format[], {MySQL, Float, _}:...);
```
| Parameter | Description |
| :--- | :--- |
| `handle` | Handle whose charset `%e` uses. |
| `output` | Array that receives the text. |
| `max_len` | Size of `output`. |
| `format` | The text with specifiers (see [section 8](#8-mysql_format-specifiers)). |
| `{Float, _}:...` | One value per specifier. |

* **Returns:** the length of the text written to `output`, or `0` on error.
* **On error** the destination is emptied and an ERROR is logged: `destination size '<n>' is too small`, `trailing '%' in format string`, `invalid format specifier '%<c>'`, `invalid format specifier` (for `%*d`), `incomplete format specifier` (a `%` with a width but no letter at the end), `no value for specifier '%<c>' passed`, `format width exceeds maximum allowed`, `format precision exceeds maximum allowed`, `invalid connection handle '<id>'`.
* **Specifiers:** see [section 8](#8-mysql_format-specifiers). `%e` escapes with the charset of the handle.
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
* **Behavior:** escapes with the charset of the connection. While the handle is disconnected it uses the charset given to `mysql_set_charset`, or `latin1` when none was given.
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

## 5. Cache

A cache is the result of a query. Inside a `mysql_tquery`/`mysql_pquery` callback the result is the **active cache** and is deleted after the callback. `mysql_query` and `cache_save` give a **saved cache**, which lives until `cache_delete`.

Errors shared by the cache natives (ERROR log): `no active cache`, `active cache has no results` (the active cache holds no result), `invalid row ('<r>') or field ('<c>') index`, `invalid row index '<r>' (number of rows: '<n>')`, `field '<name>' not found`, `empty field name`.

Rows, columns and results are counted from `0`.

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

## 6. ORM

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

The query natives take the same last three parameters as `mysql_tquery`: `callback`, `format` and the values (see [Callbacks](#7-callbacks)).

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
* **Behavior:** sets every registered variable and the key to `0` (strings become empty). The variables stay registered.
* **See also:** [`orm_delvar`](#orm_delvar).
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
* `orm_select` writes the first row into the variables before the callback. With no row, the variables are unchanged and `orm_errno` is `ERROR_NO_DATA` inside the callback. A NULL field leaves an integer or float variable unchanged and writes the text `NULL` to a string variable.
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
* **See also:** [`orm_save`](#orm_save), [`orm_insert`](#orm_insert).
```pawn
gPlayer[playerid][pHealth] = 50.0;
orm_update(gPlayer[playerid][pOrm]); // UPDATE players SET ... WHERE id = ...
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

## 7. Callbacks

### Callback format specifiers

`mysql_tquery`, `mysql_pquery`, `mysql_tquery_file` and the ORM natives take a callback name, a format and the values to pass:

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

* Called in the script that sent a `mysql_tquery`, `mysql_pquery`, `mysql_tquery_file` or ORM query that failed. `callback` is the callback name given to the native (empty when none).
* Not called for `mysql_query` and `mysql_query_file`.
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

---

## 8. `mysql_format` Specifiers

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
