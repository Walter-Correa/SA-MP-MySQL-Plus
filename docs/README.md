# SA-MP-MySQL-Plus Documentation

**SA-MP-MySQL-Plus** `1.1.0` replaces SA-MP-MySQL R41-4 on SA-MP 0.3.7-R2, 0.3.7-R3, 0.3.DL and open.mp, with the same Pawn API plus optional new natives.

| Page | What it covers |
| :--- | :--- |
| [Getting Started](getting-started.md) | Installation on SA-MP and open.mp, first connection, all options, `mysql.ini`, logs. |
| [Migrating from R41-4](migrating-from-r41-4.md) | Files to replace and delete, every behavior change (BC-1 to BC-15) and every fix over R41-4. |
| [API Reference](api-reference.md) | Every native and callback: signature, return value, errors, example; `mysql_format` specifiers; ORM; statements with parameters and transactions. |
| [Connection Behavior](connection-behavior.md) | Connections and threads of a handle, reconnecting, timeouts, keepalive, when the server thread waits, `POOL_SIZE`, `gmx`. |
| [TLS](tls.md) | TLS options, what is checked, test results, `SSL_CIPHER` on Windows, login methods. |
| [Troubleshooting](troubleshooting.md) | Connection and query error codes, common problems. |
| [FAQ](faq.md) | Short answers to common questions. |
| [Under the Hood](under-the-hood.md) | Threads, dependencies, speed and memory compared with R41-4, tested databases and servers, build. |
