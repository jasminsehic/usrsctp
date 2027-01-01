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
CAPTURE_FILE=

cleanup() {
    if [ -n "$SERVER_PID" ]; then kill "$SERVER_PID" 2>/dev/null || true; wait "$SERVER_PID" 2>/dev/null || true; fi
    if [ -n "$CAPTURE_PID" ]; then kill -INT "$CAPTURE_PID" 2>/dev/null || true; wait "$CAPTURE_PID" 2>/dev/null || true; fi
    if [ -n "$CAPTURE_FILE" ]; then rm -f "$CAPTURE_FILE"; fi
    if [ "$RESTORE" = 1 ]; then
        sysctl -w "net.sctp.udp_port=$OLD_UDP" >/dev/null 2>&1 || true
        sysctl -w "net.sctp.intl_enable=$OLD_INTL" >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT HUP INT TERM

[ "$(uname -s)" = Linux ] || { echo "Linux only." >&2; exit 2; }
[ "$(id -u)" -eq 0 ] || { echo "Run as root." >&2; exit 2; }
for cmd in sysctl tcpdump python3; do command -v "$cmd" >/dev/null 2>&1 || { echo "Missing command: $cmd" >&2; exit 1; }; done
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)
# SCTP is built into the planned vanilla guest kernel. Only load a module
# when the SCTP sysctl interface is not already present.
if [ ! -r /proc/sys/net/sctp/udp_port ]; then
    command -v modprobe >/dev/null 2>&1 || { echo "SCTP sysctl interface is absent and modprobe is unavailable." >&2; exit 1; }
    modprobe sctp
fi
[ -r /proc/sys/net/sctp/udp_port ] || { echo "Linux SCTP support is unavailable (/proc/sys/net/sctp/udp_port missing)." >&2; exit 1; }
[ -r /proc/sys/net/sctp/intl_enable ] || { echo "Linux SCTP I-DATA sysctl is unavailable (/proc/sys/net/sctp/intl_enable missing)." >&2; exit 1; }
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
if [ ! -x "$HERE/idata-linux-kernel-server" ] || [ ! -x "$HERE/idata-usrsctp-client" ]; then
    make -C "$HERE"
fi

run_case() {
    mode=$1
    dir="$OUT/$mode"
    mkdir -p "$dir"
    CAPTURE_FILE="/tmp/linux-idata-fsn-$mode.pcap"
    rm -f "$CAPTURE_FILE"
    tcpdump -i lo -s 0 -nn -U -w "$CAPTURE_FILE" \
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
    cp "$CAPTURE_FILE" "$dir/linux-idata-fsn.pcap"
    rm -f "$CAPTURE_FILE"
    CAPTURE_FILE=
    set +e
    python3 "$HERE/decode-idata.py" "$dir/linux-idata-fsn.pcap" >"$dir/idata-chunks.csv" 2>"$dir/decoder.log"
    decoder_status=$?
    set -e
    decoded_lines=$(wc -l <"$dir/idata-chunks.csv" 2>/dev/null || echo 0)
    {
        echo "mode=$mode"
        echo "client_exit=$client_status"
        echo "server_exit=$server_status"
        echo "decoder_exit=$decoder_status"
        echo "decoded_csv_lines=$decoded_lines"
        echo "capture=$dir/linux-idata-fsn.pcap"
        echo "decoded_chunks=$dir/idata-chunks.csv"
    } | tee "$dir/result.txt"
    [ "$client_status" -eq 0 ] && [ "$server_status" -eq 0 ] &&
        [ "$decoder_status" -eq 0 ] && [ "$decoded_lines" -gt 1 ]
}
RESULT=0
if run_case single; then :; else RESULT=1; fi
if run_case interleaved; then :; else RESULT=1; fi
echo "Evidence bundle: $OUT"
echo "Compare single-message fragmentation with two-stream interleaving. A timeout alone does not prove an FSN defect."
exit "$RESULT"
