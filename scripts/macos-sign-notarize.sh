#!/bin/bash
# Local macOS Developer ID signing and notarization. Used by scripts/package-macos.sh.
#   scripts/macos-sign-notarize.sh preflight
#   scripts/macos-sign-notarize.sh sign-app /path/to/app.app      (after preflight, or run preflight first)
set -euo pipefail

fail() { echo "error: $*" >&2; exit 1; }

notary_profile="${ZREADER_NOTARY_PROFILE:-zreader-notary}"
signing_identity=""

# Fingerprint of the release team ID, so the identifier itself is not stored in this public repository.
release_team_fingerprint=2dcd47409258a5006c71c51b4d974717359b2de6dd3efc09319df00cae430f23

preflight() {
  local identities line fingerprint team count=0 requested="${ZREADER_SIGN_IDENTITY:-}"
  local hash name seen="" parsed
  [ "$requested" != "-" ] || fail "ZREADER_SIGN_IDENTITY cannot be '-'. Use --adhoc only for a local test build."
  identities=$(security find-identity -v -p codesigning 2>/dev/null) ||
    fail "could not read code signing identities; unlock the login keychain and try again."
  while IFS= read -r line; do
    case "$line" in
      *') '*'"'*) ;;
      *) continue ;;
    esac
    parsed=$(printf '%s\n' "$line" | sed -n 's/^[[:space:]]*[0-9][0-9]*)[[:space:]]*\([0-9A-Fa-f][0-9A-Fa-f]*\)[[:space:]]*"\(.*\)"[[:space:]]*$/\1|\2/p')
    [ -n "$parsed" ] || continue
    hash="${parsed%%|*}"
    name="${parsed#*|}"
    case "$seen" in *" $hash "*) continue ;; esac
    seen="$seen $hash "
    if [ -n "$requested" ]; then
      if [ "$requested" = "$hash" ] || [ "$requested" = "$name" ]; then
        case "$name" in
          "Developer ID Application: "*) ;;
          *) fail "ZREADER_SIGN_IDENTITY is not a Developer ID Application identity." ;;
        esac
        signing_identity="$hash"
        count=$((count + 1))
      fi
    else
      case "$name" in
        "Developer ID Application: "*\(*\))
          team="${name##*(}"
          team="${team%)}"
          fingerprint=$(printf '%s' "$team" | shasum -a 256 | awk '{print $1}')
          if [ "$fingerprint" = "$release_team_fingerprint" ]; then
            signing_identity="$hash"
            count=$((count + 1))
          fi
          ;;
      esac
    fi
  done <<< "$identities"
  [ "$count" -gt 0 ] || fail "no matching Developer ID Application signing identity found in the keychain. Install the release certificate or set ZREADER_SIGN_IDENTITY; use --adhoc only for a local test build. See docs/RELEASING.md."
  [ "$count" -eq 1 ] || fail "multiple matching Developer ID Application identities found; set ZREADER_SIGN_IDENTITY to the certificate SHA-1 shown by security find-identity -v -p codesigning."
  if ! xcrun notarytool history --keychain-profile "$notary_profile" </dev/null >/dev/null 2>&1; then
    fail "could not use notarytool keychain profile '$notary_profile'. Store it as described in docs/RELEASING.md, unlock the keychain, check the network connection, or set ZREADER_NOTARY_PROFILE. No unsigned or ad-hoc release will be built."
  fi
  echo "== Developer ID identity and notarytool profile '$notary_profile' are available"
}

work=""
mount_point=""
cleanup() {
  if [ -n "$mount_point" ]; then
    hdiutil detach "$mount_point" -quiet 2>/dev/null || hdiutil detach "$mount_point" -force -quiet 2>/dev/null || true
  fi
  if [ -n "$work" ]; then rm -rf "$work"; fi
  if [ -n "${pending_dir:-}" ]; then rm -rf "$pending_dir"; fi
}
setup_work() {
  work=$(mktemp -d "${TMPDIR:-/tmp}/zreader-sign.XXXXXX")
  trap cleanup EXIT
}

sign_one() {
  echo "  sign: ${1#"$signing_app"/}"
  codesign --force --options runtime --timestamp --sign "$signing_identity" "$@"
}

deepest_first() {
  awk '{ n = gsub("/", "/"); print n "\t" $0 }' | sort -t "$(printf '\t')" -k1,1nr -k2,2 | cut -f2-
}

