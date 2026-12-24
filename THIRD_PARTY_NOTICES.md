# Third-party notices

zreader's own license is the MIT license in `LICENSE` (Copyright (c) 2026 Stephen B. Johnson); Help > About > License
shows it. The third-party software below is either bundled in this repository or linked/shipped with a build. This
file is also shown in Help > About > Third-party notices.

## Bundled in this repository

### MathJax 3.2.2 (`third_party/mathjax/`)

* Copyright (c) The MathJax Consortium. Licensed under the **Apache License, Version 2.0**
  (full text in `third_party/mathjax/LICENSE`). https://www.mathjax.org/
* `mml-svg.js` contains the MathJax TeX font data (glyph outlines and metrics as inlined SVG paths), a
  customised derivative of the Computer Modern fonts, distributed by the MathJax project under the
  **SIL Open Font License 1.1** (reserved font names `MathJax_*`). Only path data is shipped, no font files.
* Source, version and checksums: `third_party/mathjax/README.md`.
* Used unmodified, offline, only in an isolated script world and only in chapters that contain MathML.

### TweetNaCl 20140427 (`third_party/tweetnacl/`)

* By Daniel J. Bernstein, Wesley Janssen, Tanja Lange, Peter Schwabe and others. **Public domain** (no license
  conditions). https://tweetnacl.cr.yp.to/
* Used unmodified for one thing: checking the Ed25519 (minisign) signature on a release's `SHA256SUMS` in the in-app
  updater (`core/Minisign.cpp`), so the app needs no libsodium. Source and checksums: `third_party/tweetnacl/README.md`.

That is everything that is copied into the repository: there are no bundled font files and no other third-party
source or scripts. The zreader icon (`assets/icons/`) is original to this project.

## Not included: Piper

Read aloud uses [Piper](https://github.com/OHF-Voice/piper1-gpl) (`piper-tts`, **GPL-3.0**) if you have installed it.
zreader neither ships nor links it, nor any voice: it starts your copy as a separate program and talks to it over HTTP on
127.0.0.1. Voices carry their own licences.

## Qt 6 (linked dynamically, not bundled in the repository)

* zreader uses Qt Core, Gui, Widgets, Sql, Network, Concurrent, Pdf, WebChannel, WebEngine (Widgets and Core) and Multimedia (without its FFmpeg plug-in in the macOS bundle). Qt Test is used
  only by the test programs and is not shipped.
* Qt is licensed under the **GNU LGPL v3** (and other licenses, see Qt's own notices). zreader links to Qt
  **dynamically** (shared libraries / frameworks), never statically. The LGPL v3 text:
  https://www.gnu.org/licenses/lgpl-3.0.html
* **Linux (.deb):** Qt comes from the distribution's packages; nothing of Qt is inside the zreader package.
  Source: `apt source qt6-base qt6-webengine` or https://packages.ubuntu.com / https://sources.debian.org
* **macOS (.dmg):** `macdeployqt` copies the Qt frameworks into `zreader.app/Contents/Frameworks`. They are
  unmodified Qt builds from Homebrew or from Qt's official installers, depending on how the .dmg was made. Because
  they are separate dynamic libraries you can replace them with a compatible build (then re-sign the app, for example
  `codesign --force --deep --sign - zreader.app`). Qt source code: https://download.qt.io/official_releases/qt/
  and https://code.qt.io/ (Homebrew: `brew edit qtbase`, which shows the source URL).
* Qt's license information for the modules: https://doc.qt.io/qt-6/licenses-used-in-qt.html

## Qt WebEngine and Chromium

* The reading view is Qt WebEngine, which is built on the **Chromium** browser engine and many third-party
  components. Chromium is mostly BSD-3-Clause licensed; the other components have their own licenses (BSD, MIT, MPL,
  Apache-2.0, LGPL and others). Qt WebEngine itself is LGPL v3 / GPL.
* The full list, with license texts, is in Qt's documentation: https://doc.qt.io/qt-6/qtwebengine-licensing.html
  and in the Chromium credits that ship with the Qt WebEngine package.
* Like Qt it is linked dynamically and is not part of this repository.

## Qt PDF and PDFium (since 0.4.0)

* PDF books are rendered and searched with **Qt PDF** (LGPL v3 / GPL, like the rest of Qt), which is built on
  **PDFium**, the PDF engine from the Chromium project: Copyright 2014 The PDFium Authors (and Foxit Software), licensed
  under the **BSD 3-Clause License** (some files Apache-2.0). PDFium includes third-party code under its own permissive
  licenses (among them FreeType, libjpeg-turbo, OpenJPEG, lcms2, libpng, zlib, libtiff, Abseil and agg).
* Licenses with full texts: https://doc.qt.io/qt-6/qtpdf-index.html#licenses-and-attributions and
  https://pdfium.googlesource.com/pdfium/+/refs/heads/main/LICENSE
* Like the rest of Qt it is linked dynamically: on Linux from the distribution's `libqt6pdf6`, on macOS as
  `QtPdf.framework` in the app bundle. It is not part of this repository.

## libzip (linked dynamically, not bundled in the repository)

* Used to read the ePub (zip) files. **BSD-3-Clause**, copyright Dieter Baron and Thomas Klausner.
  https://libzip.org/
* Linux: the system library (`libzip4t64` on Ubuntu 24.04). macOS: `macdeployqt` copies the dynamic library into the
  app bundle.

## SQLite

* The library database uses SQLite through Qt's `QSQLITE` SQL driver plugin. SQLite is in the **public domain**.
  https://www.sqlite.org/copyright.html
* This repository contains no SQLite code. The SQLite code comes with the Qt driver plugin: the system `libsqlite3`
  on Debian and Ubuntu (`libqt6sql6-sqlite` is a dependency of the .deb), or SQLite compiled into the plugin that is
  copied into the macOS bundle (`Contents/PlugIns/sqldrivers/libqsqlite.dylib`).
