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

- Continuous scroll or **paged** reading (View ▸ Reading Mode ▸ Paged, Ctrl+P; one page or a two-page spread). In paged
  mode: arrows, space / shift-space, PgUp / PgDn, Home / End and the mouse wheel turn pages. In continuous mode
  Left / Right still go to the previous / next chapter. Ctrl+Left / Ctrl+Right and `[` / `]` always do.
- Appearance (View ▸ Appearance…): theme, font family (Serif, Sans-serif, Monospace, then the installed
  proportional fonts), size, line height, margins, publisher styles, paged mode. Remembered between runs.
- Equations: MathML is typeset offline with the bundled MathJax (see `third_party/mathjax/README.md`).

## Menus and preferences

- **File**: Import ePubs… (Ctrl+O), Import Folder… (Ctrl+Shift+O), Add / Open Watch Folders…, Preferences… (Ctrl+,),
  Quit (Ctrl+Q).
- **Library**: Edit Metadata… (Ctrl+E), Reset to Book's Own Metadata…, Rescan Watch Folders Now (Ctrl+R), Rebuild Search
  Index, Remove Missing Books…, Show Library Folder, Library Statistics….
- **View**: Cover Grid / List (Ctrl+1 / Ctrl+2), Sort By, Reading Mode (continuous, paged, two pages), Theme, Zoom
  (Ctrl+= / Ctrl+- / Ctrl+0), Appearance…. **Reader**: the reading actions. **Help**: About, Keyboard Shortcuts…,
  About Qt. There is no "Check for Updates": zreader never touches the network.
- Right-click a book (Open, Show File in Folder, Edit Metadata…, Add to collection, Remove…) or a tag / shelf in the sidebar.
- **Preferences** (File ▸ Preferences…): General (library location, import behaviour, watch-folder interval),
  Reading (the appearance controls) and Shortcuts (every menu action can be re-keyed; conflicts are refused). Changes
  apply at once and are kept in the settings file (`~/.config/sbj-ee/` on Linux). The library location is shown but
  fixed for now (start with `--data-dir` to use another), and books are always copied into the library on import.
- On macOS the menu bar is the native one and About / Preferences / Quit sit in the application menu.

## Editing metadata

Select a book (or several) and use **Library ▸ Edit Metadata…** (Ctrl+E) or right-click ▸ **Edit Metadata…**.

- One book: title, author(s) (separate several with `;`), series and number, language, description, tags (comma
  separated), shelves and cover (**Choose Image…**, or **Use Book's Cover** for the one inside the ePub). Nothing is written
  until OK. Fields that differ from what the book itself says are shown in bold, with the book's own value in a tooltip.
- Several books: **Set author**, **Set series**, **Set language**, **Add tags** and **Remove tags** change only what you
  tick or fill in.
- In the list view, select a title, author or series cell and press F2 (or click it again) to edit it in place. A double
  click still opens the book.
- **Reset to Book's Own Metadata** (the dialog button, the Library menu entry or right-click) puts back the title,
  authors, series, language, description and cover the ePub itself has. Tags and shelves are not part of that and are kept.
- Edits live in the library database only. The ePub copy in the library is never modified, and the book's own values
  are recorded next to the edits (schema version 2, `book_meta_original`) so a reset always works. Search (title, author
  and series), sorting (now including **Series**) and the new **Authors** and **Series** groups in the sidebar all use the
  edited values. Authors are grouped by their exact author string, so a book with two authors forms its own group.
- Series are read from calibre (`calibre:series`, `calibre:series_index`) and EPUB 3 (`belongs-to-collection`) metadata
  on import.

## Install layout (.deb)

`cmake --install` puts `bin/zreader`, `share/zreader/mathjax/` (the bundled MathJax and its LICENSE),
`share/doc/zreader/THIRD_PARTY_NOTICES.md`, the icons (`share/icons/hicolor/<size>x<size>/apps/zreader.png` for
16 to 512 px and `hicolor/scalable/apps/zreader.svg`) and `share/applications/zreader.desktop` under the prefix.
The repo has no CPack/.deb configuration yet; when it does, these install rules are what the package should ship. In the build tree the MathJax files are copied next to
the binary (`build/app/mathjax/`). A macOS bundle would keep them in `zreader.app/Contents/Resources/mathjax`
(the app already looks there).

## Icon

The app icon (page fold with a green Z) lives in `assets/icons/`: `zreader.svg` and `zreader-small.svg` (the
simplified drawing used for 32 px and below), PNGs from 16 to 1024 px, the macOS grid variants
`zreader-macos-1024.png` / `-512.png`, and `zreader.icns`. The icns is built from the macOS variants by
`assets/icons/make_icns.py` (no `iconutil` needed; the smaller sizes are downscaled from the 1024 px variant).
The PNGs 16 to 512 px are also compiled into the app (`app/zreader_icons.qrc`), so the window icon, Help >
About and the taskbar show it from the build tree too. On macOS the CMake build produces a bundle with the icns
(`MACOSX_BUNDLE_ICON_FILE`); on Linux `assets/zreader.desktop` and the hicolor icons are installed as above.
`zreader_icon_shots OUTDIR` (a manual tool, run under xvfb) saves screenshots of the main window, the About box
and the icon at launcher sizes.
