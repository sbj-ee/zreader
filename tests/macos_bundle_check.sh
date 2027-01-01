#!/bin/bash
# Regression test for the "EE Book is not viewable on the Mac" bug (blank reader page): the .dmg's QtWebEngineProcess
# helper could not find the bundled Qt frameworks, so no renderer started. Runs on any OS: a fake `otool` serves
# hand-written load commands for a trimmed zreader.app (tests/ has no real Mach-O files).
#
#   macos_bundle_check.sh SCRIPTS_DIR
set -uo pipefail
scripts=${1:?usage: macos_bundle_check.sh SCRIPTS_DIR}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fails=0
ok() { echo "PASS $1"; }
bad() { echo "FAIL $1"; fails=$((fails + 1)); }

# fake otool: -L / -l / -D read FILE.otool-cap-L / FILE.otool-low-l / FILE.otool-D (distinct names: macOS file systems ignore case)
mkdir "$work/bin"
cat > "$work/bin/otool" <<'OT'
#!/bin/bash
case "$1" in
  -L) echo "$2:"; cat "$2.otool-cap-L" 2>/dev/null ;;
  -l) cat "$2.otool-low-l" 2>/dev/null ;;
  -D) echo "$2:"; cat "$2.otool-D" 2>/dev/null ;;
esac
exit 0
OT
chmod +x "$work/bin/otool"
export PATH="$work/bin:$PATH"

# mk FILE VERSION ID DEP... : a Mach-O stand-in (VERSION/ID empty for an executable)
mk() {
  local f="$1" ver="$2" id="$3"; shift 3
  mkdir -p "$(dirname "$f")"; : > "$f"; chmod +x "$f"
  : > "$f.otool-cap-L"
  if [ -n "$id" ]; then printf '\t%s (compatibility version 6.0.0, current version %s)\n' "$id" "$ver" >> "$f.otool-cap-L"; echo "$id" > "$f.otool-D"; fi
  local d
  for d in "$@"; do printf '\t%s (compatibility version 6.0.0, current version %s)\n' "$d" "${ver:-6.11.2}" >> "$f.otool-cap-L"; done
  : > "$f.otool-low-l"
}
rpath() { printf '          cmd LC_RPATH\n      cmdsize 48\n         path %s (offset 12)\n' "$2" >> "$1.otool-low-l"; }

# build FIXTURE_DIR CORE_VERSION : a trimmed bundle laid out like macdeployqt's output
build() {
  local app="$1/zreader.app" fw="$1/zreader.app/Contents/Frameworks" ep='@executable_path/../Frameworks'
  mk "$app/Contents/MacOS/zreader" 6.11.2 "" \
    "$ep/QtCore.framework/Versions/A/QtCore" "$ep/QtWebEngineCore.framework/Versions/A/QtWebEngineCore" /usr/lib/libc++.1.dylib
  mk "$fw/QtCore.framework/Versions/A/QtCore" "$2" "$ep/QtCore.framework/Versions/A/QtCore" /usr/lib/libSystem.B.dylib
  mk "$fw/QtWebChannel.framework/Versions/A/QtWebChannel" 6.11.2 "$ep/QtWebChannel.framework/Versions/A/QtWebChannel" \
    "$ep/QtCore.framework/Versions/A/QtCore"
  mk "$fw/QtWebEngineCore.framework/Versions/A/QtWebEngineCore" 6.11.2 "$ep/QtWebEngineCore.framework/Versions/A/QtWebEngineCore" \
    "$ep/QtWebChannel.framework/Versions/A/QtWebChannel" "$ep/QtCore.framework/Versions/A/QtCore"
  rpath "$fw/QtWebEngineCore.framework/Versions/A/QtWebEngineCore" '@loader_path/../../../'
  mk "$fw/QtPdf.framework/Versions/A/QtPdf" 6.11.2 "$ep/QtPdf.framework/Versions/A/QtPdf" \
    "$ep/QtCore.framework/Versions/A/QtCore"
  local h="$fw/QtWebEngineCore.framework/Versions/A/Helpers/QtWebEngineProcess.app/Contents/MacOS/QtWebEngineProcess"
  mk "$h" 6.11.2 "" '@rpath/QtWebEngineCore.framework/Versions/A/QtWebEngineCore' /usr/lib/libc++.1.dylib
  rpath "$h" '@loader_path/../../../../../../../'
}

# 1. the bug: helper without Contents/Frameworks -> the checker must fail and name the missing library
build "$work/a" 6.11.2
out=$("$scripts/check-macos-bundle.sh" "$work/a/zreader.app" 2>&1); rc=$?
[ "$rc" = 1 ] && ok "broken bundle (helper has no Contents/Frameworks) is rejected" || bad "broken bundle exit status $rc (want 1)"
echo "$out" | grep -q 'UNRESOLVED @executable_path/../Frameworks/QtWebChannel.framework' \
  && ok "the report names QtWebChannel, the library from the Mac crash report" || bad "report does not name QtWebChannel: $out"

