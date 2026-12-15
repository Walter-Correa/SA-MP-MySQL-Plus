# Migrating from SA-MP-MySQL R41-4

**SA-MP-MySQL-Plus** implements the R41-4 `a_mysql.inc` API. Scripts written for R41-4 compile against the new include without changes, and `.amx` files compiled with the R41-4 include run without recompiling. A few behaviors differ on purpose; each one is listed below with the reason.

* [1. Replacing the Files](#1-replacing-the-files)
* [2. Behavior Changes (BC-1 to BC-15)](#2-behavior-changes-bc-1-to-bc-15)
* [3. Fixes over R41-4](#3-fixes-over-r41-4)
* [4. Same as R41-4 (on purpose)](#4-same-as-r41-4-on-purpose)
* [5. Scripts Older than R41](#5-scripts-older-than-r41)
* [6. New Natives](#6-new-natives)

---

## 1. Replacing the Files

1. Stop the server.
2. Replace `plugins/mysql.dll` or `plugins/mysql.so` with the file from the archive of your platform (`plugins/` folder of the archive). On open.mp you can use the `components/` folder of the archive instead: then delete the old `plugins/mysql.dll` or `plugins/mysql.so` and remove `"mysql"` from `pawn.legacy_plugins` in `config.json`, or both plugins load together. See [Getting Started](getting-started.md#2-installation).
3. Delete `libmariadb.dll` (and `libmysql.dll` if nothing else uses it) from the server folder.
4. Delete `log-core.dll` / `log-core.so` **only if no other plugin uses it**. With the `log-core` of R41-4 loaded, the plugin writes its log lines through it, as R41-4 did; with any other `log-core` build it writes only `logs/plugins/mysql.log` (see [Getting Started](getting-started.md#7-logs)).
5. Replace `a_mysql.inc` in your include folder. Recompiling is optional: `.amx` files built with the R41-4 include keep working.

---

## 2. Behavior Changes (BC-1 to BC-15)

Each change below fixes a case where R41-4 returned wrong data, lost data silently or hid an error. The golden test compares every native with R41-4 and accepts only these differences.

| ID | Area | R41-4 | SA-MP-MySQL-Plus | Reason |
| :--- | :--- | :--- | :--- | :--- |
| **BC-1** | `mysql_format` with a destination that is too small | Returns the cut SQL as success, or leaves the old text in the destination. | Returns `0`, empties the destination and logs ERROR (`destination size '<n>' is too small`). | A cut query such as `WHERE id = 12` instead of `WHERE id = 12345` runs on the wrong row. |
| **BC-2** | `mysql_query` that fails with `use_cache = true` | Keeps the previous cache active. | Leaves no active cache. | The script would read rows of another query. |
| **BC-3** | Failure while reading the result | Counts as success with an empty cache. | Error: `OnQueryError` for `mysql_tquery`/`mysql_pquery`, return `0` and `mysql_errno` for `mysql_query`. | An empty result is not the same as "the result was lost". |
| **BC-4** | ORM query error | Silent. | Calls `OnQueryError` with the ORM callback name. | Failed saves were invisible. |
| **BC-5** | ORM float written to the database | 3 decimal places (scientific notation from 1e5). | Enough digits to read back the same float. | `123456.75` was saved as `123500` (`1.235e05`). |
| **BC-6** | First connection failed | Never connects again. | With `AUTO_RECONNECT`, connects when the database comes back. | A database that started after the game server stayed unusable until restart. |
| **BC-7** | Duplicate connection check | Same host, user and database on another port counts as a duplicate. | The port is part of the comparison. | Two databases on one host returned the same handle. |
| **BC-8** | Reading a number outside 32 bits | Returns `0` but writes garbage to the variable (`2147483648` became `2147483640`). | Returns `0` and leaves the variable unchanged. | The garbage value was used as real data. |
| **BC-9** | Callback of `mysql_tquery_file` | Not called when the last statement fails or the file is empty. | Called once at the end of the file, with the results of the statements that worked. | Scripts waiting for the callback hung. |
| **BC-10** | `%a` / `%A` in `mysql_format` | Windows: `0x1.8000000000000p+0`. | `0x1.8p+0` (the form R41-4 uses on Linux). | Same value; the Plus output is the same on both systems. |
| **BC-11** | Error texts of the client library (2002, 2005, ...) | Connector/C 3.0 texts, such as `Can't connect to MySQL server on ...`. | Connector/C 3.4 texts, such as `Can't connect to server on ...`. | Newer client library. Error **codes** are unchanged. |
| **BC-12** | `mysql_pquery` with `POOL_SIZE` `0` | Returns `0` and drops the query without a message. | Runs the query on the `mysql_tquery` connection. | The query was lost silently. |
| **BC-13** | `mysql_set_option` with an unknown option type | Returns `0` without a message. | Logs ERROR `unknown option type '<n>'`; still returns `0`. | Typos in option code were invisible. |
| **BC-14** | `SSL_CIPHER` on Windows | Passed as is to the Windows TLS layer (Schannel). | `TLSv1.2` or `TLSv1.3` alone (any letter case) selects the TLS version. A protocol name inside a list, or a cipher name Schannel does not know, logs a WARNING with the ignored names. | Schannel only takes the cipher names of its own table; this lets `SSL_CIPHER` choose the TLS version on Windows and reports what was ignored. |
| **BC-15** | `pool_size` above `32` in `mysql.ini` | Opens every requested connection (50 gives 52 connections per handle). | Uses `32` with the WARNING `pool_size '<n>' exceeds max (32); clamped to 32`. | Each pool connection is one thread in a 32-bit process. `mysql_set_option(..., POOL_SIZE, 33)` is refused in both (ERROR, returns `0`). |

---

## 3. Fixes over R41-4

These are R41-4 bugs fixed without changing anything that worked.

| Area | R41-4 | SA-MP-MySQL-Plus |
| :--- | :--- | :--- |
| `DELIMITER` in `mysql_tquery_file` / `mysql_query_file` | The `DELIMITER` line is sent to the database and the file stops with error 1064, so dumps with procedures or triggers (mysqldump, phpMyAdmin) fail. | `DELIMITER` lines are handled like the `mysql` client does; procedures, triggers and the statements after them run. |
| Last statement of a SQL file without `;` | `mysql_query_file` skips it. | It runs. |
| `#` and `;` inside a `mysql.ini` value | The value is cut at `#`/`;`, so a password such as `p#ss;word` fails with 1045. | `#`/`;` start a comment only after a space or tab; a value in double quotes is kept literally. |
| UTF-8 BOM and empty `password =` in `mysql.ini` | The connection fails. | Both are accepted (`no password specified; connecting without a password` WARNING for the empty password). |
| `localhost` on Linux | Uses one fixed socket path and fails when the server keeps its socket elsewhere. | Looks for the socket in `/run/mysqld/mysqld.sock`, `/var/run/mysqld/mysqld.sock`, `/var/lib/mysql/mysql.sock` and `/tmp/mysql.sock`; with none of them, connects over TCP to `127.0.0.1`. With a socket, `server_port` is not used (like the `mysql` client); use `127.0.0.1` to choose the port. |
| `mysql_escape_string` while disconnected | Fails (returns `-1`), even after `mysql_set_charset`. | Escapes with the charset given to `mysql_set_charset` (which returns `0` while disconnected) and applies that charset when the connection comes back. |
| Accounts with `caching_sha2_password` (the default login method of MySQL 8.0 and newer) | The connection fails with `2059` `Plugin caching_sha2_password could not be loaded`. | The login method is built in; the account connects. |
| `%*d` and `%.*f` in `mysql_format` | The server crashes. | Refused with an ERROR; the destination is emptied. |
| `%` at the end of a `mysql_format` format | Dropped without a message. | Refused with an ERROR; the destination is emptied. |
| Negative `max_len` in `mysql_escape_string`, `mysql_get_charset`, `cache_get_field_name`, `orm_addvar_string` | Accepted as if it were a large size. | Refused with an ERROR. |
| ORM float that is NaN or infinite | Sent as `nan`, which the database rejects (error 1366). | Sent as `0` with a WARNING. |
| ORM instance of a script that unloaded (`gmx`, filterscript unload) | Kept, still linked to the variables of the unloaded script. | Destroyed when the script unloads, unless its variables belong to another script that is still loaded. |

---

## 4. Same as R41-4 (on purpose)

These were checked against R41-4 and kept, because scripts depend on them:

* `mysql_connect` returns a valid handle even when the connection fails; check `mysql_errno`.
* `mysql_query` does not call `OnQueryError`; check its return value and `mysql_errno`. The optional `SYNC_QUERY_ERROR_CALLBACK` changes it.
* `mysql_tquery` keeps the order of queries and callbacks on one handle; `mysql_pquery` does not.
* ORM callbacks have no active cache; after the callback of a query the active cache is unset.
* Ids of handles, caches, options and ORM instances: the lowest free id starting at `1`.
* Log levels `NONE = 0`, `DEBUG = 1`, `INFO = 2`, `WARNING = 4`, `ERROR = 8`; the default is `ERROR | WARNING`.
* A query from a script that is not loaded by the server (for example a PawnPlus `amx_forked` copy) still runs and its callback is dropped. The plugin logs the WARNING `callback '<name>' ignored: calling AMX is not a loaded script` when the query is sent; R41-4 logs `CCallback::Execute - invalid AMX instance` when the answer arrives. ORM calls from such a script are refused.
* Bytes `0x80` to `0xFF` in strings returned to Pawn arrive as `128` to `255` on SA-MP 0.3.7-R3 and open.mp for Windows, the same as in R41-4: both plugins write the text with the server's `amx_SetString`.

---

## 5. Scripts Older than R41

SA-MP-MySQL-Plus speaks only the R41 API. Scripts for R39 or R40 must be migrated first, the same way they would be for R41-4: `MySQL:` tags on handles, `mysql_tquery`/`mysql_pquery` instead of `mysql_function_query`, the `cache_get_value*` natives instead of `cache_get_field_content*`/`cache_get_row*`, and `cache_delete` for saved results.

---

## 6. New Natives

The include also declares natives that R41-4 does not have. They are optional and change nothing in a script that does not use them. Each one is described in the [API Reference](api-reference.md).

* **[Statements with `?` parameters](api-reference.md#4-statements-with-parameters):** `mysql_stmt_create`, `mysql_stmt_create_file`, `mysql_stmt_destroy`, `mysql_stmt_bind`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_stmt_query`.
* **[Transactions](api-reference.md#5-transactions):** `mysql_transaction_create`, `mysql_transaction_add`, `mysql_transaction_add_stmt`, `mysql_transaction_commit`, `mysql_transaction_destroy`.
* **[Values as return values](api-reference.md#values-as-return-values):** `cache_get_rows`, `cache_get_int`, `cache_get_float`, `cache_get_bool`, `cache_get_string`, `cache_get_string_length`, `cache_is_null`.
* **[ORM](api-reference.md#8-orm):** `orm_setnull` (a column that can be NULL) and `orm_update_columns` (save only some columns).
* **[Connections](api-reference.md#2-connections-and-options):** `mysql_is_connected`, `mysql_get_statistic`, `mysql_destroy_options`, the global options `SLOW_QUERY_MS`, `SYNC_QUERY_TIMEOUT_MS` and `SYNC_QUERY_ERROR_CALLBACK`, and the callback [`OnMySQLConnectionChange`](api-reference.md#onmysqlconnectionchange).

If the compiler says that a symbol such as `cache_get_int` is already defined, your script has its own function with that name: rename it.
