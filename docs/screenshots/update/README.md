Screenshots of the in-app updater made by `zreader_update_shots OUTDIR` under `xvfb-run` with a
throw-away library, a fake Gitea on a local port and a throw-away fixture signing key (not a real key). The dialogs'
title strips are drawn by the tool (a virtual display has no window manager). Light and dark themes.

| picture | shows |
|---|---|
| `update-offer-*` | a signed release: notes, the release page link, Install / Skip This Version / Later |
| `update-progress-*` | the download, with the "Signature verified (key ...)" line (shown before the package is fetched) |
| `update-installing-*` | the install step after the signature and the SHA256 checked out (the password prompt is the system's) |
| `update-restart-*` | the restart prompt |
| `update-unsigned-*` | a release without `SHA256SUMS.minisig`: "Unsigned release", Install is off |
| `update-badsignature-*` | a signature made with another key: nothing is downloaded or installed |
| `update-nokey-*` | this build has no signing key: Install is off, with the reason |
| `update-needs-token-*` | a private mirror without an access token |
| `help-menu-*`, `prefs-updates-*` | Help > Check for Updates…; Preferences > Updates |
