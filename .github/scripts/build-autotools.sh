#!/bin/sh
set -eu

MAKE_CMD=${1:-make}
BUILD_TIMEOUT_SECONDS=${BUILD_TIMEOUT_SECONDS:-1800}

run_with_timeout() {
  limit=$1
  label=$2
  shift 2
  echo "== START: $label (timeout ${limit}s) =="
  "$@" &
  command_pid=$!
  (
    elapsed=0
    while kill -0 "$command_pid" 2>/dev/null; do
      if [ "$elapsed" -ge "$limit" ]; then
        echo "== TIMEOUT: $label after ${limit}s ==" >&2
        if [ "${SCTP_TIMEOUT_DIAGNOSTICS:-0}" = "1" ]; then
          echo "== PROCESS DIAGNOSTICS: pid $command_pid ==" >&2
          ps -axlww >&2 || true
          if command -v procstat >/dev/null 2>&1; then
            procstat -t "$command_pid" >&2 || true
            procstat -f "$command_pid" >&2 || true
            procstat -v "$command_pid" >&2 || true
            procstat -k "$command_pid" >&2 || true
          fi
          if command -v fstat >/dev/null 2>&1; then fstat -p "$command_pid" >&2 || true; fi
          if command -v gdb >/dev/null 2>&1; then
            gdb -batch -ex "set pagination off" -ex "thread apply all bt" -p "$command_pid" >&2 || true
          fi
          echo "== END PROCESS DIAGNOSTICS ==" >&2
        fi
        kill -TERM "$command_pid" 2>/dev/null || exit 0
        sleep 5
        kill -KILL "$command_pid" 2>/dev/null || true
        exit 0
      fi
      sleep 1
      elapsed=$((elapsed + 1))
    done
  ) &
  watchdog_pid=$!
  if wait "$command_pid"; then status=0; else status=$?; fi
  kill "$watchdog_pid" 2>/dev/null || true
  wait "$watchdog_pid" 2>/dev/null || true
  echo "== END: $label (exit $status) =="
  return "$status"
}

echo "== Autotools build =="
run_with_timeout "$BUILD_TIMEOUT_SECONDS" "bootstrap" ./bootstrap
run_with_timeout "$BUILD_TIMEOUT_SECONDS" "configure" ./configure
run_with_timeout "$BUILD_TIMEOUT_SECONDS" "Autotools make" "$MAKE_CMD" -j2
