#!/usr/bin/env bash
set -euo pipefail

# Runs on the ubuntu-24.04 runner (Docker available) after build-linux-release.
#   1. Reduced golden test on SA-MP 0.3.7-R2 (plugins/) and open.mp (components/), against MariaDB 10.11
#      and MySQL 8.4 with TLS: connection, field types, mysql_format, cache, ORM, OnQueryError,
#      mysql_tquery_file with DELIMITER, Ssl_version and Ssl_cipher. Output compared with
#      golden-linux-expected.txt.
#   2. "localhost" on Linux: database and SA-MP server in the same container, once with the database
#      Unix socket in a standard place and once without it (TCP fallback). The INFO log line is checked.
#   3. Idle connection behind a firewall: the server connects to the container IP (no docker-proxy),
#      the host drops that traffic with iptables (OUTPUT and INPUT), and after 175 s one mysql_tquery
#      must end (callback or OnQueryError) within 10 s. After the rules are removed, a new query must work.
sudo dpkg --add-architecture i386
sudo apt-get update -qq
sudo apt-get install -y --no-install-recommends ca-certificates curl unzip tar gzip openssl libc6:i386 libstdc++6:i386 libgcc-s1:i386 libatomic1:i386

REPO_DIR="$(pwd)"
WORK="/tmp/mysqlplus-db-ci"
rm -rf "${WORK}"
mkdir -p "${WORK}/dl" "${WORK}/inc" "${WORK}/pkg" "${WORK}/certs"
unzip -q linux-pkg/SA-MP-MySQL-Plus-Linux.zip -d "${WORK}/pkg"

# Test CA and database certificate with SAN=IP:127.0.0.1,DNS:localhost
cat > "${WORK}/certs/ext.cnf" <<'EOF'
subjectAltName=IP:127.0.0.1,DNS:localhost
EOF
openssl genrsa -out "${WORK}/certs/ca-key.pem" 2048 >/dev/null 2>&1
openssl req -new -x509 -days 30 -subj "/CN=MySQLPlusCITestCA" -key "${WORK}/certs/ca-key.pem" -out "${WORK}/certs/ca.pem" >/dev/null 2>&1
openssl genrsa -out "${WORK}/certs/srv-key.pem" 2048 >/dev/null 2>&1
openssl req -new -subj "/CN=localhost" -key "${WORK}/certs/srv-key.pem" -out "${WORK}/certs/srv.csr" >/dev/null 2>&1
openssl x509 -req -in "${WORK}/certs/srv.csr" -CA "${WORK}/certs/ca.pem" -CAkey "${WORK}/certs/ca-key.pem" -CAcreateserial -out "${WORK}/certs/srv.pem" -days 30 -extfile "${WORK}/certs/ext.cnf" >/dev/null 2>&1
chmod 644 "${WORK}/certs/"*.pem

SAMP_R2_URL="https://raw.githubusercontent.com/Se8870/SAMP-File-Archive/master/archives/samp037svr_R2-2-1.tar.gz"
SAMP_R2_SHA="83b274c214aa42331fa147ded69278658816e8f4fdce6f285e3bcd0198e1e596"
SAMP_INC_URL="https://raw.githubusercontent.com/Se8870/SAMP-File-Archive/master/archives/samp037_svr_R2-2-1_win32.zip"
SAMP_INC_SHA="781db1d35a3d74fee84952d8d22731c8abbc78cc6baa571b65bd4d5d366fbe78"
OMP_URL="https://github.com/openmultiplayer/open.mp/releases/download/v1.6.7.3218/open.mp-linux-x86.tar.gz"
OMP_SHA="0f7bfe70bb68ea780fe24a910b69412046e53d10feb65a9d4a9de8ff1f7f1329"
PAWNC_URL="https://github.com/pawn-lang/compiler/releases/download/v3.10.10/pawnc-3.10.10-linux.tar.gz"
PAWNC_SHA="9bbb1df6e933318fce1fa61951e4196b70613c637a5a1d4c96937e147c18468d"

curl -fsSL "${SAMP_R2_URL}"  -o "${WORK}/dl/samp_r2.tar.gz"
curl -fsSL "${SAMP_INC_URL}" -o "${WORK}/dl/samp_inc.zip"
curl -fsSL "${OMP_URL}"      -o "${WORK}/dl/omp.tar.gz"
curl -fsSL "${PAWNC_URL}"    -o "${WORK}/dl/pawnc.tar.gz"

