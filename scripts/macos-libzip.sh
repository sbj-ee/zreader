#!/bin/bash
# Build libzip for the oldest macOS that zreader supports, for a .dmg that others will run.
#
#   scripts/macos-libzip.sh WORK_DIR        # -> WORK_DIR/libzip/lib/libzip.5.dylib and WORK_DIR/libzip/lib/pkgconfig
#   PKG_CONFIG_PATH=WORK_DIR/libzip/lib/pkgconfig scripts/package-macos.sh --qt-prefix ...
#
# Homebrew's libzip (with liblzma and libzstd) is built for the macOS it is installed on, and macdeployqt would bundle it.
# This one uses only the system zlib: ePubs are stored or deflated. Needs cmake, ninja and curl; installs nothing
# outside WORK_DIR.
set -euo pipefail
version=1.12.1
sha256=c40062022a1963c80573d48f6070792297cecd7c6bffe3aefcac0d8b9bee8913

[ "$(uname -s)" = "Darwin" ] || { echo "macos-libzip.sh only runs on macOS" >&2; exit 1; }
[ $# = 1 ] || { echo "usage: $0 WORK_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")/.." && pwd)
min=$(sed -n 's/^set(ZREADER_MACOS_MIN "\([0-9.]*\)").*/\1/p' "$here/CMakeLists.txt")
[ -n "$min" ] || { echo "could not read ZREADER_MACOS_MIN from CMakeLists.txt" >&2; exit 1; }
mkdir -p "$1"
work=$(cd "$1" && pwd)
prefix="$work/libzip"

curl -fsSL -o "$work/libzip-$version.tar.xz" "https://libzip.org/download/libzip-$version.tar.xz"
echo "$sha256  $work/libzip-$version.tar.xz" | shasum -a 256 -c -
tar -xf "$work/libzip-$version.tar.xz" -C "$work"
cmake -S "$work/libzip-$version" -B "$work/libzip-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$min" -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_NAME_DIR="$prefix/lib" \
  -DBUILD_SHARED_LIBS=ON -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF -DENABLE_BZIP2=OFF -DENABLE_COMMONCRYPTO=OFF \
  -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF -DENABLE_OPENSSL=OFF -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF \
  -DBUILD_OSSFUZZ=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF
cmake --build "$work/libzip-build"
cmake --install "$work/libzip-build"
echo "built for macOS $min: PKG_CONFIG_PATH=$prefix/lib/pkgconfig"