sign_app() {
  if [ ! -f "$webengine_entitlements" ]; then
    fail "missing QtWebEngineProcess entitlements: $webengine_entitlements"
  fi

  signing_app="$1"
  [ -n "$signing_identity" ] || fail "signing identity has not been selected"
  [ -d "$signing_app" ] || fail "app bundle not found: $signing_app"
  xattr -cr "$signing_app"
  # A previous packaging run in the same build directory may have stapled this app.
  if [ -f "$signing_app/Contents/CodeResources" ] && [ ! -L "$signing_app/Contents/CodeResources" ]; then
    rm -f "$signing_app/Contents/CodeResources"
  fi

  local f rel bundle main="$signing_app/Contents/MacOS"
  local main_name
  main_name=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$signing_app/Contents/Info.plist")
  main="$main/$main_name"
  : > "$work/dylibs"; : > "$work/plugins"; : > "$work/helpers"; : > "$work/frameworks"; : > "$work/apphelpers"

  find "$signing_app/Contents" -type d \( -name '*.framework' -o -name '*.app' -o -name '*.xpc' \) -print |
    deepest_first > "$work/bundles"
  while IFS= read -r bundle; do
    case "$bundle" in
      *.framework) printf '%s\n' "$bundle" >> "$work/frameworks" ;;
      *) printf '%s\n' "$bundle" >> "$work/apphelpers" ;;
    esac
  done < "$work/bundles"

  # Detect every Mach-O file by its magic bytes. find does not follow symlinks.
  : > "$work/framework-binaries"
  find "$signing_app/Contents" -type f -print0 | perl -0 -ne '
    chomp;
    if (open(my $fh, "<", $_)) {
      binmode $fh;
      my $m = "";
      read($fh, $m, 4);
      close $fh;
      print "$_\n" if unpack("H*", $m) =~ /^(cffaedfe|cefaedfe|cafebabe|cafebabf|feedfacf|feedface)$/;
    }
  ' > "$work/macho"
  while IFS= read -r f; do
    [ "$f" != "$main" ] || continue
    rel="${f#"$signing_app"/}"
    case "$rel" in
      Contents/PlugIns/*) printf '%s\n' "$f" >> "$work/plugins"; continue ;;
    esac
    case "$f" in
      *.dylib|*.so) printf '%s\n' "$f" >> "$work/dylibs"; continue ;;
    esac
    case "$rel" in
      *.framework/*) printf '%s\n' "$f" >> "$work/framework-binaries" ;;
      *) printf '%s\n' "$f" >> "$work/helpers" ;;
    esac
  done < "$work/macho"

  echo "== sign dylibs"
  while IFS= read -r f; do sign_one "$f"; done < "$work/dylibs"
  echo "== sign plugins"
  while IFS= read -r f; do sign_one "$f"; done < "$work/plugins"

  echo "== sign helper apps and frameworks, inside-out"
  # Helper apps are nested inside QtWebEngineCore.framework, so seal them before that framework.
  sign_helper_apps
  while IFS= read -r bundle; do
    echo "  framework: ${bundle#"$signing_app"/}"
    while IFS= read -r f; do
      case "$f" in
        "$bundle"/*)
          rel="${f#"$bundle"/}"
          case "$rel" in
            *.framework/*|*.app/*|*.xpc/*) continue ;;
          esac
          sign_one "$f"
          ;;
      esac
    done < "$work/framework-binaries"
    sign_one "$bundle"
  done < "$work/frameworks"

  while IFS= read -r f; do
    case "$f" in
      *.app/*|*.xpc/*) ;;
      *) sign_one "$f" ;;
    esac
  done < "$work/helpers"

  echo "== sign main app"
  sign_one "$signing_app"
  codesign --verify --deep --strict --verbose=2 "$signing_app"
}

sign_helper_apps() {
  local bundle
  while IFS= read -r bundle; do
    if [ "$(basename "$bundle")" = QtWebEngineProcess.app ] && [ -n "${webengine_entitlements:-}" ]; then
      codesign --force --options runtime --timestamp --entitlements "$webengine_entitlements" --sign "$signing_identity" "$bundle"
      echo "  signed helper: ${bundle#"$signing_app"/}"
    else
      sign_one "$bundle"
    fi
  done < "$work/apphelpers"
}

webengine_entitlements="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/packaging/macos/QtWebEngineProcess.entitlements"

notarize() {
  local target="$1" label="$2" rc=0 id status
  echo "== notarize $label"
  xcrun notarytool submit "$target" --keychain-profile "$notary_profile" --wait --timeout 30m \
    --output-format json </dev/null > "$work/notary.json" 2> "$work/notary.err" || rc=$?
  cat "$work/notary.json"
  cat "$work/notary.err" >&2
  id=$(/usr/bin/plutil -extract id raw -o - "$work/notary.json" 2>/dev/null || true)
  status=$(/usr/bin/plutil -extract status raw -o - "$work/notary.json" 2>/dev/null || true)
  if [ "$rc" -ne 0 ] || [ "$status" != "Accepted" ]; then
    if [ -n "$id" ]; then
      xcrun notarytool log "$id" --keychain-profile "$notary_profile" </dev/null >&2 || true
    fi
    fail "notarization of $label failed (status: ${status:-unknown}). Nothing will be published."
  fi
  echo "== notarization of $label: Accepted ($id)"
}

staple() {
  local target="$1" attempt
  for attempt in 1 2 3 4 5; do
    if xcrun stapler staple "$target"; then
      xcrun stapler validate "$target"
      return 0
    fi
    [ "$attempt" -lt 5 ] || fail "could not staple $target"
    sleep 5
  done
}

notarize_app() {
  local target="$1"
  rm -f "$work/zreader-app.zip"
  ditto -c -k --keepParent "$target" "$work/zreader-app.zip"
  notarize "$work/zreader-app.zip" "zreader.app"
  staple "$target"
  spctl -a -vv "$target"
}

notarize_dmg() {
  local target="$1"
  codesign --force --timestamp --sign "$signing_identity" "$target"
  codesign --verify --strict --verbose=2 "$target"
  notarize "$target" "the DMG"
  staple "$target"
  codesign --verify --strict --verbose=2 "$target"
  xcrun stapler validate "$target"
  spctl -a -t open --context context:primary-signature -vv "$target"

  mkdir -p "$work/mount"
  hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$work/mount" "$target" </dev/null >/dev/null
  mount_point="$work/mount"
  codesign --verify --deep --strict "$work/mount/zreader.app"
  xcrun stapler validate "$work/mount/zreader.app"
  spctl -a -vv "$work/mount/zreader.app"
  hdiutil detach "$mount_point" -quiet
  mount_point=""
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
  case "${1:-}" in
    preflight) preflight ;;
    sign-app)
      [ "$#" -eq 2 ] || fail "usage: $0 sign-app /path/to/app.app"
      preflight
      setup_work
      sign_app "$2"
      ;;
    *) fail "usage: $0 preflight | sign-app /path/to/app.app" ;;
  esac
fi