printf "%s  %s\n" \
  "${SAMP_R2_SHA}"  "${WORK}/dl/samp_r2.tar.gz" \
  "${SAMP_INC_SHA}" "${WORK}/dl/samp_inc.zip" \
  "${OMP_SHA}"      "${WORK}/dl/omp.tar.gz" \
  "${PAWNC_SHA}"    "${WORK}/dl/pawnc.tar.gz" | sha256sum -c -

tar -xzf "${WORK}/dl/pawnc.tar.gz" -C "${WORK}/dl"
PAWNCC=$(find "${WORK}/dl" -name "pawncc" -type f | head -n1)
chmod +x "${PAWNCC}"
export LD_LIBRARY_PATH="$(dirname "$(dirname "${PAWNCC}")")/lib:${LD_LIBRARY_PATH:-}"

unzip -q "${WORK}/dl/samp_inc.zip" -d "${WORK}/dl/samp_inc"
cp -r "${WORK}/dl/samp_inc/pawno/include/"* "${WORK}/inc/"
cp a_mysql.inc "${WORK}/inc/a_mysql.inc"

# Compiles one script; any error or warning fails the job.
compile_pwn() {
  local src="$1" out="$2" log
  log=$("${PAWNCC}" "${src}" "-o${out}" "-i${WORK}/inc" 2>&1) || { echo "${log}"; exit 1; }
  echo "${log}"
  if echo "${log}" | grep -Eq "(error|warning) [0-9]+"; then
    echo "[FAIL] ${src}: compiler errors or warnings" >&2
    exit 1
  fi
}

# Waits until "file" exists (seconds, file)
wait_for_file() {
  local secs="$1" file="$2" i
  for i in $(seq 1 "${secs}"); do
    [ -f "${file}" ] && return 0
    sleep 1
  done
  return 1
}

# Waits until the database in container "$1" answers through TCP 127.0.0.1 inside the container
wait_db() {
  local cname="$1" i
  for i in $(seq 1 180); do
    if docker exec "${cname}" sh -c 'mariadb-admin ping -h 127.0.0.1 -uroot -prootpass --silent 2>/dev/null || mysqladmin ping -h 127.0.0.1 -uroot -prootpass --silent 2>/dev/null' >/dev/null 2>&1; then
      return 0
    fi
    sleep 1
  done
  echo "[FAIL] database in ${cname} did not start" >&2
  docker logs "${cname}" >&2 || true
  exit 1
}

# The example gamemode of the repository must compile without errors or warnings.
compile_pwn Examples.pwn "${WORK}/examples.amx"

# ---------------------------------------------------------------- 1. reduced golden test
cat > "${WORK}/golden_linux.pwn" <<'EOF'
#include <a_samp>
#include <a_mysql>

new MySQL:g_Db = MYSQL_INVALID_HANDLE;
new ORM:g_Orm = MYSQL_INVALID_ORM;
new g_OrmId, g_OrmVal;
new g_ConnErrno = -1, g_TlsVersion[32], g_TlsCipherSet;
new g_TypeInt, Float:g_TypeFloat, g_TypeStr[16], g_TypeNullFlag, g_TypeNullText[16];
new g_Format[64];
new g_InsAff = -9, g_InsId = -9, g_CacheRows = -9;
new g_OrmErrno = -1, g_OrmDone;
new g_QErrErrno = -1, g_QErrCallback[32], g_QErrDone, g_CbCalls;
new g_FileProc = -1, g_FileRows = -1, g_FileDone;

forward OnCiCb(v);
forward OnOrmDone();
forward OnFileDone();
forward CheckFinish();

stock QueryInt(const sql[])
{
    new v = -1;
    new Cache:c = mysql_query(g_Db, sql, true);
    if (c) { cache_get_value_index_int(0, 0, v); cache_delete(c); }
    return v;
}

stock WriteKey(File:f, const key[], const value[])
{
    new line[96];
    format(line, sizeof(line), "%s=%s\n", key, value);
    fwrite(f, line);
}

