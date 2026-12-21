#!/bin/sh
set -e
cd "$(dirname "$0")"

BIN=build/windows/sharpvox-gui.exe
OUT=SharpVox-windows-x86_64

if [ ! -f "$BIN" ]; then
	echo "build $BIN first, see the windows step in .github/workflows/build-nvda-addon.yml" >&2
	exit 1
fi

rm -rf "$OUT" "$OUT.zip"
mkdir -p "$OUT/assets"

cp "$BIN" "$OUT/"
cp -r assets/. "$OUT/assets/"
cp -r licenses "$OUT/licenses"
cp ../../THIRD_PARTY_NOTICES.md "$OUT/" 2>/dev/null || true

zip -qr "$OUT.zip" "$OUT"
