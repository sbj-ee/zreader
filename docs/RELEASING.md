# Releasing zreader (and what the in-app updater needs)

The in-app updater (Help ▸ Check for Updates…, from 0.2.0) installs a release only if it was **signed by the owner**.
This page is the signing key setup (once) and the steps for each release. Nothing here is automated: tagging, publishing
and signing are the owner's call, and the **secret signing key stays on the owner's own machine** (never in this
repository, in the app, on dragon or on any build machine).

## What a release must contain

A Gitea release on `stevebj/zreader-releases`, tag `v<version>` (for example `v0.2.1`), not a draft, with these assets:

| asset | what |
|---|---|
| `zreader_<version>_amd64.deb` | the Linux package (`scripts/package-deb.sh`; for a pre-release `0.3.0-rc.1` the Debian spelling is `0.3.0~rc.1`) |
| `zreader-<version>-macos-arm64.dmg` | the macOS image (`scripts/package-macos.sh`) |
| `SHA256SUMS` | `sha256sum` lines (`<64 hex>  <file name>`) for the packages above |
| `SHA256SUMS.minisig` | the minisign signature of `SHA256SUMS` (below) |

The release body is shown in the update dialog as the release notes (Markdown); put the changelog section there.
A release without `SHA256SUMS.minisig` is shown as "Unsigned release" and cannot be installed from the app (v0.1.8 is one).

## Signing key

The release key was made on 2026-10-25 (0.3.1) on vertex, the owner's desktop and Linux build machine:

- secret key: `~/.minisign/zreader-release.key` (mode 600, password-protected)
- its password: `~/.minisign/zreader-release.password` (mode 600)
- public key: `~/.minisign/zreader-release.pub`, key ID **E6FF6C6C95786F70**, built into `core/UpdateSigningKey.cpp`

Neither the secret key nor its password goes in the repository, the app, chat or another machine. Keep an offline backup.
Sign a release's checksums on vertex:

```sh
minisign -S -s ~/.minisign/zreader-release.key -m SHA256SUMS < ~/.minisign/zreader-release.password
minisign -V -p ~/.minisign/zreader-release.pub -m SHA256SUMS
```

Builds before 0.3.1 have no key and can find updates but never install one; install 0.3.1 by hand once
(`sudo apt install ./zreader_0.3.1_amd64.deb`, or the .dmg). From then on the app updates itself.

If the key is lost or leaked, make a new pair (`minisign -G`), ship a release that carries the new public key (signed with
the old key if it is still safe), and stop using the old one. An app updates only to releases signed with the key it was
built with.

## Each release

1. Build the packages: `scripts/package-deb.sh` on Linux, `scripts/package-macos.sh --qt-prefix ...` on the Mac. Copy both
   files next to each other on the machine that holds your signing key.
2. Make the checksum file and **sign it** (this is the signing step; it asks for the key password):

   ```sh
   sha256sum zreader_<version>_amd64.deb > SHA256SUMS            # (macOS has no sha256sum: shasum -a 256 FILE > SHA256SUMS)
   shasum -a 256 zreader-<version>-macos-arm64.dmg >> SHA256SUMS  # on macOS use shasum for both lines
   minisign -Sm SHA256SUMS -s ~/.minisign/zreader-release.key    # writes SHA256SUMS.minisig
   minisign -Vm SHA256SUMS -p zreader-release.pub                # check it: "Signature and comment signature verified"
   ```

   `SHA256SUMS` must not be edited after signing (even a trailing newline breaks the signature). The app accepts minisign's
   default prehashed (`ED`) and legacy (`Ed`) signatures.
3. Create the release on Gitea (tag `v<version>`, title `v<version>`, the changelog entry as the body) and attach the two
   packages, `SHA256SUMS` and `SHA256SUMS.minisig` (web UI: Releases ▸ New Release).
4. Test the update from an older build before telling anyone: Help ▸ Check for Updates… should offer it, "Signature
   verified", then install.

## Read access for the app

The repository is private: Gitea answers an anonymous `releases/latest` request (and every asset download) with 404.
The app therefore takes an optional access token in Preferences ▸ Updates. Create one in Gitea (Settings ▸ Applications ▸
Generate New Token) with **only** the `read:repository` scope, and type it into each machine's Preferences. It is stored
in that machine's settings file (mode 0600), never inside the app or the repository, and sent only to the configured server.
It is not your normal API token; a read-only token can see releases but cannot change anything.

The alternative is to make the releases public (a public `zreader-releases` repository that holds only the release files,
or make this repository public) and leave the token empty. That is the owner's decision; the app works with either.
