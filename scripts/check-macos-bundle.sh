#!/bin/bash
# Static check of a macOS zreader.app: would dyld find every library the app and its QtWebEngineProcess helper need?
# Read-only; never launches the app.   scripts/check-macos-bundle.sh /path/to/zreader.app
#
# Why it exists: a bundle can pass `codesign --verify` and still be unusable. macdeployqt rewrites the Qt frameworks to
# @executable_path/../Frameworks/..., which is right for the zreader process but WRONG for the QtWebEngineProcess helper
# (its @executable_path is <helper>.app/Contents/MacOS): the helper dies at launch with "Library not loaded:
# @executable_path/../Frameworks/QtWebChannel...", the renderer never starts and every book shows a blank page.
#
# What it does: simulates dyld for the zreader executable (plus every plug-in it can dlopen) and for the helper: every
# @executable_path, @loader_path and @rpath reference of the transitive closure must resolve to a file. Absolute rpaths
# (e.g. /opt/homebrew/lib) are ignored on purpose, so a bundle that only works on the machine that built it fails too.
# It also requires QtWebEngineCore to be built against the same Qt minor version as QtCore: WebEngine uses Qt private APIs.
# From Qt 6.12, Qt WebEngine versions follow Chromium (6.140.x), so that comparison uses the QtCore it links.
# Exit status 0 = ok, 1 = problems (listed), 2 = usage.
set -uo pipefail

app="${1:-}"
[ -d "$app/Contents/MacOS" ] || { echo "usage: $0 /path/to/zreader.app" >&2; exit 2; }
app=$(cd "$app" && pwd -P)
rc=0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
: > "$tmp/problems"

report_problems() {
  [ -s "$tmp/problems" ] || return 0
  local n; n=$(sort -u "$tmp/problems" | wc -l | tr -d ' ')
  sort -u "$tmp/problems" | head -n 12
  [ "$n" -le 12 ] || echo "  ... and $((n - 12)) more"
  : > "$tmp/problems"
}

