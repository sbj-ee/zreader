#!/bin/bash
# Mocked preflight tests: never use real credentials or launch an app.
set -uo pipefail
scripts=${1:?usage: macos_signing_preflight.sh SCRIPTS_DIR}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin"
fails=0

cat > "$work/bin/uname" <<'MOCK'
#!/bin/bash
case "${1:-}" in
  -s) echo Darwin ;;
  -m) echo arm64 ;;
  *) echo Darwin ;;
esac
MOCK
cat > "$work/bin/security" <<'MOCK'
#!/bin/bash
case "${MOCK_IDENTITIES:-none}" in
  none) echo '     0 valid identities found' ;;
  other) echo '  1) AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA "Apple Development: Example (AAAAAAAAAA)"' ;;
  dev) echo '  1) BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB "Developer ID Application: Example (BBBBBBBBBB)"' ;;
  duplicate)
    echo '  1) BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB "Developer ID Application: Example (BBBBBBBBBB)"'
    echo '  2) CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC "Developer ID Application: Example (BBBBBBBBBB)"'
    ;;
esac
MOCK
cat > "$work/bin/xcrun" <<'MOCK'
#!/bin/bash
echo "$*" >> "$MOCK_LOG"
profile=""
while [ "$#" -gt 0 ]; do
  if [ "$1" = --keychain-profile ]; then profile="$2"; shift; fi
  shift
done
[ "${MOCK_PROFILE:-yes}" = yes ] && [ "$profile" = "${MOCK_EXPECT_PROFILE:-zreader-notary}" ]
MOCK
cat > "$work/bin/cmake" <<'MOCK'
#!/bin/bash
echo cmake >> "$MOCK_LOG"
exit 99
MOCK
chmod +x "$work/bin/"*

export PATH="$work/bin:$PATH"
export MOCK_LOG="$work/log"
export ZREADER_SIGN_IDENTITY=""
unset ZREADER_NOTARY_PROFILE

check() {
  local label="$1" want="$2" text="$3" output rc=0
  shift 3
  : > "$MOCK_LOG"
  output=$("$@" 2>&1) || rc=$?
  if { [ "$want" = pass ] && [ "$rc" -eq 0 ]; } || { [ "$want" = fail ] && [ "$rc" -ne 0 ]; }; then
    if [[ "$output" == *"$text"* ]] && ! grep -qx cmake "$MOCK_LOG"; then
      echo "PASS $label"
      return
    fi
  fi
  echo "FAIL $label (exit $rc)"
  echo "$output"
  fails=$((fails + 1))
}

helper="$scripts/macos-sign-notarize.sh"
package="$scripts/package-macos.sh"

check 'missing identity stops before building' fail 'no matching Developer ID' bash "$package" --qt-prefix /missing
check 'non-Developer ID identity is not selected' fail 'no matching Developer ID' env MOCK_IDENTITIES=other bash "$helper" preflight
check 'another team is not selected by default' fail 'no matching Developer ID' env MOCK_IDENTITIES=dev bash "$helper" preflight
check 'explicit Developer ID identity' pass 'are available' env MOCK_IDENTITIES=dev ZREADER_SIGN_IDENTITY='Developer ID Application: Example (BBBBBBBBBB)' bash "$helper" preflight
check 'explicit certificate hash' pass 'are available' env MOCK_IDENTITIES=dev ZREADER_SIGN_IDENTITY=BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB bash "$helper" preflight
check 'ambiguous identity fails' fail 'multiple matching' env MOCK_IDENTITIES=duplicate ZREADER_SIGN_IDENTITY='Developer ID Application: Example (BBBBBBBBBB)' bash "$helper" preflight
check 'ad-hoc identity is rejected in release mode' fail 'cannot be' env ZREADER_SIGN_IDENTITY=- bash "$package" --qt-prefix /missing
check 'development identity override is rejected' fail 'not a Developer ID' env MOCK_IDENTITIES=other ZREADER_SIGN_IDENTITY=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA bash "$helper" preflight
check 'missing profile stops before building' fail 'could not use notarytool keychain profile' env MOCK_IDENTITIES=dev ZREADER_SIGN_IDENTITY=BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB MOCK_PROFILE=no bash "$package" --qt-prefix /missing
check 'custom profile' pass "profile 'custom-notary'" env MOCK_IDENTITIES=dev ZREADER_SIGN_IDENTITY=BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB ZREADER_NOTARY_PROFILE=custom-notary MOCK_EXPECT_PROFILE=custom-notary bash "$helper" preflight
check 'ad-hoc build does not need credentials' fail 'give --qt-prefix' env -u QT_PREFIX bash "$package" --adhoc
check 'conflicting local modes fail' fail 'cannot be combined' bash "$package" --adhoc --no-sign

exit "$fails"
