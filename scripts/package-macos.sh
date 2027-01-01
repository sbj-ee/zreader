#!/bin/bash
# Build zreader.app and a zreader-<version>-macos-<arch>.dmg on macOS (Apple Silicon).
#
#   scripts/package-macos.sh --qt-prefix /path/to/Qt/6.x.y/macos   [--build-dir build-macos] [--out dist]
#   scripts/package-macos.sh --qt-prefix "$(brew --prefix qt)"      (Homebrew: the qt AND qtwebengine formulae)
#   ... [--webengine-prefix DIR]   where Qt WebEngine lives if not in the Qt prefix (Homebrew: found automatically)
#
# Needs: Xcode command line tools, cmake, ninja, libzip (e.g. brew install libzip), and a Qt 6 that includes
# Qt WebEngine (Qt WebEngine must be the same Qt version as Qt itself). Nothing is installed by this script.
#
# Steps: configure Release -> build the zreader bundle (CMake puts Info.plist, zreader.icns and Resources/mathjax
# in it) -> macdeployqt (Qt frameworks, QtWebEngineCore with its QtWebEngineProcess helper, plugins, libzip) ->
# checks (helper present, SQLite SQL driver present, MathJax present, no references to /opt/homebrew, /usr/local or
# the Qt prefix, the WebEngine helper can resolve every library, QtCore and QtWebEngineCore are the same Qt version)
# -> Developer ID signing -> app notarization and stapling -> dmg (UDZO) with the app and an /Applications symlink
# -> DMG signing, notarization and stapling -> verification -> sha256.
# Default: Developer ID signed and notarized. ZREADER_SIGN_IDENTITY selects the identity; ZREADER_NOTARY_PROFILE
# selects the notarytool keychain profile (default: zreader-notary). See docs/RELEASING.md.
# --adhoc: local ad-hoc test build. --no-sign: skip signing for a local test build. Neither is for release.
set -euo pipefail

qt_prefix="${QT_PREFIX:-}"
we_prefix="${WEBENGINE_PREFIX:-}"
build_dir=""
out_dir=""
mode=developer
set_mode() {
  [ "$mode" = developer ] || [ "$mode" = "$1" ] || { echo "--adhoc and --no-sign cannot be combined" >&2; exit 2; }
  mode="$1"
}
while [ $# -gt 0 ]; do
  case "$1" in
    --qt-prefix) qt_prefix="$2"; shift 2 ;;
    --webengine-prefix) we_prefix="$2"; shift 2 ;;
    --build-dir) build_dir="$2"; shift 2 ;;
    --out) out_dir="$2"; shift 2 ;;
    --adhoc) set_mode adhoc; shift ;;
    --no-sign) set_mode none; shift ;;
    -h|--help) sed -n '2,/^[^#]/p' "$0" | sed '$d'; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

[ "$(uname -s)" = "Darwin" ] || { echo "package-macos.sh only runs on macOS" >&2; exit 1; }
here=$(cd "$(dirname "$0")/.." && pwd)
if [ "$mode" = developer ]; then
  [ "$(uname -m)" = arm64 ] || { echo "error: zreader macOS releases are Apple Silicon (arm64) only" >&2; exit 1; }
  # shellcheck source=macos-sign-notarize.sh
  . "$here/scripts/macos-sign-notarize.sh"
  preflight
  setup_work
fi
[ -n "$qt_prefix" ] || { echo "give --qt-prefix DIR (or set QT_PREFIX)" >&2; exit 2; }
[ -x "$qt_prefix/bin/macdeployqt" ] || { echo "no macdeployqt in $qt_prefix/bin (is that a Qt 6 prefix?)" >&2; exit 1; }
# Qt WebEngine: in the Qt prefix (Qt online installer), or a separate prefix. Homebrew ships it as its own
# qtwebengine keg (also linked into the Homebrew prefix), so look there too.
if [ -z "$we_prefix" ]; then
  candidates=("$qt_prefix")
  if command -v brew >/dev/null 2>&1; then
    candidates+=("$(brew --prefix qtwebengine 2>/dev/null || true)" "$(brew --prefix)")
  fi
  for c in "${candidates[@]}"; do
    if [ -n "$c" ] && [ -d "$c/lib/QtWebEngineCore.framework" ]; then we_prefix="$c"; break; fi
  done
