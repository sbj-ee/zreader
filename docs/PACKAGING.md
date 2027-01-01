# Packaging zreader

zreader ships as a Debian/Ubuntu `.deb` (built with CPack) and as a macOS `.dmg` (built by a script on a Mac).
Both package the same app; neither puts anything in the repository except the recipes.

## Linux: `.deb`

```sh
scripts/package-deb.sh --inspect       # or by hand:
cmake -S . -B build-pkg -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DZREADER_BUILD_TESTS=OFF \
      -DZREADER_DEB_PACKAGE=ON
cmake --build build-pkg --target zreader zreader_deb_changelog
(cd build-pkg && cpack -G DEB)         # -> build-pkg/zreader_<version>_<arch>.deb
```

Build needs the dev packages from the README (Qt 6 WebEngine, libzip-dev) plus `dpkg-dev` (for `dpkg-shlibdeps`).

What the package is:

- `/usr/bin/zreader`, stripped, no RPATH (it links only against system libraries).
- `/usr/share/zreader/mathjax/` (the app looks in `<bin>/../share/zreader/mathjax`), hicolor icons 16 to 512 px plus
  `scalable/apps/zreader.svg`, `/usr/share/applications/zreader.desktop` (with `MimeType=application/epub+zip`),
  `/usr/share/doc/zreader/` (copyright, changelog.gz, THIRD_PARTY_NOTICES.md, LICENSE.MathJax).
- `ZREADER_DEB_PACKAGE=ON` turns on the CPack setup and the Debian doc files; a plain `cmake --install` leaves them
  out. Configure fails if the top entry of `packaging/debian/changelog` is not the project version, so a version bump
  in `CMakeLists.txt` needs a changelog entry too.
- `Depends`: `dpkg-shlibdeps` fills in the linked libraries (Qt 6 Core/Gui/Widgets/Sql/WebEngineCore/WebEngineWidgets,
  libzip4t64, libc, libstdc++), and the recipe adds the run-time-only pieces it cannot see:
  `libqt6webengine6-data` (WebEngine resources) and `libqt6sql6-sqlite` (the SQLite driver); the
  `QtWebEngineProcess` helper (`libqt6webenginecore6-bin`) comes through `libqt6webenginecore6`.
  `Recommends`: `qt6-wayland`, `qt6-image-formats-plugins`, a font package.
- Read aloud (1.3.0) needs `qt6-multimedia-dev` at build time; `dpkg-shlibdeps` then adds `libqt6multimedia6`. Check that
  it is in `Depends`: a build without the dev package silently has no read-aloud. Piper is **not** packaged or depended
  on (it is GPL-3.0 and installed by the user; see the README).
- macOS (1.4.0): the Qt prefix needs the `qtmultimedia` module. `package-macos.sh` removes Qt's FFmpeg plug-in and the
  FFmpeg libraries from the bundle.
- `postinst` / `postrm` refresh the icon and desktop caches only if `gtk-update-icon-cache` /
  `update-desktop-database` exist, and never fail.
- The in-app updater (0.2.0) adds Qt Network, so `dpkg-shlibdeps` adds `libqt6network6` to `Depends` and `macdeployqt` bundles
  `QtNetwork.framework`. Its Ed25519 check is the vendored, public-domain TweetNaCl (`third_party/tweetnacl/`), so there is no
  libsodium dependency. Release assets and signing: [RELEASING.md](RELEASING.md).
- Targets Ubuntu 24.04 (noble) and derivatives: the Qt 6.4 / `t64` library names are the 24.04 ones. A build on
  another release gets that release's names from `dpkg-shlibdeps`.

Install and remove (needs root, run it yourself):

```sh
sudo apt install ./zreader_1.4.3_amd64.deb      # apt resolves the Qt/WebEngine dependencies from the archive
zreader                                          # or from the application menu
sudo apt remove zreader                          # (purge removes nothing more: no config files)
```

The library and settings live in the user's home (`~/.local/share/zreader`, `~/.config/sbj-ee`) and are not
touched by install or removal.

## macOS: `.dmg`

`scripts/package-macos.sh --qt-prefix <Qt prefix>` (Apple Silicon, macOS 14+) does, in order: configure a Release
build, build the bundle (CMake fills in `Info.plist` from `app/Info.plist.in`: name, bundle id
`com.sbj-ee.zreader`, version, `LSMinimumSystemVersion`, `NSHighResolutionCapable`, the `.epub` document type, and
puts `zreader.icns`, `THIRD_PARTY_NOTICES.md` and `mathjax/` in `Contents/Resources`), run `macdeployqt` (Qt frameworks, QtWebEngineCore with its
`QtWebEngineProcess.app` helper, plugins incl. the SQLite driver, libzip), check the bundle (helper present, SQLite
driver present, nothing links outside the bundle), sign and notarize it with Developer ID and Apple, and make `zreader-<version>-macos-arm64.dmg`
(UDZO, with the app and an `/Applications` symlink), printing the sha256.

Requirements: Xcode (or command line tools), cmake, ninja, libzip, and **a Qt 6 that includes Qt WebEngine at the same
version as Qt itself** (QtWebEngine uses Qt private APIs and must match the Qt base version exactly). If WebEngine is
not under `--qt-prefix`, the script looks in Homebrew's `qtwebengine` keg and the Homebrew prefix, or takes
`--webengine-prefix DIR`.

### Getting Qt WebEngine on the Mac

