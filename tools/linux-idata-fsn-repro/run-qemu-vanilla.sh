#!/usr/bin/env bash
set -Eeuo pipefail

KERNEL_OUT=${KERNEL_OUT:?KERNEL_OUT must point to the kernel build output}
INITRD=${INITRD:?INITRD must point to the guest initramfs}
OUT_DIR=${OUT_DIR:?OUT_DIR must point to the host evidence directory}
QEMU_TIMEOUT=${QEMU_TIMEOUT:-30m}
QEMU=${QEMU:-qemu-system-x86_64}
die() { echo "ERROR: $*" >&2; exit 1; }
command -v "$QEMU" >/dev/null 2>&1 || die "Missing QEMU executable: $QEMU"
[[ -s "$KERNEL_OUT/bzImage" ]] || die "Missing kernel image"
[[ -s "$INITRD" ]] || die "Missing initramfs"
mkdir -p "$OUT_DIR"
OUT_DIR=$(cd "$OUT_DIR" && pwd)
{
    echo "qemu=$QEMU"
    echo "acceleration=TCG"
    echo "kernel=$KERNEL_OUT/bzImage"
    echo "initrd=$INITRD"
    echo "evidence_share=$OUT_DIR"
    echo "timeout=$QEMU_TIMEOUT"
    echo "host_uname=$(uname -a)"
    echo "host_os=$(cat /etc/os-release | tr '\n' ' ')"
    echo "host_cpu=$(nproc 2>/dev/null || echo unknown)"
    echo "host_date_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    printf 'command='
    printf '%q ' "$QEMU" -machine pc -accel tcg,thread=multi -cpu max -smp 2 -m 3072 -kernel "$KERNEL_OUT/bzImage" -initrd "$INITRD" -append 'console=ttyS0 rdinit=/init panic=-1 loglevel=7' -nographic -no-reboot -monitor none -virtfs "local,path=$OUT_DIR,mount_tag=hostshare,security_model=none,id=hostshare"
    echo
} > "$OUT_DIR/qemu-host-metadata.txt"
set +e
timeout --signal=TERM --kill-after=30s "$QEMU_TIMEOUT" "$QEMU" \
    -machine pc -accel tcg,thread=multi \
    -cpu max -smp 2 -m 3072 \
    -kernel "$KERNEL_OUT/bzImage" \
    -initrd "$INITRD" \
    -append 'console=ttyS0 rdinit=/init panic=-1 loglevel=7' \
    -nographic -no-reboot -monitor none \
    -virtfs "local,path=$OUT_DIR,mount_tag=hostshare,security_model=none,id=hostshare" \
    >"$OUT_DIR/qemu-console.log" 2>&1
QEMU_STATUS=$?
set -e
echo "qemu_exit=$QEMU_STATUS" >> "$OUT_DIR/qemu-host-metadata.txt"
[[ -s "$OUT_DIR/guest-result.txt" ]] || die "Guest did not write guest-result.txt; inspect qemu-console.log"
cat "$OUT_DIR/guest-result.txt"
grep -q '^PASS:' "$OUT_DIR/guest-result.txt" || die "Guest validation did not pass"
[[ "$QEMU_STATUS" -eq 0 ]] || die "QEMU exited with status $QEMU_STATUS"
echo "PASS: QEMU guest completed; evidence at $OUT_DIR"