stock WriteKeyInt(File:f, const key[], value)
{
    new s[16];
    format(s, sizeof(s), "%d", value);
    WriteKey(f, key, s);
}

public OnCiCb(v)
{
    g_CbCalls++;
    return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
    if (callback[0] && !strcmp(callback, "OnCiCb"))
    {
        g_QErrErrno = errorid;
        format(g_QErrCallback, sizeof(g_QErrCallback), "%s", callback);
        g_QErrDone = 1;
    }
    return 1;
}

public OnOrmDone()
{
    g_OrmErrno = _:orm_errno(g_Orm);
    orm_destroy(g_Orm);
    g_Orm = MYSQL_INVALID_ORM;
    g_OrmDone = 1;
    return 1;
}

public OnFileDone()
{
    g_FileRows = QueryInt("SELECT COUNT(*) FROM ci_t WHERE val = 100");
    g_FileProc = QueryInt("SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = 'samp_test' AND ROUTINE_NAME = 'ci_p'");
    g_FileDone = 1;
    return 1;
}

public CheckFinish()
{
    if (!g_OrmDone || !g_QErrDone || !g_FileDone) return 1;
    new closeOk = mysql_close(g_Db);
    g_Db = MYSQL_INVALID_HANDLE;
    new File:f = fopen("ci_golden_out.txt", io_write);
    if (f)
    {
        new s[24];
        WriteKeyInt(f, "CONNECT_ERRNO", g_ConnErrno);
        WriteKey(f, "TLS_VERSION", g_TlsVersion);
        WriteKeyInt(f, "TLS_CIPHER_SET", g_TlsCipherSet);
        // format("%d") of SA-MP prints cellmin wrong, so the value is compared here
        WriteKeyInt(f, "TYPE_INT_IS_CELLMIN", _:(g_TypeInt == cellmin));
        format(s, sizeof(s), "%.2f", g_TypeFloat);
        WriteKey(f, "TYPE_FLOAT", s);
        WriteKey(f, "TYPE_STR", g_TypeStr);
        WriteKeyInt(f, "TYPE_NULL_FLAG", g_TypeNullFlag);
        WriteKey(f, "TYPE_NULL_TEXT", g_TypeNullText);
        WriteKey(f, "FORMAT", g_Format);
        WriteKeyInt(f, "INSERT_AFFECTED", g_InsAff);
        WriteKeyInt(f, "INSERT_ID", g_InsId);
        WriteKeyInt(f, "CACHE_ROWS", g_CacheRows);
        WriteKeyInt(f, "ORM_ERRNO", g_OrmErrno);
        WriteKeyInt(f, "ORM_VAL", g_OrmVal);
        WriteKeyInt(f, "QERR_ERRNO", g_QErrErrno);
        WriteKey(f, "QERR_CALLBACK", g_QErrCallback);
        WriteKeyInt(f, "QERR_CB_CALLS", g_CbCalls);
        WriteKeyInt(f, "FILE_PROC", g_FileProc);
        WriteKeyInt(f, "FILE_ROWS", g_FileRows);
        WriteKeyInt(f, "CLOSE_OK", closeOk);
        fclose(f);
    }
    new rc[8] = "exit";
    SendRconCommand(rc);
    return 1;
}

main() {}