fi
[ -n "$we_prefix" ] && [ -d "$we_prefix/lib/QtWebEngineCore.framework" ] || {
  echo "Qt WebEngine not found (no lib/QtWebEngineCore.framework in ${we_prefix:-$qt_prefix}): install the Qt WebEngine" \
       "module for this Qt version, or give --webengine-prefix DIR" >&2
  exit 1
}
# WebEngine uses Qt private APIs: its version must be exactly the Qt version (scripts/check-macos-bundle.sh checks
# the finished bundle too; this stops a mismatch before the build).
qt_cmake_version() {  # prefix package -> PACKAGE_VERSION from its CMake config, or nothing
  sed -n 's/^set(PACKAGE_VERSION "\([0-9.]*\)").*/\1/p' "$1/lib/cmake/$2/$2ConfigVersion.cmake" 2>/dev/null | head -n 1
}
qt_version=$(qt_cmake_version "$qt_prefix" Qt6Core)
we_version=$(qt_cmake_version "$we_prefix" Qt6WebEngineCore)
if [ -n "$qt_version" ] && [ -n "$we_version" ]; then
  [ "$qt_version" = "$we_version" ] || {
    echo "Qt WebEngine $we_version (in $we_prefix) does not match Qt $qt_version (in $qt_prefix): they must be the same version" >&2
    exit 1
  }
else
  echo "warning: could not read the Qt (${qt_version:-?}) and Qt WebEngine (${we_version:-?}) versions; the bundle check will compare them" >&2
fi
prefix_path="$qt_prefix"
[ "$we_prefix" = "$qt_prefix" ] || prefix_path="$qt_prefix;$we_prefix"

build_dir="${build_dir:-$here/build-macos}"
out_dir="${out_dir:-$here/dist}"
version=$(sed -n 's/^project(zreader VERSION \([0-9.]*\).*/\1/p' "$here/CMakeLists.txt")
[ -n "$version" ] || { echo "could not read the version from CMakeLists.txt" >&2; exit 1; }
arch=$(uname -m)   # arm64 on Apple Silicon
app="$build_dir/app/zreader.app"
dmg="$out_dir/zreader-$version-macos-$arch.dmg"

echo "== configure and build (Qt: $qt_prefix, WebEngine: $we_prefix, zreader $version, $arch)"
cmake -S "$here" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix_path" -DZREADER_BUILD_TESTS=OFF
cmake --build "$build_dir" --target zreader
[ -d "$app" ] || { echo "build did not produce $app" >&2; exit 1; }

echo "== MathJax (Contents/Resources/mathjax; the app looks in <bin>/../Resources/mathjax) and notices"
# CMake puts these in the bundle (MACOSX_PACKAGE_LOCATION in app/CMakeLists.txt); a missing file is a build bug.
[ -f "$app/Contents/Resources/mathjax/mml-svg.js" ] || { echo "MathJax missing from the bundle" >&2; exit 1; }
[ -f "$app/Contents/Resources/THIRD_PARTY_NOTICES.md" ] || { echo "THIRD_PARTY_NOTICES.md missing from the bundle" >&2; exit 1; }

echo "== macdeployqt"
"$qt_prefix/bin/macdeployqt" "$app" -verbose=1