- Homebrew ships Qt split into formulae; install `qtwebengine` as well as `qtbase`. WebEngine must be the same version as the
  Qt base, and Homebrew's `qtbase` can be ahead of its `qtwebengine`: compare `brew info qtbase qtwebengine` first, and set
  `HOMEBREW_NO_AUTO_UPDATE=1` so an install does not upgrade Qt underneath it.
- Build on an APFS volume. ExFAT has no symlinks, so Qt frameworks and app bundles cannot live there.

### A `.dmg` for other Macs: libzip

Homebrew builds libzip (and the liblzma and libzstd it links) for the macOS it is installed on, and `macdeployqt` bundles
them, so the app may not start on an older macOS than the build machine's. For a release, build libzip for
`ZREADER_MACOS_MIN` first; nothing is installed outside the work folder:

```sh
scripts/macos-libzip.sh ~/zreader-build
PKG_CONFIG_PATH=~/zreader-build/libzip/lib/pkgconfig scripts/package-macos.sh --qt-prefix <Qt prefix>
```

`package-macos.sh` lists any bundled binary that needs a newer macOS than the app says it supports. The Qt prefix must also
include the **Qt PDF** module.

### Homebrew's split Qt: what `package-macos.sh` works around

- `macdeployqt` prints `ERROR: Cannot resolve rpath "@rpath/QtSvg.framework/..."`: Homebrew's `iconengines/libqsvgicon.dylib`
  (always deployed) links QtSvg, which zreader does not use. The script drops the `iconengines` plugin folder.
- `macdeployqt` copies `QtWebEngineProcess.app` but leaves its Qt references as absolute `/opt/homebrew/opt/qt*/lib/...`
  paths, so the bundle still linked outside itself and the script stopped with "the bundle still links against libraries
  outside it". The script now rewrites them to `@rpath/...` (the helper's rpath already points at `Contents/Frameworks`).
- The generated header is `zreader_version.hpp` (it was `version.hpp`, which collides with `core/Version.hpp` on macOS's
  case-insensitive file system and broke the build).
- Brew currently has `qtbase` 6.12.0 but `qtwebengine` 6.11.2. The script builds and bundles that mix, but WebEngine must
  match Qt exactly, so pin or upgrade until the versions agree (`brew info qtbase qtwebengine`).

### Why a bundle can build, sign and open the library, and still show every book as a blank page

The reader page is a QtWebEngine view; Chromium runs its renderer in the separate `QtWebEngineProcess` helper inside
`QtWebEngineCore.framework`. `codesign --verify` and a successful library import say nothing about that helper.
Two things must hold, and `scripts/package-macos.sh` now enforces both (and `scripts/check-macos-bundle.sh APP` checks any
bundle without launching it):

1. **The helper must find the bundled Qt frameworks.** `macdeployqt` rewrites the frameworks to
   `@executable_path/../Frameworks/...`; for the helper that is `QtWebEngineProcess.app/Contents/Frameworks`, which does not
   exist, so it dies at launch with `Library not loaded: @executable_path/../Frameworks/QtWebChannel.framework/...` (macOS
   writes a `QtWebEngineProcess-*.ips` crash report each time the reader tries to start it). `scripts/macos-link-helper-frameworks.sh`
   adds the symlink `QtWebEngineProcess.app/Contents/Frameworks -> ../../../../../..` (the app's `Contents/Frameworks`).
2. **QtWebEngineCore and QtCore must be the same Qt minor version** (WebEngine uses Qt private APIs). Homebrew's `qtbase`
   moves ahead of `qtwebengine` (6.12.0 vs 6.11.2 on 2026-10-16); `brew install qtwebengine` without
   `HOMEBREW_NO_AUTO_UPDATE=1`, or any later `brew upgrade`, produces the mix.
   `check-macos-bundle.sh` fails the build when `QtCore` and `QtWebEngineCore` differ in major.minor.

### First launch and Gatekeeper

Starting with 1.4.3, the default `.dmg` and the app inside it are **Developer ID signed and notarized**, and both have
stapled notarization tickets. Open the image, drag zreader to Applications, and open it. See [RELEASING.md](RELEASING.md)
for the one-time setup and verification commands.

Local test builds made with `--adhoc`, and releases through 1.4.2, are **not notarized** and only **ad-hoc signed**
(`codesign -s -`). Apple Silicon requires at least an ad-hoc signature, which is what makes the app run at all.
For those local builds or older releases:

- A copy that was **downloaded** (browser, AirDrop, Messages, mail) carries the quarantine attribute, and Gatekeeper
  blocks the first launch: "zreader can't be opened because Apple cannot check it for malicious software" (or "zreader is
  damaged" on some builds). On macOS 15 and later the old "right-click > Open" shortcut no longer bypasses this. Try to open
  the app once, then go to **System Settings > Privacy & Security**, scroll to Security and click **Open Anyway**
  (it asks for the login password), then open the app again and confirm.
- Alternatively, remove the quarantine flag and open normally:
  `xattr -dr com.apple.quarantine /Applications/zreader.app`
- A copy that arrives **without** the quarantine attribute (copied over `scp`, a USB stick or a network share that
  does not set it, or built locally) normally launches without the prompt. The ad-hoc signature is still checked,
  and altering the bundle after signing makes it fail to start.

Install: open the `.dmg`, drag `zreader.app` onto the `Applications` shortcut, eject the image, then open it.
Double-clicking an `.epub` in Finder (or Open With) imports it and opens it in zreader (several books opened at once are
one import); File > Import, drag and drop and `zreader.app/Contents/MacOS/zreader file.epub` work too.
