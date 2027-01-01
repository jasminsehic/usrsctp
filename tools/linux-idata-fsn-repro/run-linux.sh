#!/bin/sh
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OUT=${1:-"$HERE/evidence-$(date -u +%Y%m%dT%H%M%SZ)"}
SCTP_PORT=${SCTP_PORT:-9899}
KERNEL_UDP_PORT=${KERNEL_UDP_PORT:-9899}
CLIENT_UDP_PORT=${CLIENT_UDP_PORT:-9900}
OLD_UDP=
OLD_INTL=
RESTORE=0
SERVER_PID=
CAPTURE_PID=

cleanup() {
    if [ -n "$SERVER_PID" ]; then kill "$SERVER_PID" 2>/dev/null || true; wait "$SERVER_PID" 2>/dev/null || true; fi
    if [ -n "$CAPTURE_PID" ]; then kill -INT "$CAPTURE_PID" 2>/dev/null || true; wait "$CAPTURE_PID" 2>/dev/null || true; fi
    if [ "$RESTORE" = 1 ]; then
        sysctl -w "net.sctp.udp_port=$OLD_UDP" >/dev/null 2>&1 || true
        sysctl -w "net.sctp.intl_enable=$OLD_INTL" >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT HUP INT TERM

[ "$(uname -s)" = Linux ] || { echo "Linux only." >&2; exit 2; }
[ "$(id -u)" -eq 0 ] || { echo "Run as root." >&2; exit 2; }
for cmd in modprobe sysctl tcpdump python3 make; do command -v "$cmd" >/dev/null 2>&1 || { echo "Missing command: $cmd" >&2; exit 1; }; done
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)
modprobe sctp
OLD_UDP=$(sysctl -n net.sctp.udp_port)
OLD_INTL=$(sysctl -n net.sctp.intl_enable)
RESTORE=1
sysctl -w "net.sctp.udp_port=$KERNEL_UDP_PORT"
sysctl -w net.sctp.intl_enable=1
{
    date -u
    uname -a
    cat /etc/os-release 2>/dev/null || true
    echo "SCTP_PORT=$SCTP_PORT KERNEL_UDP_PORT=$KERNEL_UDP_PORT CLIENT_UDP_PORT=$CLIENT_UDP_PORT"
    sysctl net.sctp.udp_port net.sctp.intl_enable
} >"$OUT/environment.txt"
make -C "$HERE"

run_case() {
    mode=$1
    dir="$OUT/$mode"
    mkdir -p "$dir"
    tcpdump -i lo -s 0 -nn -U -w "$dir/linux-idata-fsn.pcap" \
        "udp port $KERNEL_UDP_PORT or udp port $CLIENT_UDP_PORT" >"$dir/tcpdump.log" 2>&1 &
    CAPTURE_PID=$!
    sleep 1
    "$HERE/idata-linux-kernel-server" "$SCTP_PORT" "$mode" >"$dir/kernel-server.log" 2>&1 &
    SERVER_PID=$!
    n=0
    while ! grep -q '^READY ' "$dir/kernel-server.log"; do
        kill -0 "$SERVER_PID" 2>/dev/null || { cat "$dir/kernel-server.log" >&2; break; }
        n=$((n+1)); [ "$n" -lt 15 ] || break
        sleep 1
    done
    set +e
    "$HERE/idata-usrsctp-client" 127.0.0.1 "$SCTP_PORT" "$CLIENT_UDP_PORT" "$KERNEL_UDP_PORT" "$mode" >"$dir/usrsctp-client.log" 2>&1
    client_status=$?
    wait "$SERVER_PID"
    server_status=$?
    set -e
    SERVER_PID=
    kill -INT "$CAPTURE_PID" 2>/dev/null || true
    wait "$CAPTURE_PID" 2>/dev/null || true
    CAPTURE_PID=
    python3 "$HERE/decode-idata.py" "$dir/linux-idata-fsn.pcap" >"$dir/idata-chunks.csv" 2>"$dir/decoder.log" || true
    {
        echo "mode=$mode"
        echo "client_exit=$client_status"
        echo "server_exit=$server_status"
        echo "capture=$dir/linux-idata-fsn.pcap"
        echo "decoded_chunks=$dir/idata-chunks.csv"
    } | tee "$dir/result.txt"
}
run_case single
run_case interleaved
echo "Evidence bundle: $OUT"
echo "Compare single-message fragmentation with two-stream interleaving. A timeout alone does not prove an FSN defect."