echo "== fix-ups for Homebrew's split Qt"
# 1. Homebrew's qtsvg icon-engine plugin links @rpath/QtSvg, which macdeployqt cannot resolve ("ERROR: Cannot resolve
#    rpath ... QtSvg" above). zreader draws no SVG icons, so the plugin is dropped instead of bundling QtSvg.
rm -rf "$app/Contents/PlugIns/iconengines"
fw="$app/Contents/Frameworks/QtWebEngineCore.framework"
[ -d "$fw" ] || { echo "QtWebEngineCore.framework was not bundled" >&2; exit 1; }
helper=$(find "$fw" -maxdepth 4 -name QtWebEngineProcess.app | head -n 1)
[ -n "$helper" ] || { echo "QtWebEngineProcess.app helper missing from QtWebEngineCore.framework" >&2; exit 1; }
echo "helper: ${helper#$app/}"
# 2. macdeployqt copies the QtWebEngineProcess helper but leaves its Qt references as absolute Homebrew paths
#    (/opt/homebrew/opt/qtbase/lib/QtCore.framework/...). Point them at the frameworks bundled in Contents/Frameworks
#    (the helper already has an rpath of 7 levels up = Contents/Frameworks).
helper_bin="$helper/Contents/MacOS/QtWebEngineProcess"
while IFS= read -r dep; do
  case "$dep" in
    */lib/Qt*.framework/*) new="@rpath/${dep##*/lib/}" ;;
    *.dylib) new="@rpath/$(basename "$dep")" ;;
    *) continue ;;
  esac
  install_name_tool -change "$dep" "$new" "$helper_bin"
done < <(otool -L "$helper_bin" | tail -n +2 | awk '{print $1}' | grep -v -e '^@' -e '^/usr/lib/' -e '^/System/' || true)

echo "== checks"
find "$fw" -name 'qtwebengine_resources.pak' | grep -q . || echo "warning: qtwebengine_resources.pak not found in the framework" >&2
if [ ! -f "$app/Contents/PlugIns/sqldrivers/libqsqlite.dylib" ]; then
  echo "SQLite SQL driver not bundled by macdeployqt; copying it from the Qt prefix"
  plugins=$("$qt_prefix/bin/qtpaths6" --query QT_INSTALL_PLUGINS 2>/dev/null || true)
  [ -n "$plugins" ] || plugins="$qt_prefix/plugins"   # Homebrew: /opt/homebrew/share/qt/plugins
  mkdir -p "$app/Contents/PlugIns/sqldrivers"
  cp "$plugins/sqldrivers/libqsqlite.dylib" "$app/Contents/PlugIns/sqldrivers/"
  # its Qt dependencies must point into the bundle
  "$qt_prefix/bin/macdeployqt" "$app" -verbose=1 >/dev/null
fi
# macdeployqt deploys every SQL driver and Qt Positioning plug-in it finds. zreader uses only SQLite: the ODBC / PostgreSQL / Mimer
# drivers link libraries that do not exist on a user's Mac (macdeployqt prints "ERROR: no file at ..."), and the NMEA position
# plug-in links QtSerialPort, which is not bundled. None of them is needed, so they are dropped.
find "$app/Contents/PlugIns/sqldrivers" -type f ! -name 'libqsqlite.dylib' -delete 2>/dev/null || true
rm -rf "$app/Contents/PlugIns/position"
# Read aloud only plays raw samples (QAudioSink). Qt's FFmpeg media plug-in and the FFmpeg libraries it brings are not needed.
rm -f "$app/Contents/PlugIns/multimedia/libffmpegmediaplugin.dylib"
rm -f "$app/Contents/Frameworks/"libavcodec.*.dylib "$app/Contents/Frameworks/"libavformat.*.dylib \
      "$app/Contents/Frameworks/"libavutil.*.dylib "$app/Contents/Frameworks/"libswresample.*.dylib \
      "$app/Contents/Frameworks/"libswscale.*.dylib
# Qt's own installers (and aqt) ship universal (x86_64 + arm64) binaries, Homebrew's are thin. Keep only this Mac's
# architecture: it halves the bundle and keeps every otool check below to one architecture.
echo "== thin universal binaries to $arch"
thinned=0
while IFS= read -r f; do
  if lipo -info "$f" 2>/dev/null | grep -q '^Architectures in the fat file'; then
    lipo "$f" -thin "$arch" -output "$f.thin" && cat "$f.thin" > "$f" && rm -f "$f.thin"   # cat keeps the file's mode
    thinned=$((thinned + 1))
  fi
