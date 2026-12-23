#!/bin/sh
set -eu

BUILD_TIMEOUT_SECONDS=${BUILD_TIMEOUT_SECONDS:-1800}
CROSS_BUILD_DIR=${CMAKE_CROSS_BUILD_DIR:-build-switch}
CROSS_INSTALL_PREFIX=${CMAKE_CROSS_INSTALL_PREFIX:-"$CROSS_BUILD_DIR/install"}
CROSS_BUILD_TYPE=${CMAKE_CROSS_BUILD_TYPE:-Release}
CMAKE_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-2}

run_with_timeout() {
  limit=$1
  label=$2
  shift 2
  echo "== START: $label (timeout ${limit}s) =="
  if timeout --signal=TERM --kill-after=5s "${limit}s" "$@"; then
    status=0
  else
    status=$?
  fi
  echo "== END: $label (exit $status) =="
  return "$status"
}

: "${DEVKITPRO:?DEVKITPRO must point to the devkitPro installation}"
DEVKITA64="$DEVKITPRO/devkitA64"
LIBNX="$DEVKITPRO/libnx"
CC="$DEVKITA64/bin/aarch64-none-elf-gcc"
AR="$DEVKITA64/bin/aarch64-none-elf-ar"
RANLIB="$DEVKITA64/bin/aarch64-none-elf-ranlib"

for tool in "$CC" "$AR" "$RANLIB"; do
  test -x "$tool" || { echo "Required Switch tool not found: $tool" >&2; exit 1; }
done
test -d "$LIBNX/include" || { echo "libnx headers not found: $LIBNX/include" >&2; exit 1; }

SWITCH_CFLAGS="-D__SWITCH__ -D_DEFAULT_SOURCE=1 -I$LIBNX/include -march=armv8-a -mtune=cortex-a57 -mtp=soft -fPIE"

echo "== Nintendo Switch CMake cross-build =="
echo "== Compiler: $CC =="
echo "== Build directory: $CROSS_BUILD_DIR =="

run_with_timeout "$BUILD_TIMEOUT_SECONDS" "CMake configure $CROSS_BUILD_DIR" cmake -S . -B "$CROSS_BUILD_DIR" -G "Unix Makefiles" \
  -DCMAKE_SYSTEM_NAME=Generic \
  -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER="$CC" \
  -DCMAKE_AR="$AR" \
  -DCMAKE_RANLIB="$RANLIB" \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_C_FLAGS_INIT="$SWITCH_CFLAGS" \
  -DCMAKE_BUILD_TYPE="$CROSS_BUILD_TYPE" \
  -DCMAKE_INSTALL_PREFIX="$CROSS_INSTALL_PREFIX" \
  -Dsctp_build_shared_lib=OFF \
  -Dsctp_build_programs=OFF \
  -Dsctp_build_fuzzer=OFF \
  -Dsctp_werror=OFF \
  -Dsctp_debug=OFF \
  -Dsctp_inet=ON \
  -Dsctp_inet6=OFF \
  -DSCTP_USE_MBEDTLS_SHA1=OFF

run_with_timeout "$BUILD_TIMEOUT_SECONDS" "CMake build $CROSS_BUILD_DIR" cmake --build "$CROSS_BUILD_DIR" --parallel "$CMAKE_PARALLEL_LEVEL" --verbose
run_with_timeout "$BUILD_TIMEOUT_SECONDS" "CMake install $CROSS_BUILD_DIR" cmake --install "$CROSS_BUILD_DIR"

test -s "$CROSS_INSTALL_PREFIX/lib/libusrsctp.a"
test -f "$CROSS_INSTALL_PREFIX/include/usrsctp.h"
echo "== Cross-compiled library installed =="
ls -lh "$CROSS_INSTALL_PREFIX/lib/libusrsctp.a"
echo "== CTest skipped: cross-compiled target cannot execute on the build host =="
echo "== Runtime tests are delegated to the Switch runner =="