public OnGameModeInit()
{
    mysql_log(ERROR | WARNING);
    new MySQLOpt:opt = mysql_init_options();
    mysql_set_option(opt, SERVER_PORT, 3306);
    mysql_set_option(opt, SSL_ENABLE, true);
    mysql_set_option(opt, SSL_CA_FILE, "ca.pem");
    g_Db = mysql_connect("127.0.0.1", "testuser", "testpass", "samp_test", opt);
    g_ConnErrno = mysql_errno(g_Db);

    new Cache:c = mysql_query(g_Db, "SHOW SESSION STATUS LIKE 'Ssl_version'", true);
    if (c) { cache_get_value_index(0, 1, g_TlsVersion); cache_delete(c); }
    new cipher[64];
    c = mysql_query(g_Db, "SHOW SESSION STATUS LIKE 'Ssl_cipher'", true);
    if (c) { cache_get_value_index(0, 1, cipher); cache_delete(c); }
    g_TlsCipherSet = (cipher[0] != 0);

    c = mysql_query(g_Db, "SELECT -2147483648 AS i, 3.5 AS f, 'abc' AS s, NULL AS n", true);
    if (c)
    {
        cache_get_value_name_int(0, "i", g_TypeInt);
        cache_get_value_name_float(0, "f", g_TypeFloat);
        cache_get_value_name(0, "s", g_TypeStr);
        new bool:isnull;
        cache_is_value_name_null(0, "n", isnull);
        g_TypeNullFlag = isnull ? 1 : 0;
        cache_get_value_name(0, "n", g_TypeNullText);
        cache_delete(c);
    }

    mysql_format(g_Db, g_Format, sizeof(g_Format), "%e|%d|%.2f|%s", "a'b", 42, 1.5, "x");

    mysql_query(g_Db, "DROP TABLE IF EXISTS ci_t", false);
    mysql_query(g_Db, "CREATE TABLE ci_t (id INT AUTO_INCREMENT PRIMARY KEY, val INT)", false);
    c = mysql_query(g_Db, "INSERT INTO ci_t (val) VALUES (42)", true);
    if (c) { g_InsAff = cache_affected_rows(); g_InsId = cache_insert_id(); cache_delete(c); }
    mysql_query(g_Db, "INSERT INTO ci_t (val) VALUES (99)", false);
    c = mysql_query(g_Db, "SELECT id, val FROM ci_t", true);
    if (c) { g_CacheRows = cache_num_rows(); cache_delete(c); }

    g_Orm = orm_create("ci_t", g_Db);
    orm_addvar_int(g_Orm, g_OrmId, "id");
    orm_addvar_int(g_Orm, g_OrmVal, "val");
    orm_setkey(g_Orm, "id");
    g_OrmId = 1;
    orm_select(g_Orm, "OnOrmDone");

    mysql_tquery(g_Db, "SELECT * FROM ci_no_such_table", "OnCiCb", "d", 5);
    mysql_tquery_file(g_Db, "ci_batch.sql", "OnFileDone");

    new fn[] = "CheckFinish";
    SetTimer(fn, 50, true);
    return 1;
}
EOF
compile_pwn "${WORK}/golden_linux.pwn" "${WORK}/golden_linux.amx"

cat > "${WORK}/ci_batch.sql" <<'EOF'
DROP PROCEDURE IF EXISTS ci_p;
DELIMITER $$
CREATE PROCEDURE ci_p()
BEGIN
  INSERT INTO ci_t (val) VALUES (100);
END$$
DELIMITER ;
CALL ci_p();
EOF

# SA-MP 0.3.7-R2 (plugins/) and open.mp (components/)
mkdir -p "${WORK}/samp" "${WORK}/omp"
tar -xzf "${WORK}/dl/samp_r2.tar.gz" -C "${WORK}/samp" --strip-components=1
mkdir -p "${WORK}/samp/plugins" "${WORK}/samp/gamemodes" "${WORK}/samp/scriptfiles" "${WORK}/samp/logs"
cp "${WORK}/pkg/plugins/mysql.so" "${WORK}/samp/plugins/mysql.so"
cp "${WORK}/golden_linux.amx" "${WORK}/samp/gamemodes/golden_linux.amx"
cp "${WORK}/certs/ca.pem" "${WORK}/samp/ca.pem"
cp "${WORK}/ci_batch.sql" "${WORK}/samp/scriptfiles/ci_batch.sql"
cat > "${WORK}/samp/server.cfg" <<'EOF'
echo CI
lanmode 0
rcon_password cipass
maxplayers 10
port 7777
hostname CI
gamemode0 golden_linux 1
plugins mysql.so
EOF

tar -xzf "${WORK}/dl/omp.tar.gz" -C "${WORK}/omp" --strip-components=1
mkdir -p "${WORK}/omp/components" "${WORK}/omp/gamemodes" "${WORK}/omp/scriptfiles" "${WORK}/omp/logs"
cp "${WORK}/pkg/components/mysql.so" "${WORK}/omp/components/mysql.so"
cp "${WORK}/golden_linux.amx" "${WORK}/omp/gamemodes/golden_linux.amx"
cp "${WORK}/certs/ca.pem" "${WORK}/omp/ca.pem"
cp "${WORK}/ci_batch.sql" "${WORK}/omp/scriptfiles/ci_batch.sql"
cat > "${WORK}/omp/config.json" <<'EOF'
{"name":"CI","max_players":10,"network":{"port":7778},"pawn":{"main_scripts":["golden_linux 1"],"legacy_plugins":[]},"logging":{"enable":true}}
EOF

