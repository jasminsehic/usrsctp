#!/bin/sh
set -eu

MAKE_CMD=${1:-make}
MAKE_PROGRAM=$(command -v "$MAKE_CMD")
BUILD_ROOT=${BUILD_ROOT:-build-cmake}

echo "== Autotools build =="
./bootstrap
./configure
"$MAKE_CMD" -j2
"$MAKE_CMD" distclean

echo "== CMake feature matrix =="
for config in "ON ON ON" "ON ON OFF" "ON OFF ON" "ON OFF OFF" "OFF ON ON" "OFF ON OFF"; do
  set -- $config
  inet=$1
  inet6=$2
  invariants=$3
  build_dir="${BUILD_ROOT}-${inet}-${inet6}-${invariants}"

  echo "== INET=$inet INET6=$inet6 INVARIANTS=$invariants =="
  cmake -S . -B "$build_dir" -G "Unix Makefiles" \
    -DCMAKE_MAKE_PROGRAM="$MAKE_PROGRAM" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -Dsctp_debug=ON \
    -Dsctp_invariants="$invariants" \
    -Dsctp_inet="$inet" \
    -Dsctp_inet6="$inet6" \
    -Dsctp_build_programs=ON \
    -Dsctp_build_fuzzer=OFF
  cmake --build "$build_dir" --parallel 2
  "$build_dir/programs/ekr_loop"
  "$build_dir/programs/ekr_loop_upcall"

  if [ "$inet" = ON ] && [ "$inet6" = ON ] && [ "$invariants" = ON ]; then
    if [ -x "$build_dir/programs/test_close_race" ]; then
      "$build_dir/programs/test_close_race" 1000 input
      "$build_dir/programs/test_close_race" 1000 timer
      "$build_dir/programs/test_close_race" 1000 listen
    fi
    if [ -x "$build_dir/programs/test_partial_delivery_race" ]; then
      "$build_dir/programs/test_partial_delivery_race" 20000 ordered
      "$build_dir/programs/test_partial_delivery_race" 20000 unordered
    fi
  fi
done
