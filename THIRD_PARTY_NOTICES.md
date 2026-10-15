# Third-party notices

zreader bundles and uses the following third-party software.

## MathJax 3.2.2 (bundled: `third_party/mathjax/`)

* Copyright (c) The MathJax Consortium. Licensed under the **Apache License, Version 2.0**
  (full text in `third_party/mathjax/LICENSE`). https://www.mathjax.org/
* `mml-svg.js` contains the MathJax TeX font data (glyph outlines and metrics as inlined SVG paths), a
  customised derivative of the Computer Modern fonts, distributed by the MathJax project under the
  **SIL Open Font License 1.1** (reserved font names `MathJax_*`).
* Source, version and checksums: `third_party/mathjax/README.md`.
* Used unmodified, offline, only in an isolated script world and only in chapters that contain MathML.

## Qt 6 (linked dynamically, not bundled)

* Qt Core/Gui/Widgets/Sql/Concurrent/WebEngine/WebChannel, under the LGPL v3 (and other Qt licences).
  QtWebEngine includes Chromium and its third-party components (see Qt's documentation).

## libzip (linked dynamically, not bundled)

* BSD-3-Clause. https://libzip.org/