for engine in "mariadb:10.11" "mysql:8.4"; do
  cname="db-${engine//[:.]/-}"
  docker rm -f "${cname}" >/dev/null 2>&1 || true
  docker run -d --name "${cname}" -p 127.0.0.1:3306:3306 \
    -v "${WORK}/certs:/etc/mysql/certs:ro" \
    -e MYSQL_ROOT_PASSWORD=rootpass \
    -e MYSQL_DATABASE=samp_test \
    -e MYSQL_USER=testuser \
    -e MYSQL_PASSWORD=testpass \
    "${engine}" \
    --ssl-ca=/etc/mysql/certs/ca.pem \
    --ssl-cert=/etc/mysql/certs/srv.pem \
    --ssl-key=/etc/mysql/certs/srv-key.pem
  wait_db "${cname}"

  for srv in samp omp; do
    rm -f "${WORK}/${srv}/scriptfiles/ci_golden_out.txt" "${WORK}/${srv}/logs/plugins/mysql.log"
    if [ "${srv}" = "samp" ]; then
      (cd "${WORK}/samp" && timeout 60 ./samp03svr >/dev/null 2>&1) || true
    else
      (cd "${WORK}/omp" && timeout 60 ./omp-server >/dev/null 2>&1) || true
    fi
    if ! diff -u "${REPO_DIR}/.github/ci/golden-linux-expected.txt" "${WORK}/${srv}/scriptfiles/ci_golden_out.txt"; then
      echo "[FAIL] golden ${engine} on ${srv}" >&2
      cat "${WORK}/${srv}/logs/plugins/mysql.log" >&2 2>/dev/null || true
      exit 1
    fi
    echo "[PASS] golden ${engine} on ${srv}"
  done
  docker rm -f "${cname}"
done

# ---------------------------------------------------------------- 2. localhost: Unix socket and TCP fallback
cat > "${WORK}/socket_linux.pwn" <<'EOF'
#include <a_samp>
#include <a_mysql>

main() {}

public OnGameModeInit()
{
    mysql_log(ERROR | WARNING | INFO);
    new mode[16];
    new File:m = fopen("sock_mode.txt", io_read);
    if (m) { fread(m, mode); fclose(m); }
    for (new i = 0; mode[i]; i++) if (mode[i] == '\r' || mode[i] == '\n') mode[i] = 0;

    new MySQLOpt:opt = mysql_init_options();
    // With the socket the port is not used, so a wrong port must not matter.
    if (!strcmp(mode, "socket")) mysql_set_option(opt, SERVER_PORT, 1);
    new MySQL:h = mysql_connect("localhost", "testuser", "testpass", "samp_test", opt);
    new err = mysql_errno(h), v = -1;
    new Cache:c = mysql_query(h, "SELECT 1", true);
    if (c) { cache_get_value_index_int(0, 0, v); cache_delete(c); }
    mysql_close(h);

    new File:f = fopen("sock_res.txt", io_write);
    if (f)
    {
        new line[48];
        format(line, sizeof(line), "errno=%d select=%d\n", err, v);
        fwrite(f, line);
        fclose(f);
    }
    new rc[8] = "exit";
    SendRconCommand(rc);
    return 1;
}
EOF
compile_pwn "${WORK}/socket_linux.pwn" "${WORK}/socket_linux.amx"