done < <(find "$app" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \))
echo "thinned $thinned binaries"
# The QtWebEngineProcess helper is its own executable: macdeployqt's @executable_path/../Frameworks references resolve to
# <helper>.app/Contents/Frameworks for it, which does not exist, so without this link the helper dies at launch (Library
# not loaded: QtWebChannel) and every book opens as a blank page. See scripts/macos-link-helper-frameworks.sh.
echo "== QtWebEngineProcess helper: link it to the bundle's Frameworks"
"$here/scripts/macos-link-helper-frameworks.sh" "$app"
# nothing in the bundle may point outside it (except system libraries)
bad=0
while IFS= read -r f; do
  if file "$f" | grep -q 'Mach-O'; then
    refs=$(otool -L "$f" | tail -n +2 | awk '{print $1}' | grep -v -e '^@' -e '^/usr/lib/' -e '^/System/' || true)
    if [ -n "$refs" ]; then echo "external reference in ${f#$app/}:"; echo "$refs"; bad=1; fi
  fi
done < <(find "$app" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \))
[ "$bad" = 0 ] || { echo "the bundle still links against libraries outside it (see above)" >&2; exit 1; }

echo "== dyld simulation for zreader and the WebEngine helper, Qt version consistency (never launches the app)"
"$here/scripts/check-macos-bundle.sh" "$app" || { echo "the bundle would not start: see scripts/check-macos-bundle.sh output above" >&2; exit 1; }

# A library built for a newer macOS than the app's own minimum may stop the app from starting on an older Mac.
min=$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$app/Contents/Info.plist")
newer=$(find "$app" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \) | while IFS= read -r f; do
  m=$(otool -l "$f" 2>/dev/null | awk '/LC_BUILD_VERSION/{f=1} f && $1=="minos"{print $2; exit}')
  if [ -n "$m" ] && [ "${m%%.*}" -gt "${min%%.*}" ]; then echo "  ${f#"$app"/} (macOS $m)"; fi
done)
if [ -n "$newer" ]; then
  echo "warning: the app supports macOS $min, but these were built for a newer one:" >&2
  echo "$newer" >&2
  echo "  for a .dmg to publish, build libzip with scripts/macos-libzip.sh first (docs/PACKAGING.md)" >&2
else
  echo "== every binary supports macOS $min"
fi

case "$mode" in
  developer)
    echo "== Developer ID codesign"
    sign_app "$app"
    notarize_app "$app"
    ;;
  adhoc)
    echo "== ad-hoc codesign (local test build, not for release)"
    xattr -cr "$app"
    if [ -f "$app/Contents/CodeResources" ]; then rm -f "$app/Contents/CodeResources"; fi
    codesign --force --deep --sign - --timestamp=none "$app"
    codesign --verify --deep --strict --verbose=2 "$app"
    ;;
  none)
    echo "== skipping signing and notarization (local test build, not for release)"
    ;;
esac

echo "== dmg"
mkdir -p "$out_dir"
if [ "$mode" != developer ]; then
  stage=$(mktemp -d)
  trap 'rm -rf "$stage"' EXIT
else
  stage="$work/stage"
  mkdir -p "$stage"
fi
ditto "$app" "$stage/zreader.app"
ln -s /Applications "$stage/Applications"
rm -f "$dmg"
if [ "$mode" = developer ]; then
  pending_dir=$(mktemp -d "$out_dir/.zreader-package.XXXXXX")
  final_dmg="$dmg"
  dmg="$pending_dir/$(basename "$final_dmg")"
fi
hdiutil create -volname "zreader $version" -srcfolder "$stage" -fs HFS+ -format UDZO -ov "$dmg"
hdiutil verify "$dmg"
if [ "$mode" = developer ]; then
  notarize_dmg "$dmg"
  mv "$dmg" "$final_dmg"
  dmg="$final_dmg"
fi
echo "built: $dmg"
shasum -a 256 "$dmg"
ls -l "$dmg"
