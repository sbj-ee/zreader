# Releasing zreader (and what the in-app updater needs)

The in-app updater (Help ▸ Check for Updates…, from 0.2.0) installs a release only if it was **signed by the owner**.
This page is the signing key setup (once) and the steps for each release. Nothing here is automated: tagging, publishing
and signing are done by hand, and the **secret signing key stays on the owner's own machine** (never in this
repository, the app or a hosted build service).

## What a release must contain

A GitHub release on `sbj-ee/zreader`, tag `v<version>` (for example `v1.0.0`), not a draft or pre-release, with these assets:

| asset | what |
|---|---|
| `zreader_<version>_amd64.deb` | the Linux package (`scripts/package-deb.sh`; for a pre-release `0.3.0-rc.1` the Debian spelling is `0.3.0~rc.1`) |
| `zreader-<version>-macos-arm64.dmg` | the Developer ID signed and notarized macOS image (`scripts/package-macos.sh`) |
| `SHA256SUMS` | `sha256sum` lines (`<64 hex>  <file name>`) for the packages above |
| `SHA256SUMS.minisig` | the minisign signature of `SHA256SUMS` (below) |

The release body is shown in the update dialog as the release notes (Markdown); put the changelog section there.
A release without `SHA256SUMS.minisig` is shown as "Unsigned release" and cannot be installed from the app.

## Signing key

The release key was made on 2026-10-25 (0.3.1):

- secret key: `~/.minisign/zreader-release.key` (mode 600, password-protected)
- its password: `~/.minisign/zreader-release.password` (mode 600)
- public key: `~/.minisign/zreader-release.pub`, key ID **E6FF6C6C95786F70**, built into `core/UpdateSigningKey.cpp`

Neither the secret key nor its password goes in the repository, the app, chat or another machine. Keep an offline backup.
The minisign key and its password stay on the owner's Linux machine. Sign a release's checksums there by feeding the password
on stdin from the password file; typing the password at minisign's prompt does not work.

```sh
minisign -Sm SHA256SUMS -s ~/.minisign/zreader-release.key < ~/.minisign/zreader-release.password
minisign -Vm SHA256SUMS -p ~/.minisign/zreader-release.pub
```

Builds before 1.0.0 look for updates on another server: install 1.0.0 by hand once.

If the key is lost or leaked, make a new pair (`minisign -G`), ship a release that carries the new public key (signed with
the old key if it is still safe), and stop using the old one. An app updates only to releases signed with the key it was
built with.

## macOS Developer ID signing and notarization (once)

By default, `scripts/package-macos.sh` signs the Apple Silicon (arm64) app and DMG with an Apple
**Developer ID Application** certificate and notarizes both with Apple. This is separate from the minisign release key.
No GitHub secrets or GitHub Actions are involved.

1. Install your Developer ID Application certificate and its private key in the login keychain of the Mac that builds
   releases. Check that it is available:

   ```sh
   security find-identity -v -p codesigning
   ```

2. In App Store Connect, create an API key that can submit to the notary service and keep the downloaded `.p8` file in a
   safe place outside the repository. Store the credentials once as a keychain profile on the release Mac:

   ```sh
   xcrun notarytool store-credentials zreader-notary --key /path/to/AuthKey.p8 --key-id <key-id> --issuer <issuer-id>
   xcrun notarytool history --keychain-profile zreader-notary
   ```

   If the first command cannot write to the default keychain, add `--keychain "$HOME/Library/Keychains/login.keychain-db"`
   to it.

The script uses these environment variables:

- `ZREADER_SIGN_IDENTITY`: the full name or certificate SHA-1 of a Developer ID Application identity. If unset, the script
  selects the single valid Developer ID Application identity for the zreader release team.
- `ZREADER_NOTARY_PROFILE`: the notarytool keychain profile; default `zreader-notary`.

Both are checked before the build starts. If either is missing or unavailable, the script stops with an error.
For a local test build only, add `--adhoc` to sign ad hoc without notarization, or `--no-sign` to skip signing.
Do not publish DMGs made with either option.