# "socket": MariaDB keeps its default socket /run/mysqld/mysqld.sock.
# "tcp":    MariaDB puts its socket where the plugin does not look, so "localhost" must fall back to TCP 127.0.0.1:3306.
for mode in socket tcp; do
  cname="db-sock-${mode}"
  sdir="${WORK}/samp_${mode}"
  rm -rf "${sdir}"
  mkdir -p "${sdir}"
  tar -xzf "${WORK}/dl/samp_r2.tar.gz" -C "${sdir}" --strip-components=1
  mkdir -p "${sdir}/plugins" "${sdir}/gamemodes" "${sdir}/scriptfiles" "${sdir}/logs"
  cp "${WORK}/pkg/plugins/mysql.so" "${sdir}/plugins/mysql.so"
  cp "${WORK}/socket_linux.amx" "${sdir}/gamemodes/socket_linux.amx"
  sed 's/golden_linux/socket_linux/' "${WORK}/samp/server.cfg" > "${sdir}/server.cfg"
  printf "%s\n" "${mode}" > "${sdir}/scriptfiles/sock_mode.txt"
  extra=()
  if [ "${mode}" = "tcp" ]; then
    extra=(--socket=/var/lib/mysql/ci-other.sock)
  fi
  docker rm -f "${cname}" >/dev/null 2>&1 || true
  docker run -d --name "${cname}" -v "${sdir}:/samp" \
    -e MYSQL_ROOT_PASSWORD=rootpass \
    -e MYSQL_DATABASE=samp_test \
    -e MYSQL_USER=testuser \
    -e MYSQL_PASSWORD=testpass \
    mariadb:10.11 "${extra[@]}"
  wait_db "${cname}"
  docker exec "${cname}" sh -c 'apt-get update -qq && apt-get install -y -qq --no-install-recommends libc6-i386 lib32stdc++6 lib32gcc-s1 >/dev/null'
  docker exec -w /samp "${cname}" sh -c 'timeout 60 ./samp03svr >/dev/null 2>&1' || true
  res=$(cat "${sdir}/scriptfiles/sock_res.txt" 2>/dev/null || true)
  log="${sdir}/logs/plugins/mysql.log"
  if [ "${mode}" = "socket" ]; then
    want="localhost: connecting through Unix socket '/run/mysqld/mysqld.sock' (server_port is not used)"
  else
    want="localhost: no MySQL Unix socket found; connecting over TCP to 127.0.0.1:3306"
  fi
  if [ "${res}" != "errno=0 select=1" ] || ! grep -qF "${want}" "${log}"; then
    echo "[FAIL] localhost ${mode}: result '${res}'" >&2
    cat "${log}" >&2 2>/dev/null || true
    exit 1
  fi
  echo "[PASS] localhost ${mode}: ${res}; log: ${want}"
  docker rm -f "${cname}"
done

# ---------------------------------------------------------------- 3. idle connection, traffic dropped for 175 s
cat > "${WORK}/keepalive_linux.pwn" <<'EOF'
#include <a_samp>
#include <a_mysql>

new MySQL:g_Db = MYSQL_INVALID_HANDLE;
new g_Stage, g_T0, g_RetryAt;

forward PollKa();
forward OnKaReady();
forward OnKaProbe();
forward OnKaBack();

stock WriteText(const name[], const text[])
{
    new File:f = fopen(name, io_write);
    if (f) { fwrite(f, text); fclose(f); }
}

main() {}

public OnGameModeInit()
{
    mysql_log(ERROR | WARNING);
    new host[32];
    new File:h = fopen("ka_host.txt", io_read);
    if (h) { fread(h, host); fclose(h); }
    for (new i = 0; host[i]; i++) if (host[i] == '\r' || host[i] == '\n') host[i] = 0;
    g_Db = mysql_connect(host, "testuser", "testpass", "samp_test");
    mysql_tquery(g_Db, "SELECT 1", "OnKaReady");
    new fn[] = "PollKa";
    SetTimer(fn, 200, true);
    return 1;
}

public OnKaReady()
{
    WriteText("ka_ready.txt", "1\n");
    return 1;
}

public OnKaProbe()
{
    new b[64];
    format(b, sizeof(b), "probe_ms=%d probe_errno=0 probe_end=callback\n", GetTickCount() - g_T0);
    WriteText("ka_res.txt", b);
    return 1;
}

public OnKaBack()
{
    WriteText("ka_back.txt", "back_ok=1\n");
    new rc[8] = "exit";
    SendRconCommand(rc);
    return 1;
}

public OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle)
{
    if (callback[0] && !strcmp(callback, "OnKaProbe"))
    {
        new b[64];
        format(b, sizeof(b), "probe_ms=%d probe_errno=%d probe_end=OnQueryError\n", GetTickCount() - g_T0, errorid);
        WriteText("ka_res.txt", b);
    }
    else if (callback[0] && !strcmp(callback, "OnKaBack"))
    {
        g_Stage = 2;
        g_RetryAt = GetTickCount() + 1000;
    }
    return 1;
}

