#!/usr/bin/env bash
set -Eeuo pipefail

OUT_DIR=${OUT_DIR:-"$PWD/.idata-ci/kernel-org-output"}
SOURCE_DIR=${SOURCE_DIR:-"$PWD/.idata-ci/kernel-org-source"}
WORK_DIR=${WORK_DIR:-"$PWD/.idata-ci/kernel-org-download"}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
EXPECTED_FINGERPRINT=647F28654894E3BD457199BE38DBBDC86092693E

die() { echo "ERROR: $*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "Missing command: $1"; }
for cmd in curl python3 gpg xz tar make gcc bc bison flex openssl perl sha256sum; do need "$cmd"; done
[[ "$(uname -m)" == x86_64 ]] || die "This workflow currently builds x86-64."

mkdir -p "$OUT_DIR" "$WORK_DIR"
OUT_DIR=$(cd "$OUT_DIR" && pwd)
WORK_DIR=$(cd "$WORK_DIR" && pwd)
SOURCE_DIR=$(mkdir -p "$SOURCE_DIR" && cd "$SOURCE_DIR" && pwd)
[[ -z "$(find "$SOURCE_DIR" -mindepth 1 -maxdepth 1 -print -quit)" ]] || die "SOURCE_DIR must be empty: $SOURCE_DIR"

curl --fail --location --retry 5 --retry-delay 2 https://www.kernel.org/releases.json -o "$WORK_DIR/releases.json"
python3 - "$WORK_DIR/releases.json" "$WORK_DIR" <<'PY'
import json, re, sys
from urllib.parse import urlparse
with open(sys.argv[1], encoding="utf-8") as f:
    data = json.load(f)
entry = next((item for item in data.get("releases", [])
              if item.get("moniker") == "mainline"), None)
if not entry:
    raise SystemExit("kernel.org releases.json has no mainline release entry")
version = entry.get("version", "")
source = entry.get("source", "")
signature = entry.get("pgp", "")
if not re.fullmatch(r"[0-9]+[.][0-9]+([.][0-9]+)?", version):
    raise SystemExit("invalid mainline release version in kernel.org releases.json")
for url, suffix in ((source, ".tar.xz"), (signature, ".tar.sign")):
    parsed = urlparse(url)
    if parsed.scheme != "https" or parsed.hostname not in ("www.kernel.org", "cdn.kernel.org"):
        raise SystemExit("release URL is not an official kernel.org HTTPS URL")
    if not parsed.path.endswith("linux-" + version + suffix):
        raise SystemExit("release URL does not match the reported mainline version")
for name, value in (("version", version), ("source-url", source), ("signature-url", signature)):
    with open(sys.argv[2] + "/" + name, "w", encoding="utf-8") as f:
        f.write(value + "\n")
PY
VERSION=$(cat "$WORK_DIR/version")
SOURCE_URL=$(cat "$WORK_DIR/source-url")
SIGNATURE_URL=$(cat "$WORK_DIR/signature-url")
ARCHIVE="linux-$VERSION.tar.xz"
SIGNATURE="linux-$VERSION.tar.sign"
curl --fail --location --retry 5 --retry-delay 2 "$SOURCE_URL" -o "$WORK_DIR/$ARCHIVE"
curl --fail --location --retry 5 --retry-delay 2 "$SIGNATURE_URL" -o "$WORK_DIR/$SIGNATURE"
sha256sum "$WORK_DIR/$ARCHIVE" | tee "$OUT_DIR/source-archive.sha256"

export GNUPGHOME="$WORK_DIR/gnupg"
mkdir -p "$GNUPGHOME"
chmod 700 "$GNUPGHOME"
gpg --homedir "$GNUPGHOME" --batch --keyserver hkps://keys.openpgp.org --locate-keys gregkh@kernel.org >"$OUT_DIR/key-import.log" 2>&1
PRIMARY_FINGERPRINT=$(gpg --homedir "$GNUPGHOME" --batch --with-colons --fingerprint gregkh@kernel.org | awk -F: '$1 == "fpr" {print $10; exit}')
[[ "$PRIMARY_FINGERPRINT" == "$EXPECTED_FINGERPRINT" ]] || die "Greg Kroah-Hartman key fingerprint mismatch: $PRIMARY_FINGERPRINT"

if ! xz -cd "$WORK_DIR/$ARCHIVE" | gpg --homedir "$GNUPGHOME" --batch --status-fd 1 --verify "$WORK_DIR/$SIGNATURE" - >"$OUT_DIR/signature-status.txt" 2>"$OUT_DIR/signature-verification.txt"; then
    cat "$OUT_DIR/signature-verification.txt" >&2
    die "kernel.org detached signature verification failed"
fi
grep -q '\[GNUPG:\] VALIDSIG ' "$OUT_DIR/signature-status.txt" || die "GPG did not report a valid signature"
grep -q "$EXPECTED_FINGERPRINT" "$OUT_DIR/signature-status.txt" || die "Detached signature is not tied to the pinned Greg Kroah-Hartman primary key"

tar -xJf "$WORK_DIR/$ARCHIVE" --strip-components=1 -C "$SOURCE_DIR"
SOURCE_VERSION=$(make -s -C "$SOURCE_DIR" kernelversion)
if [[ "$VERSION" == *.* ]] && [[ "$VERSION" != *.*.* ]]; then
    [[ "$SOURCE_VERSION" == "$VERSION".* ]] || die "Extracted source version $SOURCE_VERSION differs from release index $VERSION"
else
    [[ "$SOURCE_VERSION" == "$VERSION" ]] || die "Extracted source version $SOURCE_VERSION differs from release index $VERSION"
fi

BUILD_DIR="$OUT_DIR/build"
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"
make -C "$SOURCE_DIR" O="$BUILD_DIR" x86_64_defconfig
"$SOURCE_DIR/scripts/config" --file "$BUILD_DIR/.config" \
    --enable NET --enable INET --enable IP_SCTP \
    --enable PROC_FS --enable SYSFS --enable TMPFS \
    --enable DEVTMPFS --enable DEVTMPFS_MOUNT --enable BLK_DEV_INITRD \
    --enable SERIAL_8250 --enable SERIAL_8250_CONSOLE \
    --enable VIRTIO --enable VIRTIO_PCI --enable VIRTIO_BLK \
    --enable NET_9P --enable NET_9P_VIRTIO --enable 9P_FS
make -C "$SOURCE_DIR" O="$BUILD_DIR" olddefconfig
grep -qx 'CONFIG_IP_SCTP=y' "$BUILD_DIR/.config" || die "CONFIG_IP_SCTP is not built in"
grep -qx 'CONFIG_NET_9P=y' "$BUILD_DIR/.config" || die "CONFIG_NET_9P is not built in"
grep -qx 'CONFIG_NET_9P_VIRTIO=y' "$BUILD_DIR/.config" || die "CONFIG_NET_9P_VIRTIO is not built in"
grep -qx 'CONFIG_9P_FS=y' "$BUILD_DIR/.config" || die "CONFIG_9P_FS is not built in"

make -C "$SOURCE_DIR" O="$BUILD_DIR" -j"$JOBS" bzImage
IMAGE="$BUILD_DIR/arch/x86/boot/bzImage"
[[ -s "$IMAGE" ]] || die "Kernel bzImage was not produced"
cp "$IMAGE" "$OUT_DIR/bzImage"
cp "$BUILD_DIR/.config" "$OUT_DIR/kernel.config"
cp "$BUILD_DIR/System.map" "$OUT_DIR/System.map"
{
    echo "kernel_version=$VERSION"
    echo "source_url=$SOURCE_URL"
    echo "signature_url=$SIGNATURE_URL"
    echo "signature_verification=GOOD"
    echo "signing_key=Greg Kroah-Hartman"
    echo "signing_key_fingerprint=$PRIMARY_FINGERPRINT"
    echo "archive_sha256=$(cut -d' ' -f1 "$OUT_DIR/source-archive.sha256")"
    echo "build_host=$(uname -a)"
    echo "build_date_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "jobs=$JOBS"
} | tee "$OUT_DIR/build-metadata.txt"
sha256sum "$OUT_DIR/bzImage" "$OUT_DIR/kernel.config" > "$OUT_DIR/build-output.sha256"
echo "PASS: verified and built unmodified kernel.org Linux $VERSION"
