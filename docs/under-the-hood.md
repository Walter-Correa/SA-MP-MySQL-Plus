# Under the Hood

How **SA-MP-MySQL-Plus** is built and what was measured.

* [1. Threads](#1-threads)
* [2. Files and Dependencies](#2-files-and-dependencies)
* [3. Cost of the Socket Check](#3-cost-of-the-socket-check)
* [4. Speed and Memory Compared with R41-4](#4-speed-and-memory-compared-with-r41-4)
* [5. Tested Databases and Servers](#5-tested-databases-and-servers)
* [6. Build](#6-build)

---

## 1. Threads

| Thread | Work |
| :--- | :--- |
| Server thread | Runs the natives, the synchronous queries on the main connection of each handle, and every callback (on the server tick). |
| One query thread per handle | `mysql_tquery`, `mysql_stmt_tquery`, `mysql_tquery_file`, transactions and ORM queries, in order. |
| `POOL_SIZE` pool threads per handle | `mysql_pquery` and `mysql_stmt_pquery`. |
| One log thread | Writes the log files, so logging does not wait for the disk. It keeps at most 16384 lines in memory; when more arrive, it logs `logger dropped <n> log lines due to queue limit`. |

Each query thread keeps at most 65536 waiting queries. Results are passed to the server thread and run as callbacks on the next tick.

---

## 2. Files and Dependencies

Imports of the Windows file, read with `dumpbin /dependents`:

| | R41-4 `mysql.dll` | SA-MP-MySQL-Plus `mysql.dll` |
| :--- | :--- | :--- |
| Extra files next to the server | `libmariadb.dll` (Connector/C 3.0.2), `log-core.dll` | none |
| Visual C++ runtime | needed (`MSVCP140.dll`, `VCRUNTIME140.dll`) | not needed (built in) |
| Other imports | Windows CRT (`api-ms-win-crt-*`) | Windows system DLLs only (`WS2_32`, `Secur32`, `CRYPT32`, `bcrypt`, `SHLWAPI`, `ADVAPI32`, `KERNEL32`) |

The Linux `mysql.so` contains Connector/C and OpenSSL; it needs no `log-core.so`.

---

## 3. Cost of the Socket Check

Before each query on an idle connection, the plugin checks the socket without waiting (see [Connection Behavior](connection-behavior.md#2-before-each-query)). This finds a connection closed by the database before the query is sent, instead of failing the query.

The check is skipped when the last successful answer on that connection arrived less than 0.25 ms ago: for a queued query taken right after another one, for a loop of `mysql_query` calls and for each statement of an SQL file after the first one ([details](connection-behavior.md#2-before-each-query)).

The benchmark below was run on this release and on two comparison builds: one that checks before every query and one without the check. Each column is its own run on the same machine (29 pairs for this release, 15 for each comparison build, the first pair discarded); the value is the median time against R41-4 in that run, so below 1 is faster than R41-4.

| Case | This release | Check before every query | Without the check |
| :--- | :--- | :--- | :--- |
| 100,000 `mysql_tquery` | 0.904 × R41-4 | 0.939 × R41-4 | 0.898 × R41-4 |
| 100,000 `mysql_pquery` (`POOL_SIZE` 2) | 0.871 × R41-4 | 0.922 × R41-4 | 0.885 × R41-4 |
| 20,000 `mysql_query` | 0.897 × R41-4 | 0.914 × R41-4 | 0.887 × R41-4 |
| 20,000 `orm_select` | 0.909 × R41-4 | 0.945 × R41-4 | 0.904 × R41-4 |
| 20,000 `orm_update` | 0.886 × R41-4 | 0.915 × R41-4 | 0.882 × R41-4 |
| 5,000 `INSERT` from `mysql_tquery_file` | 0.881 × R41-4 | 0.901 × R41-4 | 0.879 × R41-4 |

Checking before every query costs about 2 to 5 percent in loops that send thousands of queries in a row. With the skip, this release stays within about 1 percent of the build without the check.

---

## 4. Speed and Memory Compared with R41-4

Same machine, same database (MariaDB 11.8), 29 pairs of runs alternating R41-4 and SA-MP-MySQL-Plus, the first pair discarded. Medians; lower is better.

| Case | R41-4 | SA-MP-MySQL-Plus |
| :--- | ---: | ---: |
| 100,000 `mysql_tquery` (ms) | 4900 | 4430 |
| 100,000 `mysql_pquery`, `POOL_SIZE` 2 (ms) | 2641 | 2298 |
| Time inside the 100,000 `mysql_tquery` calls (ms) | 74 | 53 |
| 50,000 callbacks reading 5 columns by name (ms) | 63 | 57 |
| 20,000 `mysql_query` (ms) | 978 | 882 |
| 1,000,000 `cache_get_value_name_int`, 5 columns (ms) | 88 | 72 |
| 1,000,000 `cache_get_value_name_int`, 20 columns (ms) | 117 | 84 |
| 1,000,000 `cache_get_value_name`, 10 characters (ms) | 88 | 77 |
| 1,000,000 `cache_get_value_name`, 60 characters (ms) | 115 | 111 |
| 200,000 `mysql_format` with 6 specifiers (ms) | 278 | 245 |
| `SELECT` of 100,000 rows × 5 columns (ms) | 16 | 14 |
| Memory for that result (KB) | 5154 | 4112 |
| 20,000 `orm_select` (ms) | 978 | 899 |
| 20,000 `orm_update` (ms) | 976 | 856 |
| 5,000 `INSERT` from `mysql_tquery_file` (ms) | 199 | 177 |
| Memory for 10,000 saved caches (KB) | 15342 | 14060 |

The 50,000-callback case varies the most between runs: 56 to 110 ms for R41-4 and 49 to 106 ms for SA-MP-MySQL-Plus.

Most of the gain in the query cases comes from how a thread waits for the database: it asks the socket again for up to 60 microseconds before it goes to sleep. An answer that arrives in that time, as from a database on the same machine, does not pay for putting the thread to sleep and waking it. A query that takes longer sleeps as usual, and after 8 slow answers in a row only one query in 64 tries the short wait again.

In a 3-hour test on SA-MP 0.3.7-R3 with MariaDB 10.4, the database was stopped and restarted, connections were killed and timed out, the character set was switched, a filterscript was reloaded and the gamemode was restarted with `gmx`, at the same times for both plugins. R41-4 crashed the server at a `gmx` after about 2 hours (`CCallback::Execute - invalid AMX instance`, then an access violation). SA-MP-MySQL-Plus ran the full 3 hours.

---

## 5. Tested Databases and Servers

The golden test runs every native of the include against the database and compares the result with the expected values. It ran with no difference on:

| Database | Versions |
| :--- | :--- |
| MySQL | 5.7.44, 8.0.45, 8.4.13, 9.7.1 |
| MariaDB | 10.4.34, 10.6.28, 10.11.20, 11.4.14, 11.8.10, 12.3.4 |

The golden test above ran on SA-MP 0.3.7-R3. The open.mp component also ran it against MySQL 5.7.44 and 9.7.1 and MariaDB 10.4.34 and 12.3.4.

The server test (4 gamemode runs and 20 filterscript load/unload cycles, then a clean exit) passed on SA-MP 0.3.7-R2, SA-MP 0.3.7-R3, SA-MP 0.3.DL, open.mp with the component (`components/`) and open.mp with the legacy plugin (`plugins/`). A gamemode compiled with the R41-4 include ran on SA-MP 0.3.7-R3 and on the open.mp component with no missing native.

The open.mp component also passed a test of gamemode, filterscript, `reloadfs`, `gmx` and `exit` with 23 and with 31 components, which makes open.mp start and free them in different orders: each native was registered once per script, and every query sent in `OnGameModeExit` and `OnFilterScriptExit` was saved.

All tests in this section ran on Windows 11.

---

## 6. Build

| Part | Version |
| :--- | :--- |
| MariaDB Connector/C | 3.4.11, linked into the plugin |
| {fmt} | 12.1.0 |
| OpenSSL (Linux only) | 3.5.10, linked into `mysql.so` |
| Windows TLS | Schannel (part of Windows) |
| Language | C++20, CMake 3.20 or newer |
| Windows | 32-bit, static C runtime (`/MT`), warnings as errors (`/W4 /WX`), Windows 7 API level (`_WIN32_WINNT=0x0601`) |
| Linux | 32-bit, built in the `manylinux2014_i686` image (GCC 10, glibc 2.17 or newer) |
