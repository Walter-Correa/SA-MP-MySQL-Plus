#!/usr/bin/env bash
set -euo pipefail

# Build 32-bit x86 SA-MP-MySQL-Plus inside manylinux2014_i686 (GCC 10, glibc <= 2.17).
if [ -f /opt/rh/devtoolset-10/enable ]; then
  # The enable script reads variables that may be unset (MANPATH), which "set -u" rejects.
  set +u
  # shellcheck disable=SC1091
  source /opt/rh/devtoolset-10/enable
  set -u
fi

if command -v yum >/dev/null 2>&1; then
  if ls /etc/yum.repos.d/CentOS-*.repo >/dev/null 2>&1; then
    sed -i 's|^mirrorlist=|#mirrorlist=|g; s|^#baseurl=http://mirror.centos.org|baseurl=http://vault.centos.org|g' /etc/yum.repos.d/CentOS-*.repo
  fi
  yum install -y perl-core perl-IPC-Cmd </dev/null
fi

if ! command -v cmake >/dev/null 2>&1; then
  PY_PIP=$(command -v pip3 || find /opt/python -name pip3 -type f 2>/dev/null | head -n 1 || true)
  if [ -n "${PY_PIP}" ]; then
    "${PY_PIP}" install --no-cache-dir cmake==3.30.5
  else
    echo "Error: cmake not found and no pip3 available to install fixed CMake."
    exit 1
  fi
fi

OPENSSL_VER="3.5.10"
OPENSSL_TAR="openssl-${OPENSSL_VER}.tar.gz"
OPENSSL_URL="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VER}/${OPENSSL_TAR}"
OPENSSL_SHA256="809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03"
OPENSSL_PREFIX="/opt/openssl-x86"

if [ ! -f "${OPENSSL_PREFIX}/lib/libssl.a" ] || [ ! -f "${OPENSSL_PREFIX}/lib/libcrypto.a" ]; then
  WORK_OSSL="/tmp/openssl-build"
  rm -rf "${WORK_OSSL}"
  mkdir -p "${WORK_OSSL}"
  curl -fsSL "${OPENSSL_URL}" -o "${WORK_OSSL}/${OPENSSL_TAR}"
  echo "${OPENSSL_SHA256}  ${WORK_OSSL}/${OPENSSL_TAR}" | sha256sum -c -
  tar -xzf "${WORK_OSSL}/${OPENSSL_TAR}" -C "${WORK_OSSL}"
  pushd "${WORK_OSSL}/openssl-${OPENSSL_VER}" >/dev/null
  # Disable __atomic_is_lock_free in OpenSSL because linux-x86 does not link libatomic.
  ./Configure linux-x86 \
    --prefix="${OPENSSL_PREFIX}" \
    --libdir=lib \
    no-shared \
    no-tests \
    no-apps \
    no-docs \
    -m32 \
    -fPIC \
    -DBROKEN_CLANG_ATOMICS
  make -j"$(nproc)" build_libs
  make install_dev
  popd >/dev/null
  rm -rf "${WORK_OSSL}"
fi

cmake -B build-linux \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="-m32" \
  -DCMAKE_CXX_FLAGS="-m32" \
  -DCMAKE_SHARED_LINKER_FLAGS="-m32" \
  -DOPENSSL_ROOT_DIR="${OPENSSL_PREFIX}" \
  -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DMYSQLPLUS_BUILD_PLUGIN=ON \
  -DMYSQLPLUS_WARNINGS_AS_ERRORS=ON

cmake --build build-linux --target mysql --parallel "$(nproc)"

SO_PATH="build-linux/bin/mysql.so"
if [ ! -f "${SO_PATH}" ]; then
  echo "Error: ${SO_PATH} was not produced!"
  exit 1
fi

strip --strip-unneeded "${SO_PATH}"

echo "=== Verifying ELF dependencies, symbol versions, stack, and exports ==="
NEEDED_LIBS=$(readelf -d "${SO_PATH}" | awk -F'[][]' '/\(NEEDED\)/ {print $2}' | sort -u)
echo "NEEDED libraries:"
echo "${NEEDED_LIBS}"
for lib in ${NEEDED_LIBS}; do
  case "${lib}" in
    libc.so.6|libm.so.6|libdl.so.2|libpthread.so.0|librt.so.1|ld-linux.so.2)
      ;;
    *)
      echo "Verification failed: forbidden NEEDED dependency '${lib}'!"
      exit 1
      ;;
  esac
done

if readelf -V "${SO_PATH}" | grep -qE "GLIBCXX_|CXXABI_|GCC_"; then
  echo "Verification failed: dynamic GLIBCXX/CXXABI/GCC dependency detected!"
  readelf -V "${SO_PATH}" | grep -E "GLIBCXX_|CXXABI_|GCC_"
  exit 1
fi

HIGH_GLIBC=$(readelf -V "${SO_PATH}" | grep -oE "GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?" | sort -u | while read -r ver; do
  num=${ver#GLIBC_}
  maj=${num%%.*}
  rest=${num#*.}
  min=${rest%%.*}
  if [ "${maj}" -gt 2 ] || { [ "${maj}" -eq 2 ] && [ "${min}" -gt 17 ]; }; then
    echo "${ver}"
  fi
done || true)
if [ -n "${HIGH_GLIBC}" ]; then
  echo "Verification failed: GLIBC version > 2.17 required:"
  echo "${HIGH_GLIBC}"
  exit 1
fi

if readelf -lW "${SO_PATH}" | grep -E "GNU_STACK.*RWE"; then
  echo "Verification failed: executable GNU_STACK detected!"
  exit 1
fi

# Require every non-weak (U) undefined dynamic symbol to carry a GLIBC version.
UNDEF_NOGLIBC=$(nm -D --undefined-only "${SO_PATH}" | grep -E '^[[:space:]]*U ' | grep -vE '@GLIBC_' || true)
if [ -n "${UNDEF_NOGLIBC}" ]; then
  echo "Verification failed: undefined symbol without @GLIBC_ version detected!"
  echo "${UNDEF_NOGLIBC}"
  exit 1
fi

EXPORTS=$(nm -D --defined-only "${SO_PATH}" | awk '{print $3}' | sort -u)
EXPECTED=$(printf "AmxLoad\nAmxUnload\nComponentEntryPoint\nLoad\nProcessTick\nSupports\nUnload\n" | sort -u)
if [ "${EXPORTS}" != "${EXPECTED}" ]; then
  echo "Verification failed: unexpected dynamic exports!"
  echo "Expected:"
  echo "${EXPECTED}"
  echo "Actual:"
  echo "${EXPORTS}"
  exit 1
fi

echo "Linux ELF verification passed: glibc <= 2.17, static OpenSSL & libstdc++, non-exec stack, 7 exports."
