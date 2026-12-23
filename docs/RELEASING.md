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
| `zreader-<version>-macos-arm64.dmg` | the macOS image (`scripts/package-macos.sh`) |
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
Sign a release's checksums:

```sh
minisign -S -s ~/.minisign/zreader-release.key -m SHA256SUMS < ~/.minisign/zreader-release.password
minisign -V -p ~/.minisign/zreader-release.pub -m SHA256SUMS
```

Builds before 1.0.0 look for updates on another server: install 1.0.0 by hand once.

If the key is lost or leaked, make a new pair (`minisign -G`), ship a release that carries the new public key (signed with
the old key if it is still safe), and stop using the old one. An app updates only to releases signed with the key it was
built with.

## Each release

1. Build the packages: `scripts/package-deb.sh` on Linux, `scripts/package-macos.sh --qt-prefix ...` on the Mac (with
   the libzip from `scripts/macos-libzip.sh`, see [PACKAGING.md](PACKAGING.md)). Copy both files next to each other
   on the machine that holds your signing key.
2. Make the checksum file and **sign it** (this is the signing step; it asks for the key password):

   ```sh
   sha256sum zreader_<version>_amd64.deb > SHA256SUMS            # (macOS has no sha256sum: shasum -a 256 FILE > SHA256SUMS)
   shasum -a 256 zreader-<version>-macos-arm64.dmg >> SHA256SUMS  # on macOS use shasum for both lines
   minisign -Sm SHA256SUMS -s ~/.minisign/zreader-release.key    # writes SHA256SUMS.minisig
   minisign -Vm SHA256SUMS -p zreader-release.pub                # check it: "Signature and comment signature verified"
   ```

   `SHA256SUMS` must not be edited after signing (even a trailing newline breaks the signature). The app accepts minisign's
   default prehashed (`ED`) and legacy (`Ed`) signatures.
3. Tag `v<version>`, push the tag, and publish the release with the changelog entry as the body:

   ```sh
   gh release create v<version> --verify-tag --title "zreader <version>" --notes-file NOTES.md \
     zreader_<version>_amd64.deb zreader-<version>-macos-arm64.dmg SHA256SUMS SHA256SUMS.minisig
   ```
4. Test the update from an older build before telling anyone: Help ▸ Check for Updates… should offer it, "Signature
   verified", then install.