# 2. the fix: the link script makes the same bundle pass, with a link that resolves to Contents/Frameworks
"$scripts/macos-link-helper-frameworks.sh" "$work/a/zreader.app" >/dev/null 2>&1 && ok "link script runs" || bad "link script failed"
link="$work/a/zreader.app/Contents/Frameworks/QtWebEngineCore.framework/Versions/A/Helpers/QtWebEngineProcess.app/Contents/Frameworks"
[ -L "$link" ] && [ "$(cd "$link" && pwd -P)" = "$(cd "$work/a/zreader.app/Contents/Frameworks" && pwd -P)" ] \
  && ok "helper Contents/Frameworks is a symlink to the app's Contents/Frameworks" || bad "helper link wrong: $(readlink "$link" 2>&1)"
out=$("$scripts/check-macos-bundle.sh" "$work/a/zreader.app" 2>&1); rc=$?
[ "$rc" = 0 ] && ok "fixed bundle is accepted" || bad "fixed bundle rejected ($rc): $out"

# 0.4.0: a bundle without QtPdf.framework cannot open PDF books -> rejected
build "$work/p" 6.11.2
"$scripts/macos-link-helper-frameworks.sh" "$work/p/zreader.app" >/dev/null 2>&1
rm -rf "$work/p/zreader.app/Contents/Frameworks/QtPdf.framework"
out=$("$scripts/check-macos-bundle.sh" "$work/p/zreader.app" 2>&1); rc=$?
[ "$rc" = 1 ] && echo "$out" | grep -q 'MISSING: QtPdf.framework' \
  && ok "bundle without QtPdf.framework is rejected" || bad "missing QtPdf not caught ($rc): $out"
"$scripts/macos-link-helper-frameworks.sh" "$work/a/zreader.app" >/dev/null 2>&1 && ok "link script is idempotent" || bad "link script not idempotent"

# 3. a Qt base of another minor version than QtWebEngineCore (Homebrew qtbase 6.12 + qtwebengine 6.11) is rejected
build "$work/b" 6.12.0
"$scripts/macos-link-helper-frameworks.sh" "$work/b/zreader.app" >/dev/null 2>&1
out=$("$scripts/check-macos-bundle.sh" "$work/b/zreader.app" 2>&1); rc=$?
{ [ "$rc" = 1 ] && echo "$out" | grep -q 'MISMATCH'; } && ok "QtCore 6.12 with QtWebEngineCore 6.11 is rejected" || bad "version mismatch not caught ($rc): $out"

# 4. a bundle that only works on the build machine (rpath to /opt/homebrew) is rejected
build "$work/c" 6.11.2
"$scripts/macos-link-helper-frameworks.sh" "$work/c/zreader.app" >/dev/null 2>&1
sed -i.bak 's#@executable_path/../Frameworks/QtCore.framework#@rpath/QtCore.framework#' "$work/c/zreader.app/Contents/MacOS/zreader.otool-cap-L"
rpath "$work/c/zreader.app/Contents/MacOS/zreader" /opt/homebrew/lib
out=$("$scripts/check-macos-bundle.sh" "$work/c/zreader.app" 2>&1); rc=$?
[ "$rc" = 1 ] && ok "an @rpath reference that only /opt/homebrew/lib satisfies is rejected" || bad "homebrew-only rpath accepted ($rc)"


# 5. Qt WebEngine 6.140 (Chromium numbering, Qt 6.12) built against the bundled QtCore 6.12 is accepted
build "$work/n" 6.12.1
"$scripts/macos-link-helper-frameworks.sh" "$work/n/zreader.app" >/dev/null 2>&1
we="$work/n/zreader.app/Contents/Frameworks/QtWebEngineCore.framework/Versions/A/QtWebEngineCore"
sed -i.bak '1s/current version 6.11.2)/current version 6.140.1)/' "$we.otool-cap-L"
sed -i.bak 's#\(QtCore.framework/Versions/A/QtCore (compatibility version 6.0.0, current version \)6.11.2#\16.12.1#' "$we.otool-cap-L"
out=$("$scripts/check-macos-bundle.sh" "$work/n/zreader.app" 2>&1); rc=$?
{ [ "$rc" = 0 ] && echo "$out" | grep -q 'QtWebEngineCore 6.140'; } && ok "QtWebEngineCore 6.140 built against QtCore 6.12 is accepted" || bad "Chromium-numbered WebEngine rejected ($rc): $out"

# 6. Qt WebEngine 6.140 built against another Qt minor is rejected
build "$work/m" 6.12.1
"$scripts/macos-link-helper-frameworks.sh" "$work/m/zreader.app" >/dev/null 2>&1
we="$work/m/zreader.app/Contents/Frameworks/QtWebEngineCore.framework/Versions/A/QtWebEngineCore"
sed -i.bak 's/current version 6.11.2)/current version 6.140.1)/' "$we.otool-cap-L"
out=$("$scripts/check-macos-bundle.sh" "$work/m/zreader.app" 2>&1); rc=$?
{ [ "$rc" = 1 ] && echo "$out" | grep -q 'MISMATCH'; } && ok "QtWebEngineCore 6.140 built against QtCore 6.11 is rejected" || bad "Chromium-numbered mismatch not caught ($rc): $out"

echo "$fails failure(s)"
[ "$fails" = 0 ]
