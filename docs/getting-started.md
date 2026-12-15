# Getting Started

This guide covers installing **SA-MP-MySQL-Plus**, connecting to a database for the first time, every connection option, the `mysql.ini` file rules, and the log files.

* [1. Requirements](#1-requirements)
* [2. Installation](#2-installation)
* [3. Old Files from R41-4](#3-old-files-from-r41-4)
* [4. First Connection](#4-first-connection)
* [5. Connection Options](#5-connection-options)
* [6. The mysql.ini File](#6-the-mysqlini-file)
* [7. Logs](#7-logs)

---

## 1. Requirements

* **Server:** SA-MP `0.3.7-R2`, `0.3.7-R3` or `0.3.DL`, or open.mp, on 32-bit x86 Windows or 32-bit x86 Linux.
* **Windows:** the plugin is built for the Windows 7 API level and only imports DLLs that ship with Windows (no Visual C++ runtime, no `libmariadb.dll`, no `log-core.dll`). Tests ran on Windows 11.
* **Linux:** glibc 2.17 or newer, 32-bit (`i386`). MariaDB Connector/C, OpenSSL, `{fmt}` and the C++ runtime are built into `mysql.so`; it needs no library other than `libc`, `libm`, `libdl`, `libpthread`, `librt` and `ld-linux`.
* **Database:** MySQL or MariaDB. Tested versions are listed in [Under the Hood](under-the-hood.md#5-tested-databases-and-servers).
* **Scripts:** the `a_mysql.inc` shipped in the release archive.

---

## 2. Installation

Each release has two archives, `SA-MP-MySQL-Plus-Windows.zip` and `SA-MP-MySQL-Plus-Linux.zip`, with this layout:

```text
plugins/mysql.dll (or mysql.so)       <- SA-MP and open.mp legacy plugin mode
components/mysql.dll (or mysql.so)    <- open.mp component mode
pawno/include/a_mysql.inc
gamemodes/Examples.pwn                <- example gamemode (source), optional
LICENSE
THIRD-PARTY-NOTICES.txt
```

Pick **one** of the setups below.

### 2.1 SA-MP

1. Copy `plugins/mysql.dll` (Windows) or `plugins/mysql.so` (Linux) from the archive into the server's `plugins/` folder.
2. Add it to the `plugins` line of `server.cfg`: `plugins mysql` on Windows, `plugins mysql.so` on Linux.
3. Copy `pawno/include/a_mysql.inc` into your compiler's include folder.

### 2.2 open.mp (component)

1. Copy `components/mysql.dll` (Windows) or `components/mysql.so` (Linux) from the archive into the server's `components/` folder.
2. Make sure `mysql` is **not** listed in `pawn.legacy_plugins` in `config.json`, and that there is no `mysql.dll`/`mysql.so` in `plugins/`.
3. Copy `pawno/include/a_mysql.inc` into your compiler's include folder (`qawno/include/` in the open.mp package).

### 2.3 open.mp (legacy plugin)

1. Copy `plugins/mysql.dll` or `plugins/mysql.so` from the archive into the server's `plugins/` folder.
2. Add `"mysql"` to `pawn.legacy_plugins` in `config.json`.
3. Remove any `mysql.dll`/`mysql.so` from `components/`.

> [!IMPORTANT]
> Load the plugin **once**. If it is loaded from both `plugins/` and `components/`, the second copy prints `SA-MP-MySQL-Plus is already active in this process (do not load in both plugins/ and components/). Skipping duplicate instance.` and stays inactive.

### 2.4 sampctl

The repository has a `pawn.json`. Add `Walter-Correa/SA-MP-MySQL-Plus` to the `dependencies` of your package; its `resources` entries point sampctl to the release archive of your platform, to `pawno/include` for `a_mysql.inc` and to `plugins/mysql.dll` or `plugins/mysql.so`.

### 2.5 Checking that it loaded

The server console prints:

```text
 >> plugin.mysql: SA-MP-MySQL-Plus v1.2.1 successfully loaded.
```

---

## 3. Old Files from R41-4

Delete these from the server folder when moving from R41-4:

| File | What to do |
| :--- | :--- |
| `libmariadb.dll` | Delete. The plugin does not use it. |
| `libmysql.dll` | Delete if it was only there for the MySQL plugin. |
| `log-core.dll` / `log-core.so` | Delete **only if no other plugin uses it**. The plugin works with or without it. |
| old `plugins/mysql.dll` / `mysql.so` | Replace with the new file. |

Compiled `.amx` files built with the R41-4 `a_mysql.inc` keep working without recompiling. See [Migrating from R41-4](migrating-from-r41-4.md).

---

## 4. First Connection

```pawn
#include <a_samp> // or <open.mp>
#include <a_mysql>

new MySQL:g_Db = MYSQL_INVALID_HANDLE;

public OnGameModeInit()
{
    new MySQLOpt:opt = mysql_init_options();
    mysql_set_option(opt, AUTO_RECONNECT, true);
    mysql_set_option(opt, POOL_SIZE, 2);

    g_Db = mysql_connect("127.0.0.1", "samp_user", "secret", "samp_db", opt);
    if (g_Db == MYSQL_INVALID_HANDLE || mysql_errno(g_Db) != 0)
    {
        printf("[MySQL] connection failed (errno %d); stopping.", mysql_errno(g_Db));
        new cmd[] = "exit";
        SendRconCommand(cmd);
        return 1;
    }

    mysql_tquery(g_Db, "SELECT 1 AS ok", "OnDatabaseReady");
    return 1;
}

forward OnDatabaseReady();
public OnDatabaseReady()
{
    new ok;
    cache_get_value_name_int(0, "ok", ok);
    printf("[MySQL] ready (ok=%d)", ok);
    return 1;
}

public OnGameModeExit()
{
    mysql_close(g_Db);
    return 1;
}
```

Two things to know about `mysql_connect`:

* It returns a valid handle even when the connection fails. Always check `mysql_errno(handle)` right after it and do not run the gamemode on a failed connection.
* It returns `MYSQL_INVALID_HANDLE` (0) only when the arguments are invalid (empty host, user or database, an invalid options id, an unreadable string) or the handle cannot be created.

---

## 5. Connection Options

Options are set on an options id from `mysql_init_options()` and passed to `mysql_connect`, or written in `mysql.ini` for `mysql_connect_file`. Options id `0` (the default argument of `mysql_connect`) holds the defaults and can be changed too.

| `E_MYSQL_OPTION` | `mysql.ini` key | Type | Default | Meaning |
| :--- | :--- | :--- | :--- | :--- |
| `AUTO_RECONNECT` | `auto_reconnect` | bool | `true` | Reconnect after the connection drops. See [Connection Behavior](connection-behavior.md). |
| `MULTI_STATEMENTS` | `multi_statements` | bool | `false` | Allow several statements separated by `;` in one query. |
| `POOL_SIZE` | `pool_size` | int, `0`–`32` | `2` | Number of extra connections used by `mysql_pquery`. |
| `SERVER_PORT` | `server_port` | int, `0`–`65535` | `3306` | TCP port of the database server. |
| `SSL_ENABLE` | `ssl_enable` | bool | `false` | Use TLS. See [TLS](tls.md). |
| `SSL_KEY_FILE` | `ssl_key_file` | string | empty | Client private key (PEM) for certificate login. |
| `SSL_CERT_FILE` | `ssl_cert_file` | string | empty | Client certificate (PEM). |
| `SSL_CA_FILE` | `ssl_ca_file` | string | empty | CA certificate (PEM) used to verify the server. |
| `SSL_CA_PATH` | `ssl_ca_path` | string | empty | Folder with CA certificates used to verify the server. |
| `SSL_CIPHER` | `ssl_cipher` | string | empty | Allowed ciphers. On Windows, `TLSv1.2` or `TLSv1.3` alone selects the protocol. |

Invalid values in `mysql_set_option`:

* A `POOL_SIZE` below `0` or above `32` logs `invalid pool size '<value>'` as ERROR, returns `0` and keeps the previous value (same as R41-4).
* A `SERVER_PORT` outside `0`–`65535` logs `invalid MySQL server port '<value>'` as ERROR and returns `0`.
* An unknown option type logs `unknown option type '<value>'` as ERROR and returns `0`.
* Relative file paths in the `SSL_*` options are relative to the server folder (the folder of `server.cfg`/`config.json`).

Global options are set with `mysql_global_options`:

| `E_MYSQL_GLOBAL_OPTION` | Default | Meaning |
| :--- | :--- | :--- |
| `DUPLICATE_CONNECTIONS` | `false` | When `false`, connecting again with the same host, user, database and port returns the existing handle. When `true`, a new handle is opened. |
| `DUPLICATE_CONNECTION_WARNING` | `true` | Log a WARNING when a duplicate connection returns the existing handle. |
| `SLOW_QUERY_MS` | `0` (off) | Log a WARNING for each query that takes this many milliseconds or more, with the script line that sent it (compile the script with `-d3`). Not in R41-4. |
| `SYNC_QUERY_TIMEOUT_MS` | `0` (no limit) | Longest time in milliseconds that the server waits for a synchronous query (`mysql_query`...). After it the query fails with error `2013`. Not in R41-4. |
| `SYNC_QUERY_ERROR_CALLBACK` | `false` | When `true`, a synchronous query that fails calls `OnQueryError` too. Not in R41-4. |

---

## 6. The mysql.ini File

`mysql_connect_file("mysql.ini")` reads the file from the **server root folder** (next to `server.cfg` or `config.json`), not from `scriptfiles/`. A file name containing `/` or `\` is refused with `file "<name>" not in SA-MP root folder`.

```ini
# mysql.ini (server root folder)
hostname = 127.0.0.1
username = samp_user
password = "p#ss;word"
database = samp_db
server_port = 3306
auto_reconnect = true
pool_size = 2
```

Rules:

* **Keys:** `hostname`, `username`, `password`, `database` and the keys of the option table above. Any other key (for example `port`) logs `handle error: unknown field in connection file (field: "port")` and the call returns `MYSQL_INVALID_HANDLE`.
* **Format:** one `key = value` per line; spaces and tabs around the key and the value are ignored. A line without `=` is a syntax error and the call returns `MYSQL_INVALID_HANDLE`.
* **Comments:** a line starting with `#` or `;` is a comment. In a value without quotes, `#` or `;` start a comment only after a space or tab, so `password = abc#1` keeps `abc#1`.
* **Quotes:** a value in double quotes is taken literally up to the last closing quote, so `password = "p#ss;word"` keeps `#` and `;`. R41-4 cuts the value at `#` and `;` (see [Migrating from R41-4](migrating-from-r41-4.md#3-fixes-over-r41-4)).
* **Empty password:** `password =` is accepted; the connection logs the WARNING `no password specified; connecting without a password`.
* **Booleans:** `true`, `false`, `TRUE`, `FALSE`, `1`, `0`. Any other value logs a WARNING with the line number and keeps the default.
* **Numbers:** an invalid number for `server_port` or `pool_size` logs a WARNING and keeps the default. A `pool_size` above `32` becomes `32` with the WARNING `pool_size '<value>' exceeds max (32); clamped to 32`.
* **Encoding:** a UTF-8 BOM at the start of the file is ignored; Windows (CRLF) and Linux (LF) line endings both work.
* **Security:** the password is stored in plain text. Keep the file out of any folder that is served to players or uploaded to a repository.

---

## 7. Logs

The plugin writes three files under the server folder:

| File | Contents |
| :--- | :--- |
| `logs/plugins/mysql.log` | Every message of the levels enabled with `mysql_log`. |
| `logs/errors.log` | ERROR messages, prefixed with `[plugins/mysql]`. |
| `logs/warnings.log` | WARNING messages, prefixed with `[plugins/mysql]`. |

Without `log-core`, the plugin writes the three files itself and empties `logs/errors.log` and `logs/warnings.log` when it starts.

When another plugin loads the `log-core` of R41-4, the plugin registers loaded scripts with it and hands every line to it so `log-core` writes the three files with the same call trace as R41-4. This also works when that plugin loads after this one (on open.mp the component always loads before the legacy plugins): the plugin picks `log-core` up when the script loads, before its first line is logged, and takes every script it registered out of `log-core` again when the server shuts down. Any other `log-core` build, or `log-core2`, is not used: the plugin then writes only `logs/plugins/mysql.log` and prints once on the console `An unknown log-core build is loaded; errors and warnings are written only to 'logs/plugins/mysql.log', not to 'logs/errors.log' or 'logs/warnings.log'.`

Line format:

```text
[12/04/26 13:08:44] [ERROR] mysql_format: destination size '4' is too small (r9_docs_runtime.pwn:47 -> r9_docs_runtime.pwn:89)
```

* **Levels:** `mysql_log(level)` with `NONE`, `DEBUG`, `INFO`, `WARNING`, `ERROR` or `ALL`, combined with `|`. The default is `ERROR | WARNING`.
* **Script location:** messages caused by a native end with the call chain `(file.pwn:line -> file.pwn:line)` when the `.amx` was compiled with debug information (`-d3`); without it, no location is shown. `logcore_debuginfo 0` in `server.cfg` turns the location off when the plugin is loaded from `plugins/`.
* **Time format:** loaded from `plugins/`, the plugin reads `logtimeformat` from `server.cfg`; the open.mp component reads `logging.timestamp_format` from `config.json`. Without one, the format is `%x %X`. An invalid format logs `Invalid log timestamp format; falling back to default '%x %X'.` and the default is used.
* **Cost:** the files are written by a background thread. `DEBUG` writes a line for every native call and `INFO` writes lines for every query and callback; enable them only to investigate a problem.
* **Queue limit:** at most 16384 lines wait to be written. Lines beyond that are dropped and the file gets `logger dropped <N> log lines due to queue limit`.
* **Your data in the log:** query text and string arguments are written as plain text and never used as a format, so `%` or `{}` in a player name cannot break the log.
