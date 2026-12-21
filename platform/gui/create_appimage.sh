#!/bin/sh
# GTK and system libs come from the host, wxWidgets and its non-system deps are bundled
set -e
cd "$(dirname "$0")"

BIN=build/native/sharpvox-gui
APPDIR=AppDir
OUT=SharpVox-x86_64.AppImage

if [ ! -f "$BIN" ]; then
	echo "build $BIN first (cmake -S . -B build/native && cmake --build build/native)" >&2
	exit 1
fi

if [ ! -f appimagetool ]; then
	wget -q https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage -O appimagetool
fi
chmod +x appimagetool

rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/share/icons/hicolor/256x256/apps"

cp "$BIN" "$APPDIR/usr/bin/"
cp -r assets "$APPDIR/usr/bin/assets"
cp sharpvox.desktop "$APPDIR/"
cp icon.png "$APPDIR/sharpvox.png"
cp icon.png "$APPDIR/usr/share/icons/hicolor/256x256/apps/sharpvox.png"
cp AppRun "$APPDIR/"
mkdir -p "$APPDIR/usr/share/licenses/sharpvox"
cp licenses/* "$APPDIR/usr/share/licenses/sharpvox/"
chmod +x "$APPDIR/AppRun"

ldd "$APPDIR/usr/bin/$(basename "$BIN")" | awk '/=>/ { print $3 }' | while read -r lib; do
	case "$(basename "$lib")" in
	libwx_*|libjpeg.so.*|libnotify.so.*|libpcre2-32.so.*)
		cp "$lib" "$APPDIR/usr/lib/"
		;;
	esac
done

strip "$APPDIR/usr/bin/$(basename "$BIN")"
strip "$APPDIR/usr/lib/"* 2>/dev/null || true

ARCH=x86_64
export ARCH
APPIMAGE_EXTRACT_AND_RUN=1 ./appimagetool "$APPDIR" "$OUT"
