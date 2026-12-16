#!/bin/sh
# Static wxWidgets for mingw-w64, installed to build/win-deps
set -e
cd "$(dirname "$0")"

WX_VERSION=${WX_VERSION:-3.4.0}
WIN_DEPS=${WIN_DEPS:-build/win-deps}
HOST=x86_64-w64-mingw32

command -v "$HOST-g++" >/dev/null || { echo "install mingw-w64" >&2; exit 1; }

SRC=build/win-deps-src
PREFIX="$(pwd)/$WIN_DEPS"
mkdir -p "$SRC"

if [ ! -f "$SRC/wxWidgets-$WX_VERSION/configure" ]; then
	wget -q "https://github.com/wxWidgets/wxWidgets/releases/download/v$WX_VERSION/wxWidgets-$WX_VERSION.tar.bz2" -O "$SRC/wx.tar.bz2"
	tar xf "$SRC/wx.tar.bz2" -C "$SRC"
fi

mkdir -p "$SRC/build-wx"
cd "$SRC/build-wx"
../wxWidgets-$WX_VERSION/configure --host=$HOST --build="$(../wxWidgets-$WX_VERSION/config.guess)" \
	--prefix="$PREFIX" --disable-shared --disable-debug \
	--with-msw --with-zlib=builtin --with-libpng=builtin --with-libjpeg=builtin --without-libtiff --without-libwebp \
	--disable-webview --disable-mediactrl
make -j"$(nproc)"
make install
