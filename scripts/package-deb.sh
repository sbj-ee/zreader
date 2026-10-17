#!/bin/sh
# Build zreader_<version>_<arch>.deb with CPack (Debian/Ubuntu; needs Qt 6 WebEngine dev packages, libzip-dev,
# dpkg-dev and cmake/ninja). Nothing is installed; the .deb is written to build-pkg/.
#
#   scripts/package-deb.sh            configure (Release, /usr prefix, no tests, ZREADER_DEB_PACKAGE), build, cpack -G DEB
#   scripts/package-deb.sh --inspect  also print dpkg -I / -c and run lintian if it is installed
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
b="$here/build-pkg"
cmake -S "$here" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DZREADER_BUILD_TESTS=OFF \
      -DZREADER_DEB_PACKAGE=ON
cmake --build "$b" --target zreader zreader_deb_changelog
(cd "$b" && rm -f ./*.deb && cpack -G DEB)
deb=$(ls "$b"/zreader_*.deb)
echo "built: $deb"
sha256sum "$deb"
if [ "${1:-}" = "--inspect" ]; then
  dpkg -I "$deb"
  dpkg -c "$deb"
  if command -v lintian >/dev/null 2>&1; then lintian "$deb" || true; else echo "lintian not installed"; fi
fi
echo "install (as root): sudo apt install $deb"