public PollKa()
{
    if (g_Stage == 0 && fexist("ka_go.txt"))
    {
        g_Stage = 1;
        g_T0 = GetTickCount();
        mysql_tquery(g_Db, "SELECT 2", "OnKaProbe");
    }
    else if (g_Stage == 1 && fexist("ka_unblocked.txt"))
    {
        g_Stage = 3;
        mysql_tquery(g_Db, "SELECT 3", "OnKaBack");
    }
    else if (g_Stage == 2 && GetTickCount() >= g_RetryAt)
    {
        g_Stage = 3;
        mysql_tquery(g_Db, "SELECT 3", "OnKaBack");
    }
    return 1;
}
EOF
compile_pwn "${WORK}/keepalive_linux.pwn" "${WORK}/samp/gamemodes/keepalive_linux.amx"
sed -i 's/golden_linux/keepalive_linux/' "${WORK}/samp/server.cfg"
KS="${WORK}/samp/scriptfiles"
rm -f "${KS}/ka_host.txt" "${KS}/ka_ready.txt" "${KS}/ka_go.txt" "${KS}/ka_res.txt" "${KS}/ka_unblocked.txt" "${KS}/ka_back.txt"

docker rm -f db-keepalive >/dev/null 2>&1 || true
# No published port: the server connects to the container IP directly (no docker-proxy).
docker run -d --name db-keepalive \
  -e MYSQL_ROOT_PASSWORD=rootpass \
  -e MYSQL_DATABASE=samp_test \
  -e MYSQL_USER=testuser \
  -e MYSQL_PASSWORD=testpass \
  mariadb:10.11
wait_db db-keepalive
DB_IP=$(docker inspect -f '{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}' db-keepalive)
printf "%s\n" "${DB_IP}" > "${KS}/ka_host.txt"

(cd "${WORK}/samp" && exec ./samp03svr >/dev/null 2>&1) &
SAMP_PID=$!
if ! wait_for_file 30 "${KS}/ka_ready.txt"; then
  kill -9 "${SAMP_PID}" 2>/dev/null || true
  echo "[FAIL] keepalive: the server did not connect to ${DB_IP}" >&2
  exit 1
fi

sudo iptables -I OUTPUT -d "${DB_IP}" -p tcp --dport 3306 -j DROP
sudo iptables -I INPUT -s "${DB_IP}" -p tcp --sport 3306 -j DROP
sleep 175
touch "${KS}/ka_go.txt"
wait_for_file 30 "${KS}/ka_res.txt" || true
sudo iptables -D OUTPUT -d "${DB_IP}" -p tcp --dport 3306 -j DROP || true
sudo iptables -D INPUT -s "${DB_IP}" -p tcp --sport 3306 -j DROP || true
touch "${KS}/ka_unblocked.txt"
wait_for_file 60 "${KS}/ka_back.txt" || true
t_wait=0
while kill -0 "${SAMP_PID}" 2>/dev/null && [ "${t_wait}" -lt 10 ]; do
  sleep 1
  t_wait=$((t_wait + 1))
done
kill -9 "${SAMP_PID}" 2>/dev/null || true
docker rm -f db-keepalive

KA_RES=$(cat "${KS}/ka_res.txt" 2>/dev/null || true)
KA_BACK=$(cat "${KS}/ka_back.txt" 2>/dev/null || true)
echo "keepalive: ${KA_RES:-no result} | ${KA_BACK:-no answer after the rules were removed}"
KA_MS=$(echo "${KA_RES}" | sed -n 's/^probe_ms=\([0-9]*\) .*/\1/p')
if [ -z "${KA_MS}" ] || [ "${KA_MS}" -gt 10000 ]; then
  echo "[FAIL] keepalive: the query sent after 175 s of dropped traffic did not end within 10 s" >&2
  exit 1
fi
if [ "${KA_BACK}" != "back_ok=1" ]; then
  echo "[FAIL] keepalive: no successful query after the rules were removed" >&2
  exit 1
fi
echo "[PASS] keepalive: ${KA_MS} ms after 175 s of dropped traffic; query works again after the rules were removed"
