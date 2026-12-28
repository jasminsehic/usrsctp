#!/usr/bin/env bash
set -euo pipefail

# Kitware's universal macOS archive contains both x86_64 and arm64 binaries.
# Keep the version and checksum pinned so this works consistently across
# macOS runner images without Homebrew or MacPorts building CMake from source.
CMAKE_VERSION="4.5.2"
ARCHIVE="cmake-${CMAKE_VERSION}-macos-universal.tar.gz"
SHA256="55d0cc30ab949dfa074a84cce5b90b45554ed035e032cd6470bc8dae09e86778"
URL="https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/${ARCHIVE}"
INSTALL_ROOT="${RUNNER_TEMP}/cmake-${CMAKE_VERSION}"

mkdir -p "${INSTALL_ROOT}"
curl --fail --location --retry 3 "${URL}" --output "${RUNNER_TEMP}/${ARCHIVE}"
echo "${SHA256}  ${RUNNER_TEMP}/${ARCHIVE}" | shasum --algorithm 256 --check
tar -xzf "${RUNNER_TEMP}/${ARCHIVE}" -C "${INSTALL_ROOT}"

CMAKE_BIN="$(find "${INSTALL_ROOT}" -type f -path '*/CMake.app/Contents/bin/cmake' -print -quit)"
if [[ -z "${CMAKE_BIN}" ]]; then
  echo "::error::Could not find CMake.app/Contents/bin/cmake in the official macOS archive"
  exit 1
fi

CMAKE_BIN_DIR="$(dirname "${CMAKE_BIN}")"
ARCHS="$(lipo -archs "${CMAKE_BIN}")"
for arch in x86_64 arm64; do
  if [[ " ${ARCHS} " != *" ${arch} "* ]]; then
    echo "::error::Downloaded CMake is missing the ${arch} architecture (found: ${ARCHS})"
    exit 1
  fi
done

echo "${CMAKE_BIN_DIR}" >> "${GITHUB_PATH}"
"${CMAKE_BIN}" --version
echo "Installed universal CMake ${CMAKE_VERSION} (${ARCHS}) from Kitware's prebuilt archive."