## Each release

1. Build both packages from the same release commit. On Linux, run `scripts/package-deb.sh`, which writes
   `build-pkg/zreader_<version>_amd64.deb`. On the Mac, run the following (libzip details in
   [PACKAGING.md](PACKAGING.md)):

   ```sh
   scripts/macos-sign-notarize.sh preflight
   scripts/macos-libzip.sh /tmp/zreader-build
   PKG_CONFIG_PATH=/tmp/zreader-build/libzip/lib/pkgconfig \
     scripts/package-macos.sh --qt-prefix <Qt prefix>
   ```

   With Homebrew, `<Qt prefix>` can be `$(brew --prefix)`. Both notarizations must return `Accepted`. The script signs
   inside-out with the hardened runtime and secure timestamps, notarizes and staples the app, then builds, signs,
   notarizes and staples the DMG. The DMG appears at `dist/zreader-<version>-macos-arm64.dmg` only after verification.
   To verify it again without launching the app:

   ```sh
   dmg=dist/zreader-<version>-macos-arm64.dmg
   codesign --verify --strict --verbose=2 "$dmg"
   xcrun stapler validate "$dmg"
   spctl -a -t open --context context:primary-signature -vv "$dmg"
   mkdir -p /tmp/zreader-verify
   hdiutil attach -readonly -nobrowse -noautoopen -mountpoint /tmp/zreader-verify "$dmg"
   codesign --verify --deep --strict --verbose=2 /tmp/zreader-verify/zreader.app
   xcrun stapler validate /tmp/zreader-verify/zreader.app
   spctl -a -vv /tmp/zreader-verify/zreader.app
   hdiutil detach /tmp/zreader-verify
   ```

   Copy the Linux package to
   the Mac, next to the **final stapled DMG**. Do not change the DMG after
   computing its checksum.

2. On the Mac, make the checksum file over the Linux package and the **final stapled DMG** (the Linux package first, then
   the DMG):

   ```sh
   shasum -a 256 zreader_<version>_amd64.deb > SHA256SUMS            # (on Linux: sha256sum zreader_<version>_amd64.deb > SHA256SUMS)
   shasum -a 256 zreader-<version>-macos-arm64.dmg >> SHA256SUMS     # (on Linux: sha256sum zreader-<version>-macos-arm64.dmg >> SHA256SUMS)
   shasum -a 256 -c SHA256SUMS                                      # (on Linux: sha256sum -c SHA256SUMS)
   ```

   Copy `SHA256SUMS` to the Linux machine that holds the minisign key (for example into `~/zreader-release-<version>/`),
   and **sign it there with minisign**. Feed the key password on stdin from the password file; typing it at the prompt
   does not work:

   ```sh
   cd ~/zreader-release-<version>
   minisign -Sm SHA256SUMS -s ~/.minisign/zreader-release.key < ~/.minisign/zreader-release.password    # writes SHA256SUMS.minisig
   minisign -Vm SHA256SUMS -p ~/.minisign/zreader-release.pub                                             # check it: "Signature and comment signature verified"
   ```

   `SHA256SUMS` must not be edited after signing (even a trailing newline breaks the signature). The app accepts minisign's
   default prehashed (`ED`) and legacy (`Ed`) signatures.
3. Gather both packages and the signed pair of files (`SHA256SUMS` and `SHA256SUMS.minisign`) in one directory. Before publishing,
   run `sha256sum -c SHA256SUMS` and verify the minisign signature again. Tag `v<version>` at the commit the packages
   were built from, push the tag, and publish the release with the changelog entry as the body:

   ```sh
   gh release create v<version> --verify-tag --title "zreader <version>" --notes-file NOTES.md \
     zreader_<version>_amd64.deb zreader-<version>-macos-arm64.dmg SHA256SUMS SHA256SUMS.minisig
   ```
4. Test the update from an older build before telling anyone: Help ▸ Check for Updates… should offer it, "Signature
   verified", then install.
