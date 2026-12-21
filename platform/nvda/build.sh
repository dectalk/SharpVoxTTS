#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

# Architecture to build: "32" or "64" (defaults to 64)
ARCH="${1:-64}"
case "$ARCH" in
  32|32bit|i686)    BIT=32; TOOLCHAIN=i686 ;;
  64|64bit|x86_64)  BIT=64; TOOLCHAIN=x86_64 ;;
  *)
    echo "error: unknown architecture '$ARCH' (use '32' or '64')" >&2
    exit 1
    ;;
esac

# Per-architecture build dir so both can be built in the same checkout
BDIR="build${BIT}"
DLL="${BDIR}/sharpvox.dll"
STAGE="${BDIR}/stage"

# Short commit hash used in the addon filename (override with SHORT_HASH=...)
SHORT_HASH="${SHORT_HASH:-$(git rev-parse --short HEAD 2>/dev/null || echo local)}"

cmake -S . -B "$BDIR" -DCMAKE_TOOLCHAIN_FILE="$PWD/../../cmake/toolchains/mingw-w64-${TOOLCHAIN}.cmake"
cmake --build "$BDIR" -j"$(nproc)"

rm -rf "$STAGE"
mkdir -p "$STAGE/synthDrivers/sharpvox"

# the driver loads "sharpvox.dll" from the addon dir
cp "$DLL"                                "$STAGE/synthDrivers/sharpvox/sharpvox.dll"
cp manifest.ini                          "$STAGE/"
cp synthDrivers/sharpvox/__init__.py     "$STAGE/synthDrivers/sharpvox/"

ADDON_NAME="SharpVoxTTS-${BIT}bit-${SHORT_HASH}"
rm -f "$ADDON_NAME.nvda-addon"
(cd "$STAGE" && zip -r "../../$ADDON_NAME.nvda-addon" .)
echo "built $ADDON_NAME.nvda-addon"
