#!/usr/bin/env bash
set -Eeuo pipefail

# Build a clean, current upstream mainline x86-64 kernel for preliminary
# QEMU testing. This deliberately uses a shallow clone of torvalds/linux.
# It does NOT replace the signed kernel.org release build required for
# formal vanilla-kernel acceptance.

ROOT_DIR=${ROOT_DIR:-"$PWD/linux-idata-kernel-build"}
SRC_DIR=${SRC_DIR:-"$ROOT_DIR/linux"}
OUT_DIR=${OUT_DIR:-"$ROOT_DIR/output"}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
KERNEL_REPO=${KERNEL_REPO:-https://github.com/torvalds/linux.git}
KERNEL_BRANCH=${KERNEL_BRANCH:-master}

die() { echo "ERROR: $*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "Missing required command: $1"; }

for cmd in git make gcc bc bison flex openssl perl python3; do need "$cmd"; done
[[ "$(uname -m)" == x86_64 ]] || die "This build script currently targets x86_64 hosts."

mkdir -p "$ROOT_DIR" "$OUT_DIR"
ROOT_DIR=$(cd "$ROOT_DIR" && pwd)
SRC_DIR="$ROOT_DIR/linux"
OUT_DIR=$(cd "$OUT_DIR" && pwd)

if [[ -e "$SRC_DIR" ]]; then
    [[ -d "$SRC_DIR/.git" ]] || die "$SRC_DIR exists but is not a Git checkout."
    [[ -z "$(git -C "$SRC_DIR" status --porcelain)" ]] || die "Source checkout is dirty; refusing to overwrite local changes."
    git -C "$SRC_DIR" fetch --depth=1 origin "$KERNEL_BRANCH"
    git -C "$SRC_DIR" checkout --detach FETCH_HEAD
else
    git clone --depth=1 --single-branch --branch "$KERNEL_BRANCH" "$KERNEL_REPO" "$SRC_DIR"
fi

COMMIT=$(git -C "$SRC_DIR" rev-parse HEAD)
VERSION=$(make -s -C "$SRC_DIR" kernelversion)
BUILD_DIR="$ROOT_DIR/build-$VERSION"
# Never reuse object files from a previous mainline commit with the same version.
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

{
    echo "repository=$KERNEL_REPO"
    echo "branch=$KERNEL_BRANCH"
    echo "commit=$COMMIT"
    echo "kernel_version=$VERSION"
    echo "source_dirty=$(git -C "$SRC_DIR" status --porcelain | wc -l)"
    echo "build_host=$(uname -a)"
    echo "build_date_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "jobs=$JOBS"
    echo "qemu_note=This script builds the kernel only; a guest rootfs and QEMU launch are separate steps."
    echo
    git -C "$SRC_DIR" show -s --format=fuller HEAD
} > "$OUT_DIR/source-and-build-metadata.txt"

make -C "$SRC_DIR" O="$BUILD_DIR" x86_64_defconfig

# Keep SCTP in-tree and built-in, and include the virtual devices/filesystems
# needed by the planned QEMU guest and host evidence-directory export.
"$SRC_DIR/scripts/config" --file "$BUILD_DIR/.config" \
    --enable NET \
    --enable INET \
    --enable IP_SCTP \
    --enable PROC_FS \
    --enable SYSFS \
    --enable TMPFS \
    --enable DEVTMPFS \
    --enable DEVTMPFS_MOUNT \
    --enable BLK_DEV_INITRD \
    --enable SERIAL_8250 \
    --enable SERIAL_8250_CONSOLE \
    --enable VIRTIO \
    --enable VIRTIO_PCI \
    --enable VIRTIO_BLK \
    --enable VIRTIO_NET \
    --enable NET_9P \
    --enable NET_9P_VIRTIO \
    --enable 9P_FS
make -C "$SRC_DIR" O="$BUILD_DIR" olddefconfig

grep -qx 'CONFIG_IP_SCTP=y' "$BUILD_DIR/.config" || die "CONFIG_IP_SCTP is not built in."
grep -qx 'CONFIG_INET=y' "$BUILD_DIR/.config" || die "CONFIG_INET is not enabled."
grep -qx 'CONFIG_NET=y' "$BUILD_DIR/.config" || die "CONFIG_NET is not enabled."

make -C "$SRC_DIR" O="$BUILD_DIR" -j"$JOBS" bzImage

ARCH_OUT="$BUILD_DIR/arch/x86/boot/bzImage"
[[ -s "$ARCH_OUT" ]] || die "Kernel image was not produced: $ARCH_OUT"
cp "$ARCH_OUT" "$OUT_DIR/bzImage"
cp "$BUILD_DIR/.config" "$OUT_DIR/kernel.config"
cp "$BUILD_DIR/System.map" "$OUT_DIR/System.map"
cp "$BUILD_DIR/vmlinux" "$OUT_DIR/vmlinux"

{
    echo "kernel_version=$VERSION"
    echo "commit=$COMMIT"
    echo "image=$OUT_DIR/bzImage"
    echo "config=$OUT_DIR/kernel.config"
    echo "sha256:"
    sha256sum "$OUT_DIR/bzImage" "$OUT_DIR/kernel.config"
} > "$OUT_DIR/build-result.txt"

echo "Kernel build complete."
echo "  Version: $VERSION"
echo "  Commit:  $COMMIT"
echo "  Image:   $OUT_DIR/bzImage"
echo "  Config:  $OUT_DIR/kernel.config"
echo "  Metadata:$OUT_DIR/source-and-build-metadata.txt"
echo
echo "This is a shallow GitHub mainline build for preliminary testing."
echo "It is not the signed kernel.org release build required for final acceptance."
