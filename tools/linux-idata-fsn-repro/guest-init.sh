#!/bin/sh
set +e
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
mount -t proc proc /proc 2>/dev/null
mount -t sysfs sysfs /sys 2>/dev/null
mount -t devtmpfs devtmpfs /dev 2>/dev/null
mkdir -p /dev/pts /mnt/host
mount -t devpts devpts /dev/pts 2>/dev/null
mount -t 9p -o trans=virtio,version=9p2000.L hostshare /mnt/host
shutdown_guest() {
    sync
    if command -v busybox >/dev/null 2>&1; then
        busybox poweroff -f
    fi
    if command -v poweroff >/dev/null 2>&1; then
        poweroff -f
    fi
    echo "ERROR: no guest poweroff command succeeded" >/dev/console
    # PID 1 must not exit and trigger a kernel panic if shutdown is unavailable.
    while :; do sleep 3600; done
}
if [ ! -d /mnt/host ]; then
    echo "FAIL: host evidence share is not mounted" >/guest-result.txt
    shutdown_guest
    exit 1
fi

OUT=/mnt/host
ip link set lo up || {
    echo "FAIL: unable to bring up guest loopback interface" >"$OUT/guest-result.txt"
    sync
    shutdown_guest
    exit 1
}
mkdir -p "$OUT/guest-diagnostics"
D="$OUT/guest-diagnostics"
capture_state() {
    tag=$1
    uname -a >"$D/uname-$tag.txt" 2>&1
    cat /proc/version >"$D/proc-version-$tag.txt" 2>&1
    cat /etc/os-release >"$D/os-release-$tag.txt" 2>&1
    cat /proc/sys/kernel/tainted >"$D/tainted-$tag.txt" 2>&1
    dmesg >"$D/dmesg-$tag.txt" 2>&1
    ip -details addr show >"$D/ip-addresses-$tag.txt" 2>&1
    sysctl -a 2>&1 | grep '^net\.sctp\.' >"$D/net-sctp-sysctls-$tag.txt"
    cat /proc/net/sctp/eps >"$D/sctp-eps-$tag.txt" 2>&1
    cat /proc/net/sctp/assocs >"$D/sctp-assocs-$tag.txt" 2>&1
}
capture_state before
TAINT_BEFORE=$(cat /proc/sys/kernel/tainted 2>/dev/null)
if [ "$TAINT_BEFORE" != 0 ]; then
    echo "FAIL: guest kernel tainted before test: $TAINT_BEFORE" | tee "$OUT/guest-result.txt"
    capture_state after
    sync
    shutdown_guest
    exit 1
fi

cd /opt/usrsctp/tools/linux-idata-fsn-repro
export LD_LIBRARY_PATH=/usr/local/lib
./run-linux.sh "$OUT/test-evidence"
TEST_STATUS=$?
capture_state after
TAINT_AFTER=$(cat /proc/sys/kernel/tainted 2>/dev/null)
if [ "$TEST_STATUS" -eq 0 ] && [ "$TAINT_AFTER" = 0 ]; then
    echo "PASS: tests completed and guest taint remained zero" >"$OUT/guest-result.txt"
    RESULT=0
else
    {
        echo "FAIL: test_exit=$TEST_STATUS taint_before=$TAINT_BEFORE taint_after=$TAINT_AFTER"
    } >"$OUT/guest-result.txt"
    RESULT=1
fi
sync
shutdown_guest
exit "$RESULT"
