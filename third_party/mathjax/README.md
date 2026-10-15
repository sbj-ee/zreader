# MathJax (bundled, offline)

zreader typesets MathML in ePubs with MathJax so that equations render properly in
QtWebEngine 6.4 (Chromium 102, which has no native MathML layout).

| | |
|---|---|
| Project | MathJax, https://www.mathjax.org/ (https://github.com/mathjax/MathJax) |
| Version | 3.2.2 |
| Component | `es5/mml-svg.js` (MathML input, SVG output; self-contained, glyphs are inlined SVG paths, no web fonts, no other files are fetched at run time) |
| Source | https://registry.npmjs.org/mathjax/-/mathjax-3.2.2.tgz (the official npm package of the MathJax release) |
| Tarball sha1 | `c754d7b46a679d7f3fa03543d6b8bf124ddf9f6b` (matches the registry `dist.shasum`) |
| Tarball sha512 (SRI) | `sha512-Bt+SSVU8eBG27zChVewOicYs7Xsdt40qm4+UpHyX7k0/O9NliPc+x77k1/FEsPsjKPZGJvtRZM1vO+geW0OhGw==` (matches the registry `dist.integrity`) |
| Tarball sha256 | `1b9c0a1c44df864e915690558e72adb9cc5203360daefd385084ced3b6c64c09` |
| `mml-svg.js` sha256 | `f6db1c8582ca54695c5f2c8d9f0f99d33102c2f20b1c80a49ab1ac605e030cdc` |
| `LICENSE` | the MathJax package license, Apache License 2.0 (unmodified) |

## Licenses

* MathJax code and the bundled data: **Apache License 2.0** (see `LICENSE`).
* The glyph outlines and metrics inside `mml-svg.js` are the MathJax TeX font data, a customised
  derivative of the Computer Modern fonts (AMS/Bluesky), distributed by the MathJax project under the
  **SIL Open Font License 1.1** (reserved font names `MathJax_*`; confirmed by MathJax's maintainer on the
  mathjax-users list). Only inlined path data is shipped, no font files.
* No other third-party code is included in `mml-svg.js` that needs separate attribution beyond what MathJax
  itself lists in its repository.

The file is used unmodified. To update: download the new npm tarball, verify the checksums above against
the registry, copy `package/es5/mml-svg.js` and `package/LICENSE`, and update this table.

zreader runs it only inside its own isolated JavaScript world, with the network blocked, and only in
chapters that contain `<math>`. See `docs/DESIGN.md`.