# expand_rpaths BIN EXE_DIR: BIN's own relative LC_RPATH entries, expanded, each followed by ':'
expand_rpaths() {
  local bin="$1" exe_dir="$2" r out=""
  for r in $(otool -l "$bin" 2>/dev/null | awk '/cmd LC_RPATH/{f=1} f && $1=="path"{print $2; f=0}'); do
    case "$r" in
      @executable_path/*) out="$out$exe_dir/${r#@executable_path/}:" ;;
      @loader_path/*) out="$out$(dirname "$bin")/${r#@loader_path/}:" ;;
    esac
  done
  printf '%s' "$out"
}

# check_closure EXE START [SEED]: simulate dyld loading START inside a process whose executable is EXE. SEED is the rpath
# list START inherits: a plug-in dlopen'ed by EXE also searches EXE's own LC_RPATH entries (Qt's official plug-ins link
# @rpath/QtCore.framework/... and rely on that; Homebrew's macdeployqt rewrites them to @executable_path/../Frameworks).
check_closure() {
  local exe="$1" start="$2" seed="${3:-}" exe_dir queue visited i line bin inherited own rps r rd dep rest cand ids key
  exe_dir=$(dirname "$exe")
  queue="$tmp/queue"; visited="$tmp/visited"
  printf '%s\t%s\n' "$start" "$seed" > "$queue"; : > "$visited"
  i=1
  while :; do
    line=$(sed -n "${i}p" "$queue")
    [ -n "$line" ] || break
    i=$((i + 1))
    bin=${line%%$'\t'*}
    inherited=${line#*$'\t'}
    # this binary's own rpaths, expanded now (only relative ones count; absolute ones are ignored on purpose)
    own=$(expand_rpaths "$bin" "$exe_dir")
    rps="$own$inherited"
    ids=$(otool -D "$bin" 2>/dev/null | tail -n +2)
    for dep in $(otool -L "$bin" 2>/dev/null | tail -n +2 | awk '{print $1}'); do
      [ "$dep" = "$ids" ] && continue
      case "$dep" in
        /usr/lib/*|/System/*) continue ;;
        /*) continue ;;   # an absolute reference: package-macos.sh's "external reference" check reports those
        @executable_path/*) cand="$exe_dir/${dep#@executable_path/}" ;;
        @loader_path/*) cand="$(dirname "$bin")/${dep#@loader_path/}" ;;
        @rpath/*)
          cand=""; rest=${dep#@rpath/}
          for rd in $(printf '%s' "$rps" | tr ':' ' '); do
            if [ -e "$rd/$rest" ]; then cand="$rd/$rest"; break; fi
          done
          ;;
        *) cand="" ;;
      esac
      if [ -z "$cand" ] || [ ! -e "$cand" ]; then
        echo "  UNRESOLVED $dep  (needed by ${bin#$app/}; process ${exe#$app/})" >> "$tmp/problems"
        rc=1
        continue
      fi
      key="$(cd "$(dirname "$cand")" && pwd -P)/$(basename "$cand")"
      if ! grep -qxF "$key" "$visited"; then
        printf '%s\n' "$key" >> "$visited"
        printf '%s\t%s\n' "$key" "$rps" >> "$queue"
      fi
    done
  done
}

main="$app/Contents/MacOS/zreader"
[ -x "$main" ] || { echo "no $main" >&2; exit 1; }
helper=$(find "$app/Contents/Frameworks/QtWebEngineCore.framework" -maxdepth 4 -name QtWebEngineProcess.app 2>/dev/null | head -n 1)

main_rpaths=$(expand_rpaths "$main" "$(dirname "$main")")
echo "== dyld simulation: zreader"
check_closure "$main" "$main"
while IFS= read -r p; do
  check_closure "$main" "$p" "$main_rpaths"   # plug-ins are dlopen'ed into the zreader process
done < <(find "$app/Contents/PlugIns" -type f -name '*.dylib' 2>/dev/null)
report_problems

echo "== dyld simulation: QtWebEngineProcess helper"
if [ -z "$helper" ]; then
  echo "  no QtWebEngineProcess.app helper in the bundle"; rc=1
else
  hbin="$helper/Contents/MacOS/QtWebEngineProcess"
  [ -x "$hbin" ] || { echo "  no helper executable $hbin"; rc=1; }
  [ -x "$hbin" ] && check_closure "$hbin" "$hbin"
  report_problems
  if [ "$rc" != 0 ]; then
    echo "  fix: scripts/macos-link-helper-frameworks.sh \"$app\" (symlinks the helper's Contents/Frameworks to the app's)"
  fi
fi

echo "== QtPdf (0.4.0: PDF books)"
if [ -d "$app/Contents/Frameworks/QtPdf.framework" ]; then
  echo "  QtPdf.framework present"
else
  echo "  MISSING: QtPdf.framework (macdeployqt should copy it; PDF books cannot open without it)"; rc=1
fi

echo "== Qt version consistency"
ver() { otool -L "$1" 2>/dev/null | sed -n 2p | sed -n 's/.*current version \([0-9]*\.[0-9]*\).*/\1/p'; }
# Qt WebEngine 6.12 and later number themselves after Chromium (6.140.x), so their own
# current version is not the Qt minor version. The QtCore they link records the Qt they were built against.
linked_qtcore() {
  otool -L "$1" 2>/dev/null | awk '/QtCore\.framework/ { for (i = 1; i <= NF; i++) if ($i == "version" && $(i-1) == "current") { gsub(/\)/, "", $(i+1)); print $(i+1); exit } }'     | sed -n 's/^\([0-9]*\.[0-9]*\).*/\1/p'
}
fwdir="$app/Contents/Frameworks"
vcore=$(ver "$fwdir/QtCore.framework/Versions/A/QtCore")
vweb=$(ver "$fwdir/QtWebEngineCore.framework/Versions/A/QtWebEngineCore")
vweb_qt=$(linked_qtcore "$fwdir/QtWebEngineCore.framework/Versions/A/QtWebEngineCore")
echo "  QtCore $vcore, QtWebEngineCore $vweb (built against QtCore $vweb_qt)"
web_minor=${vweb#*.}; web_minor=${web_minor%%.*}
if [ -n "$vweb" ] && [ "$web_minor" -ge 100 ] 2>/dev/null; then
  versions_match=0
  [ -n "$vcore" ] && [ -n "$vweb_qt" ] && [ "$vcore" = "$vweb_qt" ] && versions_match=1
else
  versions_match=0
  [ -n "$vcore" ] && [ -n "$vweb" ] && [ "$vcore" = "$vweb" ] && versions_match=1
fi
if [ "$versions_match" != 1 ]; then
  echo "  MISMATCH: QtWebEngineCore must be built for the same Qt minor version as QtCore (private APIs)."
  echo "  Homebrew: do not let 'brew install qtwebengine' upgrade qtbase and friends (HOMEBREW_NO_AUTO_UPDATE=1, or"
  echo "  pin the qt formulae), or the bundle mixes Qt 6.x base libraries with a WebEngine of another minor version."
  rc=1
fi

if [ "$rc" = 0 ]; then echo "OK: the bundle is self-contained for zreader and its WebEngine helper"; fi
exit "$rc"
