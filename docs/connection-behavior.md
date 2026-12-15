# Connection Behavior

How **SA-MP-MySQL-Plus** opens, checks, loses and reopens connections, and when the server thread can wait for the database.

* [1. Connections of a Handle](#1-connections-of-a-handle)
* [2. Before Each Query](#2-before-each-query)
* [3. Lost Connections and Reconnecting](#3-lost-connections-and-reconnecting)
* [4. Timeouts and Keepalive](#4-timeouts-and-keepalive)
* [5. When the Server Thread Waits](#5-when-the-server-thread-waits)
* [6. Pool Size](#6-pool-size)
* [7. Closing, gmx and Shutdown](#7-closing-gmx-and-shutdown)
* [8. Host Names and localhost](#8-host-names-and-localhost)

---

## 1. Connections of a Handle

Each handle opened by `mysql_connect` or `mysql_connect_file` has `POOL_SIZE + 2` connections to the database, each with its own thread except the first:

| Connection | Used by | Thread |
| :--- | :--- | :--- |
| Main connection | `mysql_query`, `mysql_stmt_query`, `mysql_query_file`, `mysql_set_charset`, `mysql_get_charset`, `mysql_stat` | the server thread |
| Query connection | `mysql_tquery`, `mysql_stmt_tquery`, `mysql_tquery_file`, transactions, ORM queries | one background thread; queries and callbacks keep their order |
| Pool connections (`POOL_SIZE`, default `2`) | `mysql_pquery`, `mysql_stmt_pquery` | one background thread each; no order between queries |

`mysql_pquery` and `mysql_stmt_pquery` send each query to the connected pool connection with the fewest waiting queries (to the pool connection with the fewest waiting queries when none is connected). With `POOL_SIZE` `0` they use the query connection.

Callbacks always run in the server thread, on the next server tick after the answer arrives.

---

## 2. Before Each Query

Before a query is sent on a connection that was idle, the plugin checks its socket without waiting (`WSAPoll` on Windows, `poll` on Linux, timeout `0`):

* Socket quiet: the query is sent.
* Socket readable or in error (the database closed the connection, for example `wait_timeout`, `KILL` or a restart): the plugin sends a ping with a 5-second limit. If the ping fails with an error and `AUTO_RECONNECT` is on and no transaction is open, the plugin reconnects and then sends the query.
* Ping without an answer after 5 seconds (the host stopped answering): the query fails and the connection is reopened by the retries described in [section 3](#3-lost-connections-and-reconnecting).

The check is skipped when the last successful answer on that connection arrived less than 0.25 ms ago, as in a loop of queries or a full queue. If the database closes the connection in that gap, the query can fail with `2013`, the same as a query that is running when the connection is closed.

The check is one system call per checked query; its cost is measured in [Under the Hood](under-the-hood.md#3-cost-of-the-socket-check).

The `mysql_tquery` connection is also checked every 5 seconds while it has nothing to do, so a database that stopped is noticed, and the connection opened again, without waiting for the next query. When the database closes the idle connection (`wait_timeout`, 8 hours by default), the plugin opens it again at once and logs only an INFO line, because no query failed ([section 3](#3-lost-connections-and-reconnecting)).

---

## 3. Lost Connections and Reconnecting

With `AUTO_RECONNECT` on (the default):

| Case | What happens |
| :--- | :--- |
| Sending the query fails with `2006` or `4031` and no transaction is open | One immediate reconnect and the query is sent again. |
| Error `2013`, or any error after the query reached the database | Not sent again: the database may have run it. The error goes to `OnQueryError` (or `mysql_errno` for `mysql_query`). |
| A transaction opened with `START TRANSACTION` was open when the connection was lost | The next query on that connection is not sent and fails with the error, so it does not run outside the transaction. |
| The database is down | The background threads try again after 1, 2, 4 and then every 5 seconds. Between tries, queries fail at once with the last error instead of waiting. |
| The error is `1044`, `1045`, `1049`, `1130`, `1698` or `2026` (wrong user, password, database, host permission or TLS) | The next try waits 30 seconds, because trying again does not fix it. |
| The first connection failed | The handle keeps trying in the background and works when the database comes up (BC-6 in [Migrating from R41-4](migrating-from-r41-4.md#2-behavior-changes-bc-1-to-bc-15)). |

Each connection of a handle (`mysql_query`, `mysql_tquery` and each `mysql_pquery` one) reconnects on its own, so the log lines name it, such as `(handle 1, mysql_tquery connection)`:

| What happened | Log |
| :--- | :--- |
| The connection failed | ERROR `establishing connection to MySQL database failed (...): #<code> '<message>'; the plugin keeps trying in the background (next try in <n> s) and logs when the connection is back`, once per outage. |
| It came back after that error, or after a query failed because of the loss | WARNING `connection to the MySQL server restored (...) after <time> without it`. A first connection that failed and then worked logs `connected to the MySQL server (...) after <time> of retries`. |
| The database closed an idle connection and the plugin opened it again before a query needed it | INFO `the MySQL server closed an idle connection (...) (wait_timeout, KILL or a restart) and the plugin opened it again in <time>; no query failed`. Nothing to do. |

The charset set with `mysql_set_charset` is applied again on the new connection. What the script changed on the old one with `SET` (user variables, `SET NAMES`, `SET autocommit`...), `USE`, `LOCK TABLES`, `PREPARE` or `CREATE TEMPORARY TABLE` is not: after such a query, the reconnect line ends with `... is gone and must be sent again`, and the idle case becomes a WARNING. User variables set inside a `SELECT` (`@var :=`) are not noticed.

With `AUTO_RECONNECT` off, a lost connection stays lost and every query fails until `mysql_close` and a new `mysql_connect`.

### Transactions

A transaction sent with [`mysql_transaction_commit`](api-reference.md#5-transactions) never continues on a new connection: when the connection is lost before `COMMIT`, the database undoes everything and the plugin runs the whole transaction again, up to 3 times in total (except when it has a query that may save data by itself, such as `CALL`). A loss during `COMMIT` is reported and not repeated, because the data may already be saved.

A transaction written by the script (`BEGIN`, the changes, `COMMIT` with `mysql_tquery`) has no such protection: a query that fails does not stop the others, and after a deadlock or a lost connection the database ends the transaction and saves each later query alone. The plugin follows the state that the database reports and logs the WARNING `transaction saved only in part: ...` with the first query that failed.

### Knowing when the database is down

[`OnMySQLConnectionChange`](api-reference.md#onmysqlconnectionchange) is called when the database goes away and when it comes back, and [`mysql_is_connected`](api-reference.md#mysql_is_connected) reads the current state.

---

## 4. Timeouts and Keepalive

| Setting | Value |
| :--- | :--- |
| First connection (`mysql_connect`, `mysql_connect_file`) | 10 s |
| Reconnect | 5 s |
| Ping before a query | 5 s |
| Retry delays while the database is down | 1, 2, 4, then 5 s |
| Retry delay after a permanent error (see above) | 30 s |
| Synchronous query (`mysql_query`, `mysql_stmt_query`, ...) | none, or `SYNC_QUERY_TIMEOUT_MS` |
| Check of an idle `mysql_tquery` connection | every 5 s |
| TCP keepalive on Windows | first probe after 60 s idle, then every 10 s |
| TCP keepalive on Linux | `TCP_KEEPIDLE` 60 s, `TCP_KEEPINTVL` 10 s, `TCP_KEEPCNT` 6, `TCP_USER_TIMEOUT` 120 s |

A query that was already sent has no read limit of its own, as in R41-4: if the database host stops answering in the middle of a query (no reply and no reset, for example a network cut), the wait ends when TCP keepalive declares the connection dead. For `mysql_tquery`/`mysql_pquery` this wait happens in a background thread; for `mysql_query` it happens in the server thread.

[`SYNC_QUERY_TIMEOUT_MS`](api-reference.md#mysql_global_options) limits that wait in the server thread: with `mysql_global_options(SYNC_QUERY_TIMEOUT_MS, 3000)`, a `mysql_query` without an answer in 3 seconds fails with error `2013` and its connection is closed. The reconnect and the ping that a query may need first have their own limit: the same time, but not less than 1 nor more than 5 seconds each. The database does not know about the limit and may still finish the query.

---

## 5. When the Server Thread Waits

`mysql_tquery`, `mysql_pquery`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_transaction_commit`, `mysql_tquery_file` and the ORM natives only queue the query; the server thread never waits for them. The server thread waits only in these cases:

| Case | Wait measured | Notes |
| :--- | :--- | :--- |
| `mysql_connect` / `mysql_connect_file` with the database down or unreachable | up to 10 s | the first connection timeout |
| First synchronous call (`mysql_query`, `mysql_stmt_query`, ...) after the database stopped, with the port refusing connections | about 2 s on Windows, once per outage | the reconnect attempt; later calls fail at once until the next retry time |
| Synchronous call when the database host stopped answering | about 5 s, then error `2013` | the ping limit |
| `mysql_close` while a query of the handle waits for a host that stopped answering | about 10.5 s | the 10-second close limit, then the query is dropped and logged |
| `mysql_query` on a connection that stops answering in the middle of the query | until TCP keepalive ends it, or `SYNC_QUERY_TIMEOUT_MS` | no read limit by default, as in R41-4 |
| `mysql_query` that the database takes long to run | until the answer, or `SYNC_QUERY_TIMEOUT_MS` | `SLOW_QUERY_MS` logs it |

Use `mysql_tquery` or `mysql_pquery` in gameplay code so these waits stay in background threads.

---

## 6. Pool Size

* `POOL_SIZE` accepts `0` to `32`. `mysql_set_option(..., POOL_SIZE, 33)` is refused (ERROR, returns `0`), as in R41-4.
* In `mysql.ini`, a `pool_size` above `32` is lowered to `32` with a WARNING (BC-15). Each pool connection is one thread and one database connection; the server is a 32-bit process.
* With `POOL_SIZE` `0`, `mysql_pquery` runs on the query connection instead of dropping the query (BC-12).
* The database must accept `POOL_SIZE + 2` connections per handle (`max_connections`).

---

## 7. Closing, gmx and Shutdown

* `mysql_close` waits up to 10 seconds for the queued queries of the handle, then drops the rest and logs the text of up to 20 of them (`forced close after 10s timeout aborted <n> pending queries`).
* Handles, saved caches and options are **not** closed when a script unloads, as in R41-4. Close handles in `OnGameModeExit`/`OnFilterScriptExit` and delete saved caches with `cache_delete`. A gamemode that does not close its handle gets the same handle back on the next `mysql_connect` with the same host, user, database and port (WARNING `duplicate connection detected`).
* A callback that arrives after its script unloaded is skipped (INFO `Discarding callback '<name>' because its script is no longer loaded.`).
* Statements and transactions that were not sent are destroyed when the script that created them unloads.
* An ORM is destroyed when the script that created it unloads, unless its variables belong to another script that is still loaded. R41-4 kept such ORM instances.
* When the server closes, the natives still work in `OnGameModeExit` and `OnFilterScriptExit`; the plugin unloads after the last script.
* When the server closes, every handle gets the same 10-second limit (`forced shutdown after 10s timeout aborted <n> pending queries`).

---

## 8. Host Names and localhost

* A host name is resolved by the client library each time a connection is opened, including reconnects. Use an IP address when possible.
* On Linux, `localhost` connects through the database socket file. The plugin looks for it in `/run/mysqld/mysqld.sock`, `/var/run/mysqld/mysqld.sock`, `/var/lib/mysql/mysql.sock` and `/tmp/mysql.sock`; with none of them it connects to `127.0.0.1` over TCP. With a socket file, `SERVER_PORT` is not used; use `127.0.0.1` to choose the port.
* On Windows, `localhost` connects over TCP.
