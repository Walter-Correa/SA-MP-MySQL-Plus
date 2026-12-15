# Troubleshooting

* [1. Where to Look](#1-where-to-look)
* [2. Connection Errors](#2-connection-errors)
* [3. Query Errors](#3-query-errors)
* [4. Common Problems](#4-common-problems)

---

## 1. Where to Look

* `logs/plugins/mysql.log` has every message of the levels enabled with `mysql_log` (default `ERROR | WARNING`). `logs/errors.log` and `logs/warnings.log` get the errors and warnings with the prefix `[plugins/mysql]`. See [Getting Started](getting-started.md#7-logs).
* `mysql_log(ALL)` adds INFO and DEBUG lines: every native call with its parameters and return value, and every query with its time. Use it while looking for a problem, then go back to `ERROR | WARNING`.
* Right after `mysql_connect`, `mysql_errno(handle)` tells whether the connection worked (`0`).
* Failed background queries (`mysql_tquery`, `mysql_pquery`, statements, transactions, SQL files, ORM) call `OnQueryError(errorid, error[], callback[], query[], handle)`.

---

## 2. Connection Errors

The log line is `establishing connection to MySQL database failed (handle <id>, <native> connection): #<code> '<message>'`, followed by when the plugin tries again. With `AUTO_RECONNECT` on (the default), the plugin keeps trying and logs `connection to the MySQL server restored` when it works. `mysql_errno` returns the code.

| Code | Message | Cause and fix |
| :--- | :--- | :--- |
| `2002` | `Can't connect to server on '127.0.0.1' (10061)` | Nothing listens on that host and port: the database is not running, the port is wrong, or a firewall blocks it. A host that does not answer at all gives the same code after the connect limit (10 s for the first connection, 5 s for a reconnect). |
| `2005` | `Unknown server host '<host>' (11001)` | The host name cannot be resolved. Check the name or use the IP address. |
| `2013` | `Lost connection to server at 'handshake: reading initial communication packet'` | Something accepted the TCP connection but no database answered: another program on that port, a proxy, or a host that stopped answering. |
| `2026` | `TLS/SSL error: ...` | A TLS problem: untrusted or expired certificate, host name not in the certificate, a database without TLS while `SSL_ENABLE` is on, or a missing certificate file (`SSL file does not exist: '<path>'`). See [TLS](tls.md). |
| `1040` | `Too many connections` | The database reached `max_connections`. Each handle uses `POOL_SIZE + 2` connections. |
| `1044` | `Access denied for user '<user>'@'<host>' to database '<db>'` | The user has no rights on that database. `GRANT ALL ON <db>.* TO ...`. |
| `1045` | `Access denied for user '<user>'@'<host>' (using password: YES)` | Wrong user or password. Also an account created with `REQUIRE SSL` while `SSL_ENABLE` is off, or `REQUIRE X509` without a client certificate. |
| `1049` | `Unknown database '<db>'` | The database does not exist. Create it or fix the name. |
| `1130` | `Host '<name>' is not allowed to connect to this MariaDB server` | The database has no account for the address of the game server. Create the user for that address (or `'%'`). |
| `3159` | `Connections using insecure transport are prohibited while --require_secure_transport=ON.` | The database requires TLS: turn on `SSL_ENABLE`. |
| `3118` | `Access denied for user '<user>'@'<host>'. Account is locked.` | `ALTER USER ... ACCOUNT UNLOCK`. |
| `1862` | `Your password has expired. ...` | Set a new password for the account with a database client. |
| `2019` | `Can't initialize character set ...` | `mysql_set_charset` got a name that is not a known charset; `mysql_set_charset` returns `0`. Use a charset name such as `utf8mb4`. |
| `1105` | `Plugin auth_gssapi_client could not be loaded: ...` | The account uses a login method that the plugin does not include (`gssapi`, `dialog`, `mysql_clear_password`). Use `mysql_native_password`, `caching_sha2_password`, `sha256_password`, `ed25519` or `parsec`. |
| `2061` | `Couldn't read RSA public key from server` | The account uses `caching_sha2_password`, the connection has no TLS, the database has no cached password for the account (first login after a restart or `FLUSH PRIVILEGES`), and the database cannot send its RSA public key because it has no RSA key files (the database log shows `Authentication requires either RSA keys or SSL encryption`). Turn on `SSL_ENABLE`, or let the database create its RSA keys (`caching_sha2_password_auto_generate_rsa_keys`, on by default). |

Other codes:

* `2003` does not come from this plugin: its client library reports a refused or unreachable TCP connection as `2002` (above), over IPv4 and IPv6 and for a host that does not answer. R41-4 also gives `2002` in these cases.
* `2059` does not come from this plugin either: a login method that it does not include gives `1105` (above) or the error that the database sends. R41-4 gives `2059` (`Plugin caching_sha2_password could not be loaded`) for every account that uses `caching_sha2_password`, the default login method of MySQL 8.0 and newer; this plugin includes that login method.

Errors `1044`, `1045`, `1049`, `1130`, `1698` and `2026` are retried only every 30 seconds, because trying again does not fix them; see [Connection Behavior](connection-behavior.md#3-lost-connections-and-reconnecting).

---

## 3. Query Errors

The log line is `error #<code> while executing query "<query>": <message>`.

| Code | Message | Cause and fix |
| :--- | :--- | :--- |
| `2006` | `Server has gone away` | The connection was lost before the query was sent and could not be opened again (the database is down). The query was not run. |
| `2013` | `Lost connection to server during query` | The connection was lost after the query was sent. The plugin does not send it again, because the database may have run it. |
| `2013` | `no answer from the database in <ms> ms (SYNC_QUERY_TIMEOUT_MS); ...` | A synchronous query reached the limit set with `SYNC_QUERY_TIMEOUT_MS`. Use `mysql_tquery`, make the query faster (an index on the column in `WHERE`) or raise the limit. The database may have finished it. |
| `1064` | `You have an error in your SQL syntax; ...` | Check the text built by `mysql_format`. Use `%e` for every string from players. |
| `1146` | `Table '<db>.<table>' doesn't exist` | Wrong table or database name. |
| `1153` | `Got a packet bigger than 'max_allowed_packet' bytes` | The query is larger than `max_allowed_packet` of the database. |
| `1213` | `Deadlock found when trying to get lock; try restarting transaction` | Two connections locked the same rows in a different order. A transaction sent with `mysql_transaction_commit` is repeated by the plugin; a single query is not. |
| `2000` | `this statement ended the transaction by itself, so it and the ones before it are already saved` | A query of the transaction, such as a `CALL`, ran a `COMMIT` or changed a table. Take it out of the transaction. |
| `2013` on `COMMIT` | In the log: `the connection was lost during COMMIT: the database may or may not have saved the transaction` | Check the data before sending the transaction again. |

---

## 4. Common Problems

| Problem | Check |
| :--- | :--- |
| `mysql_connect` returned a handle but nothing works | The handle is returned even when the connection fails. Check `mysql_errno(handle)` right after connecting. |
| The callback is never called | The query failed (see `OnQueryError` and the log); the callback name is wrong (`callback "<name>" does not exist`); the format does not match the values (`parameter count does not match format specifier length`); or the script unloaded before the answer (INFO `Discarding callback ...`). |
| `no active cache` | A cache native was called outside a query callback, after `cache_delete`, after a query that failed, or after `mysql_query(..., false)`, which gives no cache. |
| `value 'NULL' is not a number` | The field is NULL. Check with `cache_is_value_null` or use `IFNULL(column, 0)` in the query. |
| `duplicate connection detected` after `gmx` | The gamemode did not call `mysql_close` in `OnGameModeExit`. |
| `duplicate connection detected` at startup | Two scripts (the gamemode and a filterscript, for example) connect with the same host, user, database and port, and share one handle. Do not call `mysql_close` in one of them while the other still uses it, or set `DUPLICATE_CONNECTIONS` to `true` so that each script gets its own. |
| `connection to the MySQL server restored` | The database was unreachable for the time shown and the plugin connected again. The queries that failed in that time went to `OnQueryError`. |
| `the MySQL server closed an idle connection` | Not a problem: the database closed a connection that had nothing to do (`wait_timeout`, 8 hours by default) and the plugin opened it again. INFO line, shown only with `mysql_log(INFO)`, unless the script had changed that connection with `SET` or similar. |
| The server stops for a few seconds | A synchronous native (`mysql_query`, `mysql_stmt_query`, `mysql_query_file`, `mysql_connect`) waited for the database. `SYNC_QUERY_TIMEOUT_MS` limits that wait. See [Connection Behavior](connection-behavior.md#5-when-the-server-thread-waits). |
| `transaction saved only in part: ...` in the log | A query of a transaction written by the script (`BEGIN` ... `COMMIT`) failed and the others were saved. The line shows the first query that failed. Use [`mysql_transaction_commit`](api-reference.md#5-transactions), which saves all or nothing. |
| `<n> caches are saved at the same time and use memory until cache_delete` in the log | Results of `mysql_query` or `cache_save` are not deleted. Put a `cache_delete` after the script line in the message, or use `mysql_query(..., false)` when you do not read the result. |
| `SA-MP-MySQL-Plus is already active in this process (do not load in both plugins/ and components/). Skipping duplicate instance.` | The plugin was loaded twice on open.mp. Load it from one folder only. |
| `Tried to register native which is already registered: mysql_...` | R41-4 is still loaded next to the open.mp component. Remove `"mysql"` from `pawn.legacy_plugins` in `config.json` and delete the old `plugins/mysql.dll` or `plugins/mysql.so`. |
| Accented letters come back wrong | After connecting, call `mysql_set_charset` with the charset of the text your players type, such as `latin1`, `cp1250` or `cp1251` ([FAQ 34](faq.md#34-which-charset-should-i-use)). |
| A `mysql.ini` password with `#` or `;` fails | Put the value in double quotes, or have a space before a comment. See [Getting Started](getting-started.md#6-the-mysqlini-file). |
| `errors.log` and `warnings.log` are empty after a restart | Without `log-core`, the plugin empties them when it starts. With the `log-core` of R41-4 loaded, `log-core` writes them. |
