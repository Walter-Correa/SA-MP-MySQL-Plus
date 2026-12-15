# TLS

How to encrypt the connection between the game server and the database.

* [1. TLS Libraries](#1-tls-libraries)
* [2. Options](#2-options)
* [3. What Is Checked](#3-what-is-checked)
* [4. Test Results](#4-test-results)
* [5. `SSL_CIPHER`](#5-ssl_cipher)
* [6. `require_secure_transport` and Login Methods](#6-require_secure_transport-and-login-methods)
* [7. Examples](#7-examples)

---

## 1. TLS Libraries

| System | TLS library |
| :--- | :--- |
| Windows | Schannel, the TLS layer of Windows (nothing to install) |
| Linux | OpenSSL 3.5.10, built into `mysql.so` |

No TLS library has to be copied to the server folder.

---

## 2. Options

| Option | `mysql.ini` key | Value |
| :--- | :--- | :--- |
| `SSL_ENABLE` | `ssl_enable` | `true` turns TLS on. Without it, the other `SSL_*` options are not used. |
| `SSL_CA_FILE` | `ssl_ca_file` | CA certificate (PEM) that signed the database certificate. |
| `SSL_CA_PATH` | `ssl_ca_path` | Folder with CA certificates. |
| `SSL_CERT_FILE` | `ssl_cert_file` | Client certificate (PEM), for accounts that require one. |
| `SSL_KEY_FILE` | `ssl_key_file` | Private key of the client certificate (PEM). |
| `SSL_CIPHER` | `ssl_cipher` | Allowed ciphers; see [section 5](#5-ssl_cipher). |

Relative paths start at the server folder (where `server.cfg` or `config.json` is). A file given in `SSL_CA_FILE`, `SSL_CERT_FILE` or `SSL_KEY_FILE` that does not exist fails the connection with error `2026` and the log line `establishing connection to MySQL database failed (handle <id>, <native> connection): SSL file does not exist: '<path>'`, followed by when the plugin tries again.

---

## 3. What Is Checked

With `SSL_ENABLE`:

* **TLS is required.** A database without TLS is refused (error `2026`); the plugin never falls back to an unencrypted connection.
* **With `SSL_CA_FILE` or `SSL_CA_PATH`:** the database certificate must be signed by that CA, must not be expired, and its name must match the host given to `mysql_connect`. Otherwise the connection fails with `2026`.
* **Without a CA:** the connection is encrypted, but the certificate is not checked (a self-signed or expired certificate is accepted). This protects against reading the traffic, not against a fake database server.

---

## 4. Test Results

Measured on Windows (Schannel) against MySQL 5.7.44, MySQL 8.4.13 and MariaDB 11.8.10:

| Case | MySQL 5.7 | MySQL 8.4 | MariaDB 11.8 |
| :--- | :--- | :--- | :--- |
| No TLS | connects | connects | connects |
| TLS, no CA | TLSv1.2 | TLSv1.3 | TLSv1.3 |
| TLS, correct CA (`SSL_CA_FILE`) | TLSv1.2 | TLSv1.3 | TLSv1.3 |
| TLS, correct CA folder (`SSL_CA_PATH`) | TLSv1.2 | TLSv1.3 | TLSv1.3 |
| TLS, `localhost` matching the certificate name | TLSv1.2 | TLSv1.3 | TLSv1.3 |
| Wrong CA | `2026` | `2026` | `2026` |
| Certificate signed by an unknown CA | `2026` | `2026` | `2026` |
| Expired certificate | `2026` | `2026` | `2026` |
| Host name that does not match the certificate | `2026` | `2026` | `2026` |
| Expired or unknown-CA certificate, no CA set | connects | connects | connects |
| Client certificate (account `REQUIRE X509`) | connects | connects | connects |
| Client certificate missing for `REQUIRE X509` | `1045` | `1045` | `1045` |
| Client key that does not match the certificate | `2026` | `2013` | `2013` |
| Missing certificate, key, CA file or CA folder | `2026` | `2026` | `2026` |
| `SSL_CIPHER` `TLSv1.2` | TLSv1.2 | TLSv1.2 | TLSv1.2 |
| `SSL_CIPHER` `TLSv1.3` | not supported by 5.7 | TLSv1.3 | TLSv1.3 |
| Reconnect with TLS from `mysql.ini` | TLS again | TLS again | TLS again |

For comparison, R41-4 on Windows could not open a TLS connection to MariaDB 11.8 on `localhost`: error `2026` (`SSL connection error: The message received was unexpected or badly formatted`) after 8 seconds.

---

## 5. `SSL_CIPHER`

**Linux:** the value is passed to OpenSSL as a cipher list (for example `ECDHE-RSA-AES256-GCM-SHA384:ECDHE-RSA-AES128-GCM-SHA256`).

**Windows (BC-14):** Schannel only knows the cipher names of its own table.

* `TLSv1.2` or `TLSv1.3` **alone** (any letter case) selects the TLS version.
* A protocol name inside a list logs the WARNING `SSL_CIPHER: '<name>' is only accepted alone on Windows and was ignored`.
* A cipher name that Schannel does not know logs the WARNING `SSL_CIPHER: cipher '<name>' is not supported by the Windows TLS backend and was ignored`. The warnings are logged once per connection.
* Measured on Windows against MySQL 8.4: `SSL_CIPHER` set to `DHE-RSA-AES256-GCM-SHA384`, `DHE-RSA-AES128-GCM-SHA256`, `ECDHE-RSA-AES256-SHA384` or `ECDHE-RSA-AES128-SHA256` fails with `2026`; `ECDHE-RSA-AES256-GCM-SHA384:ECDHE-RSA-AES128-GCM-SHA256` fails with `2026` and logs the WARNING.
* The list `DHE-RSA-AES256-GCM-SHA384:AES256-GCM-SHA384:AES128-GCM-SHA256:AES256-SHA256` connects on Windows against MySQL 5.7, MySQL 8.4 and MariaDB 11.8.

On Windows, leave `SSL_CIPHER` empty (Windows and the database choose the cipher) or use `TLSv1.2`/`TLSv1.3` alone.

---

## 6. `require_secure_transport` and Login Methods

| Case | Result |
| :--- | :--- |
| Database with `require_secure_transport=ON`, plugin without TLS | error `3159` (MySQL 8.0, MySQL 8.4, MariaDB 11.8) |
| Same database, plugin with TLS and a relative `SSL_CA_FILE` | connects with TLSv1.3 |
| MySQL 8.4 `caching_sha2_password` without TLS | connects |
| MySQL 8.0/8.4 `caching_sha2_password` without TLS, after `FLUSH PRIVILEGES` (no cached password on the server) | connects, also on the second connection |
| MySQL 8.4 `caching_sha2_password` without TLS, no cached password, database without RSA key files | `2061` `Couldn't read RSA public key from server` |
| MySQL 8.0 `sha256_password`, with and without TLS | connects |
| MySQL 8.4 `mysql_native_password` | connects |
| MariaDB 11.8 `mysql_native_password`, `ed25519` | connects |
| MariaDB 12.3 `parsec` | connects |
| Account `REQUIRE SSL`, plugin without TLS | `1045` |
| Locked account / expired password | `3118` / `1862` |

The login test found no password in any log file.

---

## 7. Examples

```pawn
new MySQLOpt:opt = mysql_init_options();
mysql_set_option(opt, SSL_ENABLE, true);
mysql_set_option(opt, SSL_CA_FILE, "tls_certs/ca.pem");
new MySQL:db = mysql_connect("db.example.com", "samp", "secret", "samp_db", opt);
```

```ini
# mysql.ini
hostname = db.example.com
username = samp
password = secret
database = samp_db
ssl_enable = true
ssl_ca_file = tls_certs/ca.pem
```

Certificate login (account created with `REQUIRE X509`):

```pawn
mysql_set_option(opt, SSL_ENABLE, true);
mysql_set_option(opt, SSL_CA_FILE, "tls_certs/ca.pem");
mysql_set_option(opt, SSL_CERT_FILE, "tls_certs/client-cert.pem");
mysql_set_option(opt, SSL_KEY_FILE, "tls_certs/client-key.pem");
```
