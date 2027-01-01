#!/usr/bin/env bash
set -Eeuo pipefail

REPO_ROOT=${REPO_ROOT:-"$PWD"}
ROOTFS=${ROOTFS:-"$PWD/.idata-ci/guest-rootfs"}
INITRD=${INITRD:-"$PWD/.idata-ci/guest-initramfs.cpio.gz"}
SUITE="$ROOTFS/opt/usrsctp"
die() { echo "ERROR: $*" >&2; exit 1; }
[[ "$(id -u)" -eq 0 ]] || die "Run this guest preparation script as root (the workflow invokes it through sudo)."
for cmd in debootstrap chroot cpio gzip tar; do command -v "$cmd" >/dev/null 2>&1 || die "Missing command: $cmd"; done
[[ -f "$REPO_ROOT/tools/linux-idata-fsn-repro/guest-init.sh" ]] || die "guest-init.sh is missing"
rm -rf "$ROOTFS" "$INITRD"
mkdir -p "$(dirname "$ROOTFS")"
debootstrap --arch=amd64 --variant=minbase noble "$ROOTFS" http://archive.ubuntu.com/ubuntu
chroot "$ROOTFS" /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get update
chroot "$ROOTFS" /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    bash build-essential busybox-static ca-certificates cmake coreutils grep gzip iproute2 \
    libsctp-dev libsctp1 make procps python3 pkg-config tcpdump tar util-linux
chroot "$ROOTFS" /bin/sh -c 'command -v busybox >/dev/null && busybox --list | grep -qx poweroff' || die "Guest busybox poweroff applet is unavailable"
mkdir -p "$SUITE"
tar -C "$REPO_ROOT" --exclude=.git --exclude=.idata-ci --exclude=build --exclude='build-*' -cf - . | tar -C "$SUITE" -xf -
chroot "$ROOTFS" cmake -S /opt/usrsctp -B /tmp/usrsctp-build \
    -Dsctp_build_programs=OFF -Dsctp_werror=OFF -DCMAKE_INSTALL_PREFIX=/usr/local
chroot "$ROOTFS" cmake --build /tmp/usrsctp-build --target usrsctp --parallel 2
chroot "$ROOTFS" cmake --install /tmp/usrsctp-build
chroot "$ROOTFS" /sbin/ldconfig
chroot "$ROOTFS" /usr/bin/env PKG_CONFIG_PATH=/usr/local/lib/pkgconfig LD_LIBRARY_PATH=/usr/local/lib \
    make -C /opt/usrsctp/tools/linux-idata-fsn-repro clean all
# The test binaries are built now; remove the guest-only build toolchain.
chroot "$ROOTFS" /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get purge -y \
    build-essential cmake libsctp-dev make pkg-config
chroot "$ROOTFS" /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get autoremove -y --purge
chroot "$ROOTFS" /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get clean
install -m 0755 "$REPO_ROOT/tools/linux-idata-fsn-repro/guest-init.sh" "$ROOTFS/init"
mkdir -p "$ROOTFS/proc" "$ROOTFS/sys" "$ROOTFS/dev" "$ROOTFS/tmp" "$ROOTFS/mnt"
chmod 1777 "$ROOTFS/tmp"
# Do not carry compiler intermediates, apt indexes or cached .deb files into initramfs.
rm -rf "$ROOTFS/tmp/usrsctp-build" "$ROOTFS/var/lib/apt/lists/"* "$ROOTFS/var/cache/apt/archives/"* "$ROOTFS/var/cache/apt/pkgcache.bin" "$ROOTFS/var/cache/apt/srcpkgcache.bin" "$ROOTFS/usr/local/lib/libusrsctp.a"
(
    cd "$ROOTFS"
    find . -print0 | cpio --null -o --format=newc
) | gzip -9 > "$INITRD"
[[ -s "$INITRD" ]] || die "Initramfs creation failed"
sha256sum "$INITRD" > "$INITRD.sha256"
cat "$INITRD.sha256"
echo "Guest rootfs prepared: $ROOTFS"
echo "Initramfs prepared: $INITRD"
