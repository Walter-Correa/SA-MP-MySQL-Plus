# SA-MP-MySQL-Plus

[![GitHub release](https://img.shields.io/github/v/release/Walter-Correa/SA-MP-MySQL-Plus?color=blue)](https://github.com/Walter-Correa/SA-MP-MySQL-Plus/releases)
[![License: MPL 2.0](https://img.shields.io/badge/License-MPL%202.0-brightgreen.svg)](https://opensource.org/licenses/MPL-2.0)
[![Platform](https://img.shields.io/badge/platform-SA--MP%20%7C%20open.mp%20(x86)-orange.svg)](https://open.mp)

**SA-MP-MySQL-Plus** is a **C++20** MySQL and MariaDB plugin for **San Andreas Multiplayer (SA-MP)** and **open.mp** (32-bit x86 servers on Windows and Linux). It replaces **SA-MP-MySQL R41-4** and keeps its Pawn API:

* **Your scripts keep working:** the 60 natives of R41-4 with the same names, `orm_load`, the `_bool` value functions, `OnQueryError` and the same constants. Gamemodes compiled with the R41-4 include run without recompiling.
* **One file to install:** MariaDB Connector/C `3.4.11` and `{fmt}` are built into `mysql.dll`/`mysql.so`. No `libmariadb.dll`, no `log-core`, no Visual C++ runtime.
* **SA-MP and open.mp:** a plugin for SA-MP `0.3.7-R2`, `0.3.7-R3` and `0.3.DL`, and an open.mp component (or legacy plugin).
* **Connections that come back:** time limits on connecting, reconnecting after the database restarts, and a check of idle connections before each query.
* **More than R41-4, when you want it:** queries with `?` parameters, transactions that are saved completely or not at all, natives that return the value they read, a callback for when the database goes down or comes back, a log of slow queries, and statistics. All optional.
* **R41-4 bugs fixed:** `DELIMITER` in SQL files, `mysql.ini` passwords with `#` or `;`, a server crash on `%*d` in `mysql_format`, lost `mysql_tquery_file` callbacks and more.

> [!TIP]
> **Already using R41-4?**
> 1. Replace `plugins/mysql.dll` (or `mysql.so`) and delete `libmariadb.dll`. Delete `log-core.dll`/`log-core.so` only if no other plugin uses it.
> 2. Compiled `.amx` files keep running; replace `a_mysql.inc` when you recompile.
> 3. A few behaviors changed where R41-4 returned wrong data or hid an error (BC-1 to BC-15). See **[Migrating from R41-4](docs/migrating-from-r41-4.md)**.

---

## Quick Start

* **SA-MP:** copy `plugins/mysql.dll` (Windows) or `plugins/mysql.so` (Linux) from the release archive into `plugins/` and add `plugins mysql` (Windows) or `plugins mysql.so` (Linux) to `server.cfg`.
* **open.mp:** copy `components/mysql.dll` or `components/mysql.so` from the release archive into `components/`, and keep `mysql` out of `pawn.legacy_plugins` in `config.json`.
* **Scripters:** copy `pawno/include/a_mysql.inc` into your include folder and `#include <a_mysql>` after `<a_samp>` or `<open.mp>`. See **[Getting Started](docs/getting-started.md)** and the **[API Reference](docs/api-reference.md)**.

---

## Comparison: R41-4 and SA-MP-MySQL-Plus

| Feature | SA-MP-MySQL R41-4 | SA-MP-MySQL-Plus |
| :--- | :--- | :--- |
| Files next to the server (Windows) | ⚠️ `libmariadb.dll`, `log-core.dll` and the Visual C++ runtime | ✅ None |
| MariaDB Connector/C | ⚠️ 3.0.2 in `libmariadb.dll` | ✅ 3.4.11 built in |
| open.mp component | ❌ Legacy plugin only | ✅ Component or legacy plugin |
| TLS to MariaDB 11.8 (Windows) | ❌ Error `2026` | ✅ TLS 1.3 |
| `DELIMITER` in SQL files | ❌ Error `1064` | ✅ Procedures and triggers run |
| `mysql.ini` password with `#` or `;` | ❌ Cut, error `1045` | ✅ Kept |
| `mysql.ini` with a UTF-8 BOM or an empty password | ❌ Connection fails | ✅ Accepted |
| `%*d` in `mysql_format` | ❌ Server crashes | ✅ Refused with an error |
| `mysql_format` destination too small | ❌ Cut SQL returned as success | ✅ Returns `0`, logs an error |
| `mysql_tquery_file` callback (empty file, last statement failed) | ❌ Not called | ✅ Called once |
| `mysql_pquery` with `POOL_SIZE` `0` | ❌ Query dropped | ✅ Runs on the `mysql_tquery` connection |
| `mysql_escape_string` while disconnected | ❌ Fails | ✅ Escapes with the charset that was set |
| Queries with `?` parameters | ❌ | ✅ `mysql_stmt_*`: escaped and quoted by the plugin |
| Transactions with automatic `ROLLBACK` | ❌ | ✅ `mysql_transaction_*`, repeated after a deadlock |
| Know when the database goes down or comes back | ❌ | ✅ `OnMySQLConnectionChange`, `mysql_is_connected` |
| Log of slow queries with the script line | ❌ | ✅ `SLOW_QUERY_MS` |
| Time limit for `mysql_query` | ❌ Server frozen until the answer | ✅ `SYNC_QUERY_TIMEOUT_MS` |
| `OnQueryError` for `mysql_query` | ❌ | ✅ Optional: `SYNC_QUERY_ERROR_CALLBACK` |
| Warning of a transaction saved only in part | ❌ | ✅ In the log, with the query that failed |
| Warning of caches that were never deleted | ❌ | ✅ In the log, with the script line |
| Two databases on one host, different ports | ❌ Same handle | ✅ Two handles |
| NULL in an ORM column | ❌ Never written, not noticed when read | ✅ `orm_setnull` |
| ORM float that is NaN | ❌ Error `1366` | ✅ Saved as `0` with a WARNING |
| Memory for a 100,000-row result | 5596 KB | ✅ 4460 KB |
| 100,000 `mysql_tquery` in a row | 5438 ms | ✅ 4854 ms |
| 3 hours of faults: database restarts, killed connections, `gmx` | ❌ Server crashed at a `gmx` | ✅ Ran the full 3 hours |
| License | BSD 3-Clause | MPL-2.0 |

*Each row was checked against R41-4, by test runs or, for files and exports, with `dumpbin`. Details: **[Migrating from R41-4](docs/migrating-from-r41-4.md)** and **[Under the Hood](docs/under-the-hood.md#4-speed-and-memory-compared-with-r41-4)**.*

---

## Supported Platforms

| Category | Supported Targets & Notes |
| :--- | :--- |
| **Servers** | SA-MP `0.3.7-R2`, `0.3.7-R3` and `0.3.DL` (plugin); open.mp (component or legacy plugin). |
| **Operating Systems** | Windows: 32-bit server, built for the Windows 7 API level, tested on Windows 11. Linux: 32-bit x86, glibc 2.17 or newer (checked when building). |
| **Databases** | Tested with MySQL `5.7.44`, `8.0.45`, `8.4.13`, `9.7.1` and MariaDB `10.4.34`, `10.6.28`, `10.11.20`, `11.4.14`, `11.8.10`, `12.3.4`. |
| **Scripts** | R41 API (`a_mysql.inc`). Scripts for R39 or R40 must be moved to R41 first, as with R41-4. |

---

## Documentation Hub

### Server Owners
* **[📖 Getting Started](docs/getting-started.md)** — installation on SA-MP and open.mp, first connection, every option, `mysql.ini`, logs.
* **[🔄 Migrating from R41-4](docs/migrating-from-r41-4.md)** — files to replace and delete, behavior changes BC-1 to BC-15, fixes over R41-4.
* **[🔌 Connection Behavior](docs/connection-behavior.md)** — connections of a handle, reconnecting, timeouts, keepalive, when the server thread waits, `POOL_SIZE`, `gmx`.
* **[🔒 TLS](docs/tls.md)** — TLS options, what is checked, test results, `SSL_CIPHER` on Windows, login methods.

### Scripters
* **[📚 API Reference](docs/api-reference.md)** — every native and callback: signature, return value, errors and an example; `mysql_format` specifiers; ORM; statements with parameters and transactions.
* **[❓ FAQ](docs/faq.md)** — short answers to common questions.

### Troubleshooting & Advanced
* **[🛠️ Troubleshooting](docs/troubleshooting.md)** — connection and query error codes, common problems.
* **[⚙️ Under the Hood](docs/under-the-hood.md)** — threads, dependencies, speed and memory compared with R41-4, tested databases and servers, build.

---

## Release Archives, Setup & Configuration

Each release has two archives:

```text
SA-MP-MySQL-Plus-Windows.zip
  ├── plugins/mysql.dll        <-- SA-MP, or open.mp legacy plugin
  ├── components/mysql.dll     <-- open.mp component
  ├── pawno/include/a_mysql.inc
  ├── gamemodes/Examples.pwn   <-- example gamemode (source)
  ├── LICENSE
  └── THIRD-PARTY-NOTICES.txt

SA-MP-MySQL-Plus-Linux.zip
  ├── plugins/mysql.so         <-- SA-MP, or open.mp legacy plugin
  ├── components/mysql.so      <-- open.mp component
  ├── pawno/include/a_mysql.inc
  ├── gamemodes/Examples.pwn   <-- example gamemode (source)
  ├── LICENSE
  └── THIRD-PARTY-NOTICES.txt
```

> [!WARNING]
> On open.mp, use **either** `components/` **or** `plugins/` (with `"mysql"` in `pawn.legacy_plugins`), never both. A second copy prints `SA-MP-MySQL-Plus is already active in this process (do not load in both plugins/ and components/). Skipping duplicate instance.` and stays inactive.

**SA-MP** (`server.cfg`, Windows; use `plugins mysql.so` on Linux):

```text
plugins mysql
```

**open.mp component:** nothing to add to `config.json`; open.mp loads the files in `components/` at start.

**Optional `mysql.ini`** in the server root folder, read by `mysql_connect_file("mysql.ini")`:

```ini
hostname = 127.0.0.1
username = samp
password = "p#ss;word"
database = samp_db
auto_reconnect = true
pool_size = 2
```

All keys and rules are in [Getting Started](docs/getting-started.md#6-the-mysqlini-file).

The server console shows this line when the plugin loads:

```text
 >> plugin.mysql: SA-MP-MySQL-Plus v1.2.1 successfully loaded.
```

### Basic Pawn Example

```pawn
#include <a_samp> // or <open.mp>
#include <a_mysql>

new MySQL:g_Sql = MYSQL_INVALID_HANDLE;

public OnGameModeInit()
{
    new MySQLOpt:options = mysql_init_options();
    mysql_set_option(options, AUTO_RECONNECT, true);
    mysql_set_option(options, POOL_SIZE, 2);

    g_Sql = mysql_connect("127.0.0.1", "samp", "password", "samp_db", options);
    if (mysql_errno(g_Sql) != 0)
    {
        new error[128];
        mysql_error(error, sizeof(error), g_Sql);
        printf("MySQL connection failed: %s", error);
        return 1;
    }
    mysql_set_charset("utf8mb4", g_Sql); // or the charset of the text your players type: latin1, cp1251...
    return 1;
}

public OnGameModeExit()
{
    mysql_close(g_Sql);
    return 1;
}

public OnPlayerConnect(playerid)
{
    new name[MAX_PLAYER_NAME], query[128];
    GetPlayerName(playerid, name, sizeof(name));
    mysql_format(g_Sql, query, sizeof(query),
        "SELECT `id`, `money` FROM `players` WHERE `name` = '%e' LIMIT 1", name);
    mysql_tquery(g_Sql, query, "OnPlayerDataLoaded", "d", playerid);
    return 1;
}

forward OnPlayerDataLoaded(playerid);
public OnPlayerDataLoaded(playerid)
{
    if (cache_num_rows() == 0)
    {
        SendClientMessage(playerid, -1, "No account found.");
        return 1;
    }
    new id, money;
    cache_get_value_name_int(0, "id", id);
    cache_get_value_name_int(0, "money", money);
    printf("Player %d has account %d", playerid, id);
    GivePlayerMoney(playerid, money);
    return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
    printf("MySQL error %d in %s: %s", errorid, callback, error);
    return 1;
}
```

> [!TIP]
> Use `%e` in `mysql_format` for every string that comes from a player. A statement with `?` parameters does it for you. [`Examples.pwn`](Examples.pwn) has more: statements, transactions, `mysql.ini`, SQL files, saved caches, TLS options and ORM. It is also in the `gamemodes/` folder of the release archives.

---

## Complete API Reference (Summary) — 84 Natives & 2 Callbacks

Signatures, return values, errors and examples are in **[docs/api-reference.md](docs/api-reference.md)** and [`a_mysql.inc`](a_mysql.inc):

* **Connections & Options:** `mysql_connect`, `mysql_connect_file`, `mysql_close`, `mysql_global_options` (`DUPLICATE_CONNECTIONS`, `DUPLICATE_CONNECTION_WARNING`, `SLOW_QUERY_MS`, `SYNC_QUERY_TIMEOUT_MS`, `SYNC_QUERY_ERROR_CALLBACK`), `mysql_init_options`, `mysql_set_option` (`AUTO_RECONNECT`, `MULTI_STATEMENTS`, `POOL_SIZE`, `SERVER_PORT`, `SSL_ENABLE`, `SSL_KEY_FILE`, `SSL_CERT_FILE`, `SSL_CA_FILE`, `SSL_CA_PATH`, `SSL_CIPHER`), `mysql_destroy_options`, `mysql_log`.
* **Connection State & Diagnostics:** `mysql_is_connected`, `mysql_unprocessed_queries`, `mysql_get_statistic`, `mysql_stat`, `mysql_errno`, `mysql_error`.
* **Queries:** `mysql_tquery`, `mysql_pquery`, `mysql_query`, `mysql_tquery_file`, `mysql_query_file`.
* **Statements with `?` Parameters:** `mysql_stmt_create`, `mysql_stmt_create_file`, `mysql_stmt_destroy`, `mysql_stmt_bind`, `mysql_stmt_tquery`, `mysql_stmt_pquery`, `mysql_stmt_query`.
* **Transactions:** `mysql_transaction_create`, `mysql_transaction_add`, `mysql_transaction_add_stmt`, `mysql_transaction_commit`, `mysql_transaction_destroy`.
* **Strings & Charset:** `mysql_format`, `mysql_escape_string`, `mysql_set_charset`, `mysql_get_charset`.
* **Cache Rows & Fields:** `cache_get_rows`, `cache_get_row_count`, `cache_get_field_count`, `cache_get_result_count`, `cache_get_field_name`, `cache_get_field_type`, `cache_set_result` (plus the `cache_num_rows`, `cache_num_fields` and `cache_num_results` stocks).
* **Cache Values:** `cache_get_int`, `cache_get_float`, `cache_get_bool`, `cache_get_string`, `cache_get_string_length`, `cache_is_null`, `cache_get_value_index`, `cache_get_value_index_int`, `cache_get_value_index_float`, `cache_get_value_index_bool`, `cache_is_value_index_null`, `cache_get_value_name`, `cache_get_value_name_int`, `cache_get_value_name_float`, `cache_get_value_name_bool`, `cache_is_value_name_null` (the two `_bool` names are aliases of the `_int` natives; plus the `cache_get_value`, `cache_get_value_int`, `cache_get_value_float`, `cache_get_value_bool` and `cache_is_value_null` macros).
* **Saved Caches & Query Info:** `cache_save`, `cache_delete`, `cache_set_active`, `cache_unset_active`, `cache_is_any_active`, `cache_is_valid`, `cache_affected_rows`, `cache_insert_id`, `cache_warning_count`, `cache_get_query_exec_time`, `cache_get_query_string`.
* **ORM:** `orm_create`, `orm_destroy`, `orm_errno`, `orm_apply_cache`, `orm_select`, `orm_update`, `orm_update_columns`, `orm_insert`, `orm_delete`, `orm_load` (alias of `orm_select`), `orm_save`, `orm_addvar_int`, `orm_addvar_float`, `orm_addvar_string`, `orm_clear_vars`, `orm_delvar`, `orm_setkey`, `orm_setnull`.
* **Callbacks:** `OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)`, `OnMySQLConnectionChange(MySQL:handle, bool:connected)`.

---

## Building from Source

### Prerequisites
* **CMake** 3.20+
* **Visual Studio 2022** with the Desktop C++ workload (Windows, `Win32`)
* **Docker** (Linux build in the `manylinux2014_i686` image)
* Git submodules initialized (`git clone --recursive` or `git submodule update --init --recursive`)

### Compiling on Windows (1-Click Script)
```cmd
build_msvc.bat
```
*(Builds the 32-bit `Win32` Release `build\bin\mysql.dll` with warnings as errors and the static C runtime, and produces `dist\SA-MP-MySQL-Plus-Windows.zip`.)*

### Compiling on Linux (32-bit x86)
```bash
docker run --rm -v "${PWD}:/workspace" -w /workspace \
  quay.io/pypa/manylinux2014_i686@sha256:1aafd1c217297096e82ed66cb58158cd643c93175f8cc234221824a27045f3e9 \
  bash /workspace/.github/ci/build-linux.sh
```
*(Builds OpenSSL 3.5.10 and `build-linux/bin/mysql.so`, then checks that `mysql.so` needs only the system C libraries and glibc 2.17.)*

---

## Version history

<details>
<summary>Show the version history</summary>

### 1.2.1 — 15/12/2026
- Clearer log, with nothing changed for scripts:
  - **Reconnects:** the WARNING `reconnected to MySQL server ... session state ... was lost` is gone. When the database closes an idle connection (`wait_timeout`) and the plugin opens it again before a query needs it, nothing failed, so the line is INFO. After an outage that logged an error or failed queries, the WARNING says `connection to the MySQL server restored ... after <time> without it`. The note about lost session state appears only when the script changed the connection with `SET`, `USE`, `LOCK TABLES`, `PREPARE` or `CREATE TEMPORARY TABLE`.
  - **Which connection:** the lines about connecting name the handle and the connection (`mysql_query`, `mysql_tquery`, `mysql_pquery 1/4`).
  - **Failed connections** say that the plugin keeps trying, when the next try is and that it logs when the connection is back.
  - **Transactions saved on a later attempt** (after a deadlock or a lost connection) lost nothing, so that line is INFO.
  - **Duplicate connection** says that the handle is shared and that `mysql_close` closes it for every script that uses it.

### 1.2.0 — 15/12/2026
- Nothing changes for existing scripts: the new natives are optional, the two options are off by default and the two warnings only write to the log.
  - **Time limit for synchronous queries:** `mysql_global_options(SYNC_QUERY_TIMEOUT_MS, 3000)` makes `mysql_query`, `mysql_stmt_query` and `mysql_query_file` fail with error `2013` instead of freezing the server while the database does not answer. The reconnect before the query gets the limit too.
  - **`OnQueryError` for synchronous queries:** `mysql_global_options(SYNC_QUERY_ERROR_CALLBACK, true)` sends their errors to `OnQueryError` as well; the active cache and `mysql_errno` stay as the query left them.
  - **Transactions saved only in part:** a `BEGIN` ... `COMMIT` written by the script that lost a query on the way (error, deadlock, lost connection) logs a WARNING with the first query that failed.
  - **Forgotten caches:** 1000 caches saved at the same time log a WARNING with the script line that created most of them.
  - **NULL in the ORM:** `orm_setnull` chooses the value of a variable that stands for NULL, when saving and when loading. Foreign keys and empty dates work with the ORM.
  - **Saving some columns:** `orm_update_columns(orm, "money,score")` writes only those columns and leaves the rest of the row alone.
  - **Statements from a file:** `mysql_stmt_create_file` reads a long query with `?` parameters from `scriptfiles/`.
  - **Length of a text:** `cache_get_string_length` says whether a text fits in an array before it is read.
- Fixed:
  - `mysql_stat` returned `1` with the text of the error when the connection was lost during the call; now it returns `0` and sets `mysql_errno`.
  - A TLS reconnect that got no answer in time was treated as a wrong certificate, so the plugin waited 30 seconds before the next try; now it tries again after 1 second.

### 1.1.0 — 13/12/2026
- Optional natives next to the R41-4 API. Scripts, `.amx` files and `mysql.ini` from 1.0.0 and R41-4 work without changes:
  - **Statements with `?` parameters** (`mysql_stmt_*`): the plugin escapes and quotes the values; no query array to size.
  - **Transactions** (`mysql_transaction_*`): all the queries are saved or none, with automatic `ROLLBACK`, up to 3 attempts after a deadlock or a lost connection, queries that would save half of it (`ALTER`, `BEGIN`...) refused, and a callback that says whether it was saved.
  - **Values as return values** (`cache_get_int`, `cache_get_float`, `cache_get_bool`, `cache_get_string`, `cache_is_null`, `cache_get_rows`): a default value for NULL, and saved caches read without making them active.
  - **Connection state:** `OnMySQLConnectionChange` and `mysql_is_connected`. An idle `mysql_tquery` connection is checked every 5 seconds, so a lost database is noticed without a query.
  - **Diagnostics:** `SLOW_QUERY_MS` logs slow queries with the script line that sent them; `mysql_get_statistic` counts queries, errors, times and reconnects.
  - **`mysql_destroy_options`** frees an option set.
- **Faster queries:** all 14 timed cases of the benchmark ran faster than R41-4 on the same machine: 100,000 `mysql_tquery` took 10% less time, 100,000 `mysql_pquery` 13% less and 20,000 `mysql_query` 10% less ([numbers](docs/under-the-hood.md#4-speed-and-memory-compared-with-r41-4)).

### 1.0.0 — 12/12/2026
- First release of **SA-MP-MySQL-Plus**, a C++20 replacement for SA-MP-MySQL R41-4 with the same Pawn API:
  - **Same scripts:** the 60 natives, `orm_load`, the `_bool` value functions, `OnQueryError` and the constants of R41-4; `.amx` files compiled with the R41-4 include run without recompiling.
  - **One file:** MariaDB Connector/C 3.4.11 and `{fmt}` are built in; OpenSSL 3.5.10 is built into the Linux `mysql.so`; Windows uses Schannel and the static C runtime. No `libmariadb.dll`, `log-core` or Visual C++ runtime.
  - **SA-MP and open.mp:** plugin for SA-MP 0.3.7-R2, 0.3.7-R3 and 0.3.DL; component or legacy plugin for open.mp.
  - **Connections:** connect and reconnect time limits, reconnect with backoff, check of idle connections before each query, TCP keepalive, `localhost` socket search on Linux.
  - **TLS:** TLS 1.2 and 1.3, certificate and host name checks with `SSL_CA_FILE`/`SSL_CA_PATH`, `SSL_CIPHER` `TLSv1.2`/`TLSv1.3` on Windows.
  - **Behavior changes BC-1 to BC-15** where R41-4 returned wrong data or hid an error, and fixes for `DELIMITER` in SQL files, `mysql.ini` parsing, `%*d` in `mysql_format`, NaN in ORM floats and more. See [Migrating from R41-4](docs/migrating-from-r41-4.md).
  - **Release archives:** `SA-MP-MySQL-Plus-Windows.zip` and `SA-MP-MySQL-Plus-Linux.zip`, each with `plugins/`, `components/`, `pawno/include/a_mysql.inc`, `gamemodes/Examples.pwn`, `LICENSE` and `THIRD-PARTY-NOTICES.txt`.

</details>

---

## Author & Credits

* [@Walter-Correa](https://github.com/Walter-Correa) - Architecture and implementation of **SA-MP-MySQL-Plus**, with the assistance of **Artificial Intelligence**.
* [@pBlueG](https://github.com/pBlueG) and [@maddinat0r](https://github.com/maddinat0r) - Authors of **SA-MP-MySQL** (R41-4), whose Pawn API this plugin keeps.
* **Third-Party Libraries:** [MariaDB Connector/C](https://github.com/mariadb-corporation/mariadb-connector-c) (LGPL-2.1), [OpenSSL](https://www.openssl.org/) (Linux), [zlib](https://zlib.net/), [{fmt}](https://github.com/fmtlib/fmt), [open.mp SDK](https://github.com/openmultiplayer/open.mp-sdk), and the [Pawn](https://github.com/compuphase/pawn) AMX and SA-MP plugin SDK. Notices are in [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt).

---

## License

This project is licensed under the **Mozilla Public License 2.0 (MPL-2.0)** - see the [LICENSE](LICENSE) file for details.
