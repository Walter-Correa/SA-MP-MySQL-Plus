# FAQ

Short answers to common questions, with links to the pages that have the details.

* [Installing and Loading](#installing-and-loading)
* [Connecting](#connecting)
* [Queries and Callbacks](#queries-and-callbacks)
* [Cache and Values](#cache-and-values)
* [Formatting and Charsets](#formatting-and-charsets)
* [ORM](#orm)
* [SQL Files](#sql-files)
* [Logs](#logs)
* [Other](#other)

---

## Installing and Loading

### 1. Linux says a library is missing (`libz.so.1`, `libmysqlclient.so.18`, `GLIBCXX_...`)
`mysql.so` needs no database client package, no `log-core.so` and no C++ runtime: the build is refused if it depends on anything other than `libc`, `libm`, `libdl`, `libpthread`, `librt` and `ld-linux`. It needs glibc 2.17 or newer. On a 64-bit Linux, install the 32-bit C library of your distribution (for example `libc6:i386`), because the server is 32-bit.

### 2. "Plugin failed to load", "Function not registered" or "Run time error 19"
* Load one MySQL plugin only. Remove any other `mysql` entry from `plugins` (SA-MP) or from `components/`/`plugins/` (open.mp).
* Check the server log for ` >> plugin.mysql: SA-MP-MySQL-Plus v1.2.1 successfully loaded.`. Without that line the plugin did not load, so its natives are missing for every script.
* Use the `a_mysql.inc` of this release. A script compiled with the R41-4 include also runs.

### 3. Which old files do I delete?
`libmariadb.dll` and `libmysql.dll`. Delete `log-core.dll`/`log-core.so` only if no other plugin uses it; SA-MP-MySQL-Plus does not need it and works next to it. See [Getting Started](getting-started.md#3-old-files-from-r41-4).

### 4. My script was written for R39, R40 or older
SA-MP-MySQL-Plus speaks the R41 API. Migrate first: `MySQL:` handles, `mysql_tquery`/`mysql_pquery` instead of `mysql_function_query`, `cache_get_value*` instead of the old row/field natives, and `cache_delete` for saved results. See [Migrating](migrating-from-r41-4.md#5-scripts-older-than-r41).

### 5. sampctl
Add `Walter-Correa/SA-MP-MySQL-Plus` to the dependencies of your `pawn.json`; sampctl downloads the archive of your platform and installs the include and the plugin from `plugins/`. sampctl 1.17.0 reads the `pawn.json` of this repository, and the Windows archive has the paths that its `resources` name. See [Getting Started](getting-started.md#24-sampctl).

### 6. Which systems are supported?
Windows (32-bit plugin, built for the Windows 7 API level; tested on Windows 11) and Linux x86 (32-bit). There is no ARM build.

---

## Connecting

### 7. What does connection error N mean?
See the table in [Troubleshooting](troubleshooting.md#2-connection-errors). The number in parentheses at the end of a `2002` message is the system error: `10061` means the port refused the connection, `138` means it timed out.

### 8. `mysql_connect` returned a handle but nothing works
The handle is returned even when the connection failed. Check `mysql_errno(handle)` right after connecting and stop the gamemode if it is not `0`. Never treat a failed query as "account not found".

### 9. `localhost` or `127.0.0.1` on Linux?
`localhost` uses the database socket file when one of the usual paths exists, and then `server_port` is ignored; otherwise it connects to `127.0.0.1` over TCP. Use `127.0.0.1` to force TCP and a port. See [Connection Behavior](connection-behavior.md#8-host-names-and-localhost).

### 10. Where does `mysql.ini` go and what can it contain?
In the server root folder, next to `server.cfg`. Keys, comments, quotes, BOM and empty passwords are explained in [Getting Started](getting-started.md#6-the-mysqlini-file). The password is plain text: keep the file away from anything players or a repository can read.

### 11. How do I use TLS?
`SSL_ENABLE` plus `SSL_CA_FILE` with the CA that signed the database certificate. Relative paths start at the server folder. On Windows, leave `SSL_CIPHER` empty or set `TLSv1.2`/`TLSv1.3` alone; TLS 1.3 was tested on Windows 11. A database with `require_secure_transport=ON` refuses the plugin without TLS (error `3159`). See [TLS](tls.md).

### 12. Does it work with MySQL 8 and new MariaDB versions?
Yes. The login methods `caching_sha2_password` (with and without TLS), `sha256_password`, `mysql_native_password`, `ed25519` and `parsec` were tested, and the golden test passed on MySQL 5.7 to 9.7 and MariaDB 10.4 to 12.3. See [TLS](tls.md#6-require_secure_transport-and-login-methods) and [Under the Hood](under-the-hood.md#5-tested-databases-and-servers).

### 13. Queries stopped after the database was idle or the network dropped
With `AUTO_RECONNECT` (default) the plugin finds a closed connection before sending a query and reconnects. A query is sent again only when it never reached the database; a query lost after it was sent (`2013`) is not repeated. While the database is down, queries fail at once and the plugin retries in the background. See [Connection Behavior](connection-behavior.md#3-lost-connections-and-reconnecting).

### 14. I changed the system date or time
The plugin's timeouts and retry delays use a clock that does not follow the system date; only the time written in the log does.

In a test, the date seen by the server was moved back 1 hour, forward 1 day and back 1 year while it ran: every `mysql_query`, `mysql_tquery` and `mysql_pquery` was answered within a few milliseconds, as before the change.

---

## Queries and Callbacks

### 15. `mysql_tquery`, `mysql_pquery` or `mysql_query`?
* `mysql_tquery`: one background connection per handle; queries and callbacks keep their order.
* `mysql_pquery`: the pool connections; faster for many independent queries, no order.
* `mysql_query`: the server thread waits for the answer. Avoid it in gameplay code.

See [API Reference](api-reference.md#3-queries).

### 16. My `SET`, `@variable`, `LAST_INSERT_ID()` or temporary table disappeared
Each kind of query runs on a different connection (main, query connection, pool). Session state — an open transaction, `SET NAMES`, user variables, `LAST_INSERT_ID()`, temporary tables, `PREPARE` — exists only on the connection that created it, and is lost when that connection reconnects. Use `cache_insert_id()` in the callback instead of `LAST_INSERT_ID()`.

### 17. How do I run a transaction?
Use `mysql_transaction_create`, `mysql_transaction_add` and `mysql_transaction_commit` ([API Reference](api-reference.md#5-transactions)): the queries are saved together or not at all, and the callback says which.

The R41-4 way also works: send `START TRANSACTION`, the changes and `COMMIT` with `mysql_tquery` on the same handle. It has no automatic `ROLLBACK`, so after an error the later queries are still saved; the plugin logs the WARNING `transaction saved only in part: ...` when that happens. Do not use `mysql_pquery` for it and do not mix in `mysql_query`, which use other connections.

### 18. My callback did not run
* The query failed: the callback is skipped and `OnQueryError` is called instead. There are two exceptions: `mysql_tquery_file` runs its callback once at the end of the file, and `mysql_transaction_commit` runs it with `success` `false`.
* `mysql_query`, `mysql_stmt_query` and `mysql_query_file` call `OnQueryError` only after `mysql_global_options(SYNC_QUERY_ERROR_CALLBACK, true)`; otherwise check the return value and `mysql_errno`.
* A failed ORM query calls `OnQueryError` with the ORM callback name; the ORM callback is skipped.
* `OnQueryError` receives the callback name and the query text, not the callback parameters. To know the player, put it in the query, for example `... /* playerid=%d */`.

### 19. The callback name has a typo
The query is not sent; the native returns `0` and logs `callback error: callback "<name>" does not exist`.

### 20. Players log into the wrong account
A player can leave, and another player can take the same `playerid`, before the callback arrives. Keep a counter per `playerid` that changes on every connect, pass it to the callback (`"dd", playerid, g_RaceCheck[playerid]`) and ignore the callback when it no longer matches. Callback values are copied when the query is sent (except `r`, which is read when the callback runs).

### 21. `gmx`, unloading scripts and `OnGameModeExit`
Call `mysql_close` in `OnGameModeExit`. It waits up to 10 seconds for the queries already sent, including those sent in `OnGameModeExit`. Callbacks of a script that unloaded are skipped. Handles and saved caches are not closed for you.

### 22. PawnPlus `amx_forked`
A query sent from a forked AMX runs, but its callback is dropped with the WARNING `callback '<name>' ignored: calling AMX is not a loaded script`, because the fork is not a script loaded by the server. ORM calls from it are refused. Send the query from the main script when you need the callback.

With PawnPlus 1.5.3 on SA-MP 0.3.7-R3 and open.mp (component and legacy plugin, in both load orders), the plugin gives the same results as R41-4: a task completed from a query callback, `wait_ms` inside a query or ORM callback (after the wait the cache is gone, as in R41-4: save it with `cache_save` first), and `mysql_query` with its cache inside `amx_forked`. R41-4 also drops the callback of a forked query; it logs `CCallback::Execute - invalid AMX instance` when the answer arrives.

### 23. Queries are slow or the queue does not move
* `mysql_unprocessed_queries(handle)` shows how many queries wait.
* `mysql_global_options(SLOW_QUERY_MS, 200)` writes a WARNING for each query that takes 200 ms or more, with the script line that sent it (compile the script with `-d3`).
* `mysql_get_statistic` gives the number of queries, the average and slowest time, and how long the server stood still for synchronous queries.
* `SHOW PROCESSLIST` on the database shows what is running; a transaction left open blocks other queries on the same rows.
* `1040` means the database ran out of connections: each handle uses `POOL_SIZE + 2`.
* `mysql_log(ALL)` writes a line per native call and per query; use it only while looking for a problem.

### 24. Can I limit how long a query runs?
For `mysql_query` and the other synchronous calls, yes: `mysql_global_options(SYNC_QUERY_TIMEOUT_MS, 3000)` makes the call fail with error `2013` after 3 seconds, so the server does not stay frozen. The database may still finish the query.

Background queries have no limit in the plugin, because they do not stop the server. The database can stop a query by itself: on MySQL, `SELECT /*+ MAX_EXECUTION_TIME(1000) */ ...` (milliseconds); on MariaDB, `SET STATEMENT max_statement_time=1 FOR SELECT ...` (seconds), which fails with error `1969`.

---

## Cache and Values

### 25. The values I read belong to another query
There is one active cache for the whole server. `mysql_query` with `use_cache = true` (the default) inside a callback replaces the callback's cache, even for another handle. Use `mysql_query(..., false)` when you do not need the result, or save the callback cache with `cache_save` and switch with `cache_set_active`. Every cache from `mysql_query` or `cache_save` stays in memory until `cache_delete`; with 1000 of them saved at once, the log shows a WARNING with the script line that saved most of them.

### 26. `no active cache`, `invalid row index` or cache id `0`
* `no active cache`: a cache native ran outside a query callback, after `cache_delete`, after a query that failed, or after `mysql_query(..., false)`, which gives no cache.
* `invalid row index '<r>' (number of rows: '<n>')`: rows start at `0`; check `cache_num_rows()` first.
* `mysql_query` returns `0` on error and with `use_cache = false`.

### 27. `cache_get_value_int` asks for three arguments
It is `cache_get_value_int(row, "column", variable)`. It writes the value into `variable` and returns `1` on success, not the value. To get the value as the return value, use `cache_get_int(row, "column")`.

### 28. `field '<name>' not found`
Column names are matched exactly, including letter case. Give computed columns a name (`SELECT COUNT(*) AS total`). Quote column names with backticks; `'name'` in single quotes is a text value, not a column.

### 29. BIGINT, float and NULL
* A number that does not fit in 32 bits makes `cache_get_value_*_int` fail and leaves the variable unchanged; read it as a string.
* NULL: the string natives write the text `NULL`; the integer and float natives log `value 'NULL' is not a number`, return `0` and leave the variable unchanged. Check with `cache_is_value_null`, or use `IFNULL(column, 0)` in the query. `cache_get_int`, `cache_get_float`, `cache_get_bool` and `cache_get_string` give a default value for NULL.

### 30. Strings inside enums and packed strings
The plugin writes at most `max_len` cells and never past the end of the script memory, but it cannot know the size of an array inside an enum. Pass the real size yourself, for example `cache_get_value_name(0, "name", g_Player[playerid][pName], 24)`.

### 31. Do characters above 127 come back negative?
Not on SA-MP 0.3.7-R3 and open.mp for Windows: bytes `0x80` to `0xFF` read from a result arrive in Pawn as `128` to `255`, the same as in R41-4. The plugin writes the text with the server's own `amx_SetString`, so the server decides the cell value. Compare with `& 0xFF` when you need the byte value on any server.

---

## Formatting and Charsets

### 32. How safe is `mysql_format`?
* `%e` escapes the text with the charset of the connection. Use it for every string that comes from a player.
* An escaped string can be twice as long as the original; size the destination for that (`2 * length + 1`).
* `%` and `_` are not escaped by `%e`: inside `LIKE` they still work as wildcards.
* `MULTI_STATEMENTS` lets one query run several statements, which makes an injection worse; leave it off unless you need it.
* `max_len` must be the real size of the destination. A destination that is too small fails the whole call (nothing is cut).
* A statement with `?` parameters ([`mysql_stmt_create`](api-reference.md#4-statements-with-parameters)) does the escaping and the quotes for you and needs no destination array.

### 33. The query in the log has garbage in it
The log shows the query text as the script passed it to the native, so the garbage was already in that text. The plugin does not change the text: 100,000 mixed queries on SA-MP and 100,000 on open.mp (`mysql_tquery`, `mysql_pquery`, `mysql_query` and ORM, with bytes `0x01` to `0xFF`) reached the database with no changed byte.

### 34. Which charset should I use?
The charset of the text your players type. The database names are: `latin1` (Windows cp1252, Western Europe), `cp1250` (Central Europe), `cp1251` (Cyrillic), `latin5` (Turkish), `utf8mb4` (UTF-8). Give `mysql_set_charset` a charset name, not a collation name; it applies to every connection of the handle. A `SET NAMES` sent with `mysql_query` changes only the main connection of the handle: `%e` and `mysql_escape_string` follow it, because they escape with that connection, as in R41-4, while the connections of `mysql_tquery` and `mysql_pquery` keep the old charset. Use `mysql_set_charset` instead.

---

## ORM

### 35. How does the key work?
Call `orm_setkey` after adding the variables. The key column is the `WHERE` of select, update and delete. It is left out of `INSERT`, and after an insert it receives the new `AUTO_INCREMENT` id. `orm_save` inserts when the key variable is `0` and updates otherwise.

### 36. Can the ORM write NULL?
Yes, for the columns that you choose with [`orm_setnull`](api-reference.md#orm_setnull). One value of the variable stands for NULL, when saving and when loading: `orm_setnull(orm, "faction_id", -1)`. For a string column it is the empty text: `orm_setnull(orm, "clan")`.

Without it the ORM works as in R41-4: it never writes NULL, and when reading, a NULL leaves an integer or float variable unchanged and writes `NULL` into a string variable.

### 37. How do I see ORM errors?
A failed ORM query calls `OnQueryError` with the ORM callback name and skips the ORM callback. `orm_errno` only says whether an `orm_select`/`orm_load` found a row (`ERROR_NO_DATA` inside its callback); it does not report SQL errors.

### 38. `invalid orm id`
The ORM was destroyed (by `orm_destroy` or because its script unloaded). Set your variable to `MYSQL_INVALID_ORM` after `orm_destroy`. Ids are reused: a new ORM gets the lowest free id.

---

## SQL Files

### 39. `mysql_tquery_file` and `mysql_query_file`
The path is relative to `scriptfiles/`, and `..` is refused. Dumps from mysqldump and phpMyAdmin work, including `DELIMITER` blocks for procedures and triggers. The files take no parameters; build such queries with `mysql_format`.

---

## Logs

### 40. Where is the log and how do I read it?
`logs/plugins/mysql.log`, plus `logs/errors.log` and `logs/warnings.log`. `mysql_log(ERROR | WARNING)` is the default; `ALL` adds a line per native call and query. The script file and line appear at the end of each line when the script was compiled with debug information (`-d3`). The time format comes from `logtimeformat` in `server.cfg` (SA-MP) or `logging.timestamp_format` (open.mp); an invalid format logs a WARNING and falls back to `%x %X`. See [Getting Started](getting-started.md#7-logs).

---

## Other

### 41. `mysql_stat` and error texts
`mysql_stat` reports the status of the whole database server, not of the handle. Error texts of the database come from the database in its own message language (`lc_messages`).

### 42. Can several scripts use one handle?
Yes. Handles belong to the server, not to a script: a filterscript can use the handle opened by the gamemode. A second `mysql_connect` with the same host, user, database and port returns the existing handle unless `mysql_global_options(DUPLICATE_CONNECTIONS, true)`.

### 43. How many threads and connections does a handle use?
`POOL_SIZE + 2` database connections and `POOL_SIZE + 1` threads. `POOL_SIZE` is `2` by default and at most `32`; in `mysql.ini` a larger value is lowered to `32` with a WARNING. See [Connection Behavior](connection-behavior.md#6-pool-size).

### 44. Does `mysql_init_options` use memory every time?
Yes, a little. Every call creates a new option set that stays in memory until `mysql_destroy_options` or until the plugin unloads (R41-4 has no native that destroys one); in the tests each set added about 0.2 KB to the server. Create the options once when the script starts (for example in `OnGameModeInit`) and reuse the id, or call `mysql_destroy_options` right after `mysql_connect`; calling it before every connection, for example once per player, makes the sets add up. When 1000 option sets exist at the same time, the plugin logs one WARNING. See [API Reference](api-reference.md#mysql_init_options).
