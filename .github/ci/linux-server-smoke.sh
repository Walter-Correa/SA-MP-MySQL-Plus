#!/usr/bin/env bash
set -euo pipefail

DISTRO_NAME="${1:-unknown}"
echo "=== Linux Server Smoke Test on ${DISTRO_NAME} ==="

if command -v apt-get >/dev/null 2>&1; then
  export DEBIAN_FRONTEND=noninteractive
  if grep -qi "bullseye" /etc/os-release 2>/dev/null; then
    cat > /etc/apt/sources.list <<'EOF'
deb http://archive.debian.org/debian bullseye main
deb http://archive.debian.org/debian bullseye-updates main
deb http://archive.debian.org/debian-security bullseye-security main
EOF
    rm -f /etc/apt/sources.list.d/*
  fi
  dpkg --add-architecture i386
  apt-get -o Acquire::Check-Valid-Until=false update </dev/null
  apt-get -o Acquire::Check-Valid-Until=false install -y --no-install-recommends \
    ca-certificates curl unzip tar gzip \
    libc6:i386 libstdc++6:i386 libgcc-s1:i386 libatomic1:i386 </dev/null
elif command -v dnf >/dev/null 2>&1; then
  dnf install -y --allowerasing ca-certificates curl unzip tar gzip glibc.i686 libstdc++.i686 libatomic.i686 </dev/null
elif command -v yum >/dev/null 2>&1; then
  if grep -qi "CentOS Linux 7" /etc/os-release 2>/dev/null; then
    sed -i 's|^mirrorlist=|#mirrorlist=|g; s|^#baseurl=http://mirror.centos.org|baseurl=http://vault.centos.org|g' /etc/yum.repos.d/CentOS-*.repo
  fi
  yum install -y ca-certificates curl unzip tar gzip glibc.i686 libstdc++.i686 libatomic.i686 </dev/null
else
  echo "Unsupported package manager in container!"
  exit 1
fi

WORK="/tmp/mysqlplus-smoke"
rm -rf "${WORK}"
mkdir -p "${WORK}/dl" "${WORK}/inc" "${WORK}/pkg"
unzip -q /workspace/linux-pkg/SA-MP-MySQL-Plus-Linux.zip -d "${WORK}/pkg"

SAMP_R2_URL="https://raw.githubusercontent.com/Se8870/SAMP-File-Archive/master/archives/samp037svr_R2-2-1.tar.gz"
SAMP_R2_SHA="83b274c214aa42331fa147ded69278658816e8f4fdce6f285e3bcd0198e1e596"
SAMP_DL_URL="https://raw.githubusercontent.com/KrustyKoyle/files.sa-mp.com-Archive/master/samp03DLsvr_R1.tar.gz"
SAMP_DL_SHA="59db9845b0c28688ff4da35970b36da12d962021ffb372e14ee3559d59ce3ece"
SAMP_INC_URL="https://raw.githubusercontent.com/Se8870/SAMP-File-Archive/master/archives/samp037_svr_R2-2-1_win32.zip"
SAMP_INC_SHA="781db1d35a3d74fee84952d8d22731c8abbc78cc6baa571b65bd4d5d366fbe78"
OMP_URL="https://github.com/openmultiplayer/open.mp/releases/download/v1.6.7.3218/open.mp-linux-x86.tar.gz"
OMP_SHA="0f7bfe70bb68ea780fe24a910b69412046e53d10feb65a9d4a9de8ff1f7f1329"
PAWNC_URL="https://github.com/pawn-lang/compiler/releases/download/v3.10.10/pawnc-3.10.10-linux.tar.gz"
PAWNC_SHA="9bbb1df6e933318fce1fa61951e4196b70613c637a5a1d4c96937e147c18468d"

curl -fsSL "${SAMP_R2_URL}"  -o "${WORK}/dl/samp_r2.tar.gz"
curl -fsSL "${SAMP_DL_URL}"  -o "${WORK}/dl/samp_dl.tar.gz"
curl -fsSL "${SAMP_INC_URL}" -o "${WORK}/dl/samp_inc.zip"
curl -fsSL "${OMP_URL}"      -o "${WORK}/dl/omp.tar.gz"
curl -fsSL "${PAWNC_URL}"    -o "${WORK}/dl/pawnc.tar.gz"

printf "%s  %s\n" \
  "${SAMP_R2_SHA}"  "${WORK}/dl/samp_r2.tar.gz" \
  "${SAMP_DL_SHA}"  "${WORK}/dl/samp_dl.tar.gz" \
  "${SAMP_INC_SHA}" "${WORK}/dl/samp_inc.zip" \
  "${OMP_SHA}"      "${WORK}/dl/omp.tar.gz" \
  "${PAWNC_SHA}"    "${WORK}/dl/pawnc.tar.gz" | sha256sum -c -

mkdir -p "${WORK}/r2" "${WORK}/dl_srv" "${WORK}/omp" "${WORK}/pawnc"
tar -xzf "${WORK}/dl/samp_r2.tar.gz" -C "${WORK}/r2"
tar -xzf "${WORK}/dl/samp_dl.tar.gz" -C "${WORK}/dl_srv"
tar -xzf "${WORK}/dl/omp.tar.gz"     -C "${WORK}/omp"
tar -xzf "${WORK}/dl/pawnc.tar.gz"   -C "${WORK}/pawnc"
unzip -q -j "${WORK}/dl/samp_inc.zip" "pawno/include/*.inc" -d "${WORK}/inc"
cp "${WORK}/pkg/pawno/include/a_mysql.inc" "${WORK}/inc/a_mysql.inc"

cat > "${WORK}/smoke.pwn" <<'EOF'
#include <a_samp>
#include <a_mysql>

main() {}

public OnGameModeInit()
{
    mysql_log(ALL);
    new MySQLOpt:opt = mysql_init_options();
    mysql_set_option(opt, SERVER_PORT, 33306);
    mysql_set_option(opt, POOL_SIZE, 4);
    mysql_global_options(DUPLICATE_CONNECTIONS, true);
    printf("MYSQLPLUS_SMOKE_OK opt=%d", _:opt);
    SetTimer("ExitSmoke", 300, false);
    return 1;
}

public OnGameModeExit()
{
    printf("MYSQLPLUS_SMOKE_EXIT opt=%d", _:mysql_init_options());
    return 1;
}

forward ExitSmoke();
public ExitSmoke()
{
    SendRconCommand("exit");
    return 1;
}
EOF

PAWNC_DIR="${WORK}/pawnc/pawnc-3.10.10-linux"
chmod +x "${PAWNC_DIR}/bin/pawncc"
LD_LIBRARY_PATH="${PAWNC_DIR}/lib" "${PAWNC_DIR}/bin/pawncc" \
  "${WORK}/smoke.pwn" "-i${WORK}/inc" "-o${WORK}/smoke.amx" "-;+" "-(+"

run_samp_smoke() {
  local label="$1"
  local src_dir="$2"
  local port="$3"
  local rundir="${WORK}/run_${label}"
  rm -rf "${rundir}"
  cp -a "${src_dir}" "${rundir}"
  mkdir -p "${rundir}/plugins" "${rundir}/gamemodes" "${rundir}/logs/plugins"
  cp "${WORK}/pkg/plugins/mysql.so" "${rundir}/plugins/mysql.so"
  cp "${WORK}/smoke.amx" "${rundir}/gamemodes/smoke.amx"
  chmod +x "${rundir}/samp03svr"

  cat > "${rundir}/server.cfg" <<EOF
lanmode 0
rcon_password smokepass
maxplayers 10
port ${port}
hostname mysqlplus-smoke-${label}
gamemode0 smoke 1
plugins mysql.so
EOF

  pushd "${rundir}" >/dev/null
  timeout 15s ./samp03svr </dev/null >/dev/null 2>&1 || true
  popd >/dev/null

  echo "--- [${label}] server_log.txt ---"
  cat "${rundir}/server_log.txt"
  grep -qF "SA-MP-MySQL-Plus v" "${rundir}/server_log.txt"
  grep -qF "MYSQLPLUS_SMOKE_OK" "${rundir}/server_log.txt"
  grep -qF "SA-MP-MySQL-Plus unloaded." "${rundir}/server_log.txt"
  if grep -qiF "not registered" "${rundir}/server_log.txt"; then
    echo "ERROR: unregistered native in ${label}!"
    exit 1
  fi
}

run_omp_smoke() {
  local label="$1"
  local mode="$2"
  local port="$3"
  local rundir="${WORK}/run_${label}"
  rm -rf "${rundir}"
  cp -a "${WORK}/omp/Server" "${rundir}"
  mkdir -p "${rundir}/plugins" "${rundir}/components" "${rundir}/gamemodes" "${rundir}/logs/plugins"
  cp "${WORK}/smoke.amx" "${rundir}/gamemodes/smoke.amx"
  chmod +x "${rundir}/omp-server"

  if [ "${mode}" = "plugin" ]; then
    cp "${WORK}/pkg/plugins/mysql.so" "${rundir}/plugins/mysql.so"
    cat > "${rundir}/config.json" <<EOF
{
  "announce": false,
  "enable_query": true,
  "max_players": 10,
  "name": "mysqlplus-smoke-${label}",
  "network": {
    "port": ${port}
  },
  "pawn": {
    "main_scripts": ["smoke 1"],
    "legacy_plugins": ["mysql.so"]
  },
  "logging": {
    "enable": true,
    "use_timestamp": true,
    "timestamp_format": "[%Y-%m-%d %H:%M:%S]"
  }
}
EOF
  else
    cp "${WORK}/pkg/components/mysql.so" "${rundir}/components/mysql.so"
    cat > "${rundir}/config.json" <<EOF
{
  "announce": false,
  "enable_query": true,
  "max_players": 10,
  "name": "mysqlplus-smoke-${label}",
  "network": {
    "port": ${port}
  },
  "pawn": {
    "main_scripts": ["smoke 1"],
    "legacy_plugins": []
  },
  "logging": {
    "enable": true,
    "use_timestamp": true,
    "timestamp_format": "[%Y-%m-%d %H:%M:%S]"
  }
}
EOF
  fi

  pushd "${rundir}" >/dev/null
  set +e
  timeout 15s ./omp-server </dev/null >"${rundir}/console.log" 2>&1
  local rc=$?
  set -e
  popd >/dev/null

  if grep -qE "version .*GLIBC_.*not found" "${rundir}/console.log" 2>/dev/null; then
    echo "SKIP [${label}] on ${DISTRO_NAME}: omp-server binary itself requires newer glibc than glibc 2.17."
    return 0
  fi

  echo "--- [${label}] console.log (rc=${rc}) ---"
  cat "${rundir}/console.log"
  grep -qF "SA-MP-MySQL-Plus v" "${rundir}/console.log"
  grep -qF "MYSQLPLUS_SMOKE_OK" "${rundir}/console.log"
  grep -qF "SA-MP-MySQL-Plus unloaded." "${rundir}/console.log"
  if grep -qF "Tried to register native" "${rundir}/console.log"; then
    echo "ERROR: natives registered more than once in ${label}!"
    exit 1
  fi
  if ! grep -qE "MYSQLPLUS_SMOKE_EXIT opt=[1-9]" "${rundir}/console.log"; then
    echo "ERROR: the natives did not work in OnGameModeExit in ${label}!"
    exit 1
  fi
}

run_samp_smoke "samp037_r2" "${WORK}/r2/samp03" 17790
run_samp_smoke "samp03dl"   "${WORK}/dl_srv/samp03" 17791
run_omp_smoke  "omp_plugin" "plugin" 17792
run_omp_smoke  "omp_comp"   "component" 17793

echo "All smoke tests passed on ${DISTRO_NAME}!"
