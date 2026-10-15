# zreader

A native desktop ePub reader and library for macOS and Linux. It renders the
output of [pdf2epub](http://192.168.8.77:3000/stevebj/pdf2epub), and works with
any reflowable ePub.

- **Stack:** C++ / Qt 6, with QtWebEngine for rendering books and SQLite for the library.
- **Local only:** no cloud and no telemetry. The library database lives on your machine.
- **Status:** v1 in progress. The core library (ePub parser, library DB, import, watch-folder scanner) is built and tested; the GUI and reader view need Qt WebEngine.

See [docs/DESIGN.md](docs/DESIGN.md) for the design proposal and v1 scope.

## Building

Needs CMake 3.21+, Qt 6.4+ (Core, Gui, Sql with the SQLite driver, Test) and libzip.
The GUI app is only built when Qt6 WebEngineWidgets is installed; without it the core
library and the tests still build.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

The WebEngine tests (`tst_reader`, `tst_app_window`) run under `xvfb-run` (about 6 minutes in total);
the rest run on the offscreen platform.

## Reading

- Continuous scroll or **paged** reading (View ▸ Paged reading, Ctrl+P; one page or a two-page spread). In paged
  mode: arrows, space / shift-space, PgUp / PgDn, Home / End and the mouse wheel turn pages. In continuous mode
  Left / Right still go to the previous / next chapter. Ctrl+Left / Ctrl+Right and `[` / `]` always do.
- Appearance (View ▸ Appearance…): theme, font family (Serif, Sans-serif, Monospace, then the installed
  proportional fonts), size, line height, margins, publisher styles, paged mode. Remembered between runs.
- Equations: MathML is typeset offline with the bundled MathJax (see `third_party/mathjax/README.md`).

## Install layout (.deb)

`cmake --install` puts `bin/zreader`, `share/zreader/mathjax/` (the bundled MathJax and its LICENSE) and
`share/doc/zreader/THIRD_PARTY_NOTICES.md` under the prefix. In the build tree the MathJax files are copied next to
the binary (`build/app/mathjax/`). A macOS bundle would keep them in `zreader.app/Contents/Resources/mathjax`
(the app already looks there).
