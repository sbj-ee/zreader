# zreader

A native desktop ePub and PDF reader and library for Linux and macOS.

![The Shelf view: books as leather spines on wooden shelves](docs/screenshots/shelf-spines/after-1280x800-light.png)

- **Stack:** C++ / Qt 6 (Widgets, Sql with SQLite and FTS5, WebEngine and WebChannel for the reader page, Test), CMake with
  Ninja, libzip. Offline MathJax 3.2.2 is bundled for MathML.
- **Local only:** no cloud, no telemetry. The library database lives on your machine, and books cannot reach the network.
  The one network use is the optional update check, which asks GitHub for the latest release (see [Updating](#updating)); turn it
  off in Preferences ▸ Updates and zreader contacts nothing.
- **Current version:** **1.2.0** (see [CHANGELOG.md](CHANGELOG.md)). Packages are on the
  [Releases page](https://github.com/sbj-ee/zreader/releases).
- **Status:** the library, reader, Shelf view, page turn, metadata editing, bookmarks / highlights / notes, menus and
  preferences, and the Linux `.deb` and macOS `.dmg` packaging are in. See [Known gaps](#known-gaps).

See [docs/DESIGN.md](docs/DESIGN.md) for the design proposal and v1 scope.

## Features

- **Library** with three views of the same books: **Cover Grid**, **List** and **Shelf** (the "Long Room" wall of
  leather spines) ([Shelf view](#shelf-view)). Sidebar: All Books, Continue Reading, your collections (tags and
  shelves), and Authors and Series groups. Sorting, drag a book onto a collection, right-click menus.
- **Import** of ePub and PDF files: File ▸ Import Books… / Import Folder…, drag and drop, command-line arguments and (macOS)
  opening an `.epub` from Finder. **Watch folders** are scanned for new ePubs. Books are **copied into the library on
  import** and de-duplicated by SHA-256. For ePubs the importer reads the EPUB 3 nav document or the EPUB 2 NCX, the OPF
  metadata (including calibre and EPUB 3 series) and the cover; ePubs that are not reflowable are not a goal.
- **PDF books:** the original pages in a continuous scroll, with zoom, contents, search, text selection and bookmarks. An
  ePub and a PDF of the same book share one place on the shelf.
- **Search:** the library search box (title, author, series; SQLite FTS5), search inside the open book, and a
  bookmarks / highlights / notes window across all books ([Bookmarks, highlights and notes](#bookmarks-highlights-and-notes)).
- **Reader** (QtWebEngine): continuous scroll or **paged** reading (one page or two-page spread), contents, reading
  position remembered per book, appearance controls (theme, font, size, line height, margins, publisher styles) and
  offline MathML. Themes: light, sepia, dark and a "zterminal" palette ([Reading](#reading)).
- **Page turn animation** in paged reading: **Curl** (the default), Slide, Fade or None, at Slow / Normal / Fast, with
  drag-follow and a reduced-motion setting ([Page turn](#page-turn)).
- **Read aloud:** ePubs and PDFs spoken by a local [Piper](https://github.com/OHF-Voice/piper1-gpl) voice, with
  the current sentence marked ([Read aloud](#read-aloud)).
- **Metadata editing** for one book or several, with reset to the book's own metadata ([Editing metadata](#editing-metadata)).
- **Bookmarks, highlights (five colors) and notes**, exportable as Markdown or HTML.
- **Menu bar and Preferences** with every shortcut re-keyable ([Menus and preferences](#menus-and-preferences)).
- **Version and commit** in the window title, `zreader --version` and Help ▸ About, which also shows the MIT license and
  the third-party notices ([Version, commit and Help > About](#version-commit-and-help--about)).
- **Packaging:** Debian/Ubuntu `.deb` (CPack) and macOS `.dmg` (script) ([Install](#install)).

Style rules for the interface: no drop caps and nothing ornate in the reader text. (These are design rules, not
something the code enforces.)

## Install

Download a package from the [Releases page](https://github.com/sbj-ee/zreader/releases), or build one from the repository as
shown below. Once installed, zreader can [update itself](#updating).

To check a download, get `SHA256SUMS` and `SHA256SUMS.minisig` from the same release:

```sh
minisign -Vm SHA256SUMS -P RWRwb3iVbGz/5m5UK9x+0Ny1t9cjMc1coYpXAExDuyMwkoVIb09Ixouz
sha256sum --ignore-missing -c SHA256SUMS
```

### Linux (.deb)

```sh
sudo apt install ./zreader_1.4.3_amd64.deb            # a downloaded package

scripts/package-deb.sh --inspect                      # writes build-pkg/zreader_<version>_<arch>.deb
sudo apt install ./build-pkg/zreader_<version>_<arch>.deb    # needs root; apt pulls in the Qt / WebEngine packages
```

The package targets Ubuntu 24.04 (noble) and derivatives. The library and settings live in your home folder
(`~/.local/share/zreader`, `~/.config/sbj-ee`) and are not touched by install or removal. What the package contains and
how it is built: [Install layout](#install-layout-deb) and [docs/PACKAGING.md](docs/PACKAGING.md).

### macOS (.dmg)

A release may carry only the Linux package; if there is no `.dmg` on the Releases page, build one on a Mac:

```sh
scripts/package-macos.sh --adhoc --qt-prefix <Qt 6 prefix that includes Qt WebEngine>     # local test build -> dist/zreader-<version>-macos-arm64.dmg
scripts/check-macos-bundle.sh <path to zreader.app>                                # static checks, never launches the app
```

Apple Silicon only (macOS 14 or later is the app's minimum). The Qt prefix may be an official Qt install that includes Qt
WebEngine or Homebrew's `qt` plus `qtwebengine` formulae; Qt WebEngine must be the **same Qt version** as Qt itself.
`check-macos-bundle.sh` checks that the WebEngine helper can find the bundled frameworks and that QtCore and
QtWebEngineCore match.

- Starting with 1.4.3, the release `.dmg` and the app inside it are **signed with Apple Developer ID and notarized** by
  Apple. Open the image, drag zreader to Applications, eject the image, and open zreader.
- For a local test build, add `--adhoc` to the packaging command to create an ad-hoc signed `.dmg` without notarization.
  Do not publish that build. Older releases (1.4.2 and earlier) were also ad-hoc signed: if Gatekeeper blocks one of those,
  try to open the app once, then use System Settings ▸ Privacy & Security ▸ **Open Anyway**.
- Maintainer signing and release instructions are in [docs/RELEASING.md](docs/RELEASING.md).
- **Supported macOS versions:** Homebrew's libzip is built for the macOS it is installed on, so a `.dmg` that bundles it may not
  start on an older Mac. Released images use a libzip built for macOS 14 with `scripts/macos-libzip.sh`
  ([docs/PACKAGING.md](docs/PACKAGING.md)).

## Building from source

Needs CMake 3.21+, a C++20 compiler, Ninja, Qt 6.4+ (Core, Gui, Sql with the SQLite driver, Widgets, Test; WebEngine
and WebChannel for the app) and libzip. On Ubuntu 24.04:

```sh
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev qt6-webengine-dev qt6-webchannel-dev \
                 qt6-multimedia-dev libqt6sql6-sqlite libzip-dev xvfb dpkg-dev   # xvfb for the tests, dpkg-dev only for the .deb
```

Without `qt6-multimedia-dev` zreader builds without the read-aloud buttons.

The GUI app is only built when Qt6 WebEngineWidgets is installed; without it the core library and the tests that need
only Core, Gui and Sql still build.

```sh
cmake -S . -B build -G Ninja
cmake --build build
scripts/run.sh                                  # or build/app/zreader; --data-dir DIR keeps a separate library
unset ZREADER_GIT_COMMIT                        # see below
ctest --test-dir build --output-on-failure
```

Useful options: `zreader --data-dir DIR` (or `ZREADER_DATA_DIR`), `--no-scan` (skip watch folders), `--open FILE` (import
and open a book), `--version`. On macOS, build with `-DCMAKE_PREFIX_PATH=<Qt prefix>` or use the packaging script above.

## Testing and contributing

- There are **34 ctest tests** (`ctest --test-dir build -N` lists them). A full run takes about 6 minutes, almost all of it
  `tst_reader` (about 358 s); that test has a generous timeout.
- Most tests run on Qt's `offscreen` platform (`QT_QPA_PLATFORM=offscreen`, set by CTest). The QtWebEngine tests
  (`tst_reader`, `tst_annotations_reader`, `tst_pageturn_reader`, `tst_app_window`, `tst_menus`, `tst_about`,
  `tst_update_app`) need an X
  server because WebEngine's software scene graph crashes under `offscreen`; CMake wraps them in `xvfb-run` when it is
  installed.
- **On macOS** run `QT_QPA_PLATFORM=offscreen ctest ...`; without that variable the WebEngine tests skip themselves. The exception
  is `tst_pageturn_reader`, which compares pictures of the page and needs the real display:
  `QT_QPA_PLATFORM=cocoa ctest --test-dir build -R tst_pageturn_reader` (it opens windows for a few minutes).
- **Unset `ZREADER_GIT_COMMIT` before `ctest`.** The `buildinfo_script` test checks the commit detection and fails when the
  variable is set in the environment.
- **GUI tests and screenshots must run on a sealed virtual display, never on your real desktop session** (a window
  shown on the real session can crash some compositors). Keep `DISPLAY`, `WAYLAND_DISPLAY` and the session bus out of the
  environment and use a private `XDG_RUNTIME_DIR`; never run a bare `xvfb-run` next to your session. The screenshot tools
  (`zreader_shelf_shots`, `zreader_pageturn_shots`, `zreader_about_shots` and friends) are manual tools with the same rule,
  and use a temporary library, never your real one.
- Tests that touch the library use a temporary data directory (`ZREADER_DATA_DIR`) and `ZREADER_NO_DIALOGS=1`.
- Pull requests: **every PR bumps the version** (below) and updates `CHANGELOG.md`.

## Versioning and changelog

zreader uses semantic versioning, and **every pull request bumps the version**: a **patch** bump for a fix or a
documentation-only change, a **minor** bump for a feature. The version lives in one place, `project(zreader VERSION …)` in
`CMakeLists.txt`; the generated version header, the macOS `Info.plist` and the `.deb` all take it from there. A bump also
needs:

1. an entry at the top of [CHANGELOG.md](CHANGELOG.md) (newest first);
2. a matching top entry in `packaging/debian/changelog` (the build refuses to configure the `.deb` otherwise);
3. docs that quote the version (the examples in this README and `docs/PACKAGING.md`) kept in step.

The window title, `zreader --version` and Help ▸ About show the version and commit (see
[below](#version-commit-and-help--about)). Releases are tagged separately.

## Updating

Help ▸ **Check for Updates…** (and a quiet check shortly after start-up, at most once an hour, which says nothing unless
there is a newer release) asks GitHub for the latest release and offers it: release notes, **Install**, **Skip This
Version**, **Later**. An automatic check opens that window once per release; after that an **Update to …** button stays in
the toolbar until you install or skip the release. Install downloads `SHA256SUMS`, `SHA256SUMS.minisig` and the package,
checks the **minisign signature** of `SHA256SUMS` against the release key built into the app (before the package is even
downloaded), checks the package's SHA-256 against it, then installs: on Linux with `pkexec apt install` (the system's
password prompt, no terminal `sudo`; only for the packaged `/usr/bin/zreader`), on macOS by replacing zreader.app itself.
Then it offers a restart. The design is zterminal's updater, which uses the same scheme; screenshots are in
[docs/screenshots/update/](docs/screenshots/update/).

- **Unsigned or unverifiable means no install.** A release without `SHA256SUMS.minisig` shows "Unsigned release" and Install
  is off; so is a build with no signing key. The verified package is never run, only handed to `apt` (Linux) or unpacked (macOS).
- **On macOS** the app in the verified `.dmg` is checked (the right app and version, an intact code signature), copied next to the
  installed one and swapped in as zreader quits: at once with **Restart Now**, or whenever you next quit. If zreader can't
  replace itself (it runs from the disk image, or you may not write to its folder), it opens the `.dmg` for you to drag
  zreader.app to Applications. Versions before 1.1.0 always do that.
- **Source:** `github.com/sbj-ee/zreader`. If you run your own Gitea mirror (a repository at `sbj-ee/zreader` on your server),
  set its address in Preferences ▸ Updates, with a read-only access token if it is private. The token is stored in the
  settings file (readable only by you) and sent only to that mirror, never to GitHub, and over plain http only to an
  address on your own network.
- **Signing:** how releases are signed is in [docs/RELEASING.md](docs/RELEASING.md).

## Known gaps

- There is no CI yet: releases are tagged, built and signed by hand ([docs/RELEASING.md](docs/RELEASING.md)).
- **The Mac app is tested on one Mac** (Apple Silicon, macOS 27). Its libraries are built for macOS 14 and later, but it has not
  been run on those older versions.
- **Importer:** obfuscated fonts (`META-INF/encryption.xml`) are not decoded; there is no
  total-size cap beyond 512 MB per entry (see [docs/DESIGN.md](docs/DESIGN.md)).
- **Shelf view:** reduced motion is not wired to the Shelf hover pull-out; the bay plates from the design are not built.
- Annotation text is searchable in the all-books window only; a highlight spans one range within one chapter.
- The library location is read-only in Preferences (use `--data-dir`); copy-on-import is always on; authors are grouped by
  their exact author string.
- No Windows build.

## License

zreader is released under the **MIT License**: see [LICENSE](LICENSE) (Copyright (c) 2026 Stephen B. Johnson). Bundled and
linked third-party software (MathJax, Qt, Qt WebEngine / Chromium, libzip, SQLite) and its licenses are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which Help ▸ About also shows.

## Reading

- Continuous scroll or **paged** reading (View ▸ Reading Mode ▸ Paged, Ctrl+P; one page or a two-page spread). In paged
  mode: arrows, space / shift-space, PgUp / PgDn, Home / End and the mouse wheel turn pages. In continuous mode
  Left / Right still go to the previous / next chapter. Ctrl+Left / Ctrl+Right and `[` / `]` always do.
- Appearance (View ▸ Appearance…): theme, font family (Serif, Sans-serif, Monospace, then the installed
  proportional fonts), size, line height, margins, publisher styles, paged mode. Remembered between runs.
- Equations: MathML is typeset offline with the bundled MathJax (see `third_party/mathjax/README.md`).

## Menus and preferences

- **File**: Import Books… (Ctrl+O), Import Folder… (Ctrl+Shift+O), Add / Open Watch Folders…, Preferences… (Ctrl+,),
  Quit (Ctrl+Q).
- **Library**: Edit Metadata… (Ctrl+E), Reset to Book's Own Metadata…, Rescan Watch Folders Now (Ctrl+R), Rebuild Search
  Index, Remove Missing Books…, Show Library Folder, Library Statistics….
- **View**: Cover Grid / List / Shelf (Ctrl+1 / Ctrl+2 / Ctrl+3), Sort By, Reading Mode (continuous, paged, two pages), Theme, Zoom
  (Ctrl+= / Ctrl+- / Ctrl+0), Appearance…. **Reader**: the reading actions. **Help**: About, Keyboard Shortcuts…,
  Check for Updates… ([Updating](#updating)), About Qt.
- Right-click a book (Open, Show File in Folder, Edit Metadata…, Add to collection, Remove…) or a tag / shelf in the sidebar.
- **Preferences** (File ▸ Preferences…): General (library location, import behavior, watch-folder interval),
  Reading (the appearance controls), Shortcuts (every menu action can be re-keyed; conflicts are refused) and Updates
  (check at startup, and an optional mirror). Changes
  apply at once and are kept in the settings file (`~/.config/sbj-ee/` on Linux). The library location is shown but
  fixed for now (start with `--data-dir` to use another), and books are always copied into the library on import.
- On macOS the menu bar is the native one and About / Preferences / Quit sit in the application menu.

## Shelf view

View ▸ **Shelf** (Ctrl+3, or the toolbar button) shows the library as a wall of dark mahogany bays, in the "Long Room"
style, next to the cover grid and the list. The choice is remembered.

- **The wall.** Bays 480–560 px wide (two to four across, by window width, sharing 28 px uprights), each with 4–6
  shelves of 240–280 px (half the window's height, never shorter than 240), so the books stand tall; the wall is
  taller than the window and scrolls. A gold row letter on each bay's left upright marks every
  shelf, **a** at the top and going down (a–n, then aa, ab…); **click a letter to jump to that shelf**.
- **Spines.** Tightly packed (0–1 px apart), 20–52 px wide by length (20 + pages / 18; a page is 300 words) and up
  to 256 px tall (twice the 0.2.0 height), in five height steps (78–100 % of the shelf opening, the same for a given
  book every time), at most one leaning book on a shelf with room. Color is one of ten leather
  tones chosen from the book's id (never three of one color in a row); wear is seeded from the id too: rubbed ends,
  2–4 raised bands, grain, a rubbed patch on about one book in three. Thin gold bands, a gold small-caps title running
  down the spine (and the author under it on a wide spine), a dark label panel behind it on about 40 % of books, and a
  series number at the top.
- **Progress.** A 3 px gold bar at the foot (none for a book you have not started, a track and a fill while you read it,
  a full bar plus a 4 px gold band at the top once finished).
- **Light.** A warm amber light falls on each bay from above, with a soft vignette at the edges of the view.
- **Hover** pulls a book 8 px toward you (slightly larger, brighter) and shows a card with its title, author and
  percent read. Click, Ctrl/Shift-click, double-click or Enter (open), arrow keys / Home / End / PgUp / PgDn, drag to a
  collection and the right-click menu work exactly as in the other two views.
- **Props.** View ▸ **Shelf Props** (on by default) lets a dark bronze statue of Atlas, kneeling with the globe on his
  shoulders, stand at the far left of the bottom shelf: on a wall of three or more bays, and on an empty library
  ("No books yet"). At most one, never over a book, and none in zterminal.
- The wall and spines follow the theme: light (daylit mahogany), sepia, dark; zterminal gets flat dark slabs with
  green outlines, monospace titles, and no wood, leather, gold, amber or props (green is zterminal's alone). Every
  color and size is in one place, `gui/StyleTokens.cpp`.
- It stays quick with thousands of books: only the visible shelves are painted, from a bounded cache of spine pixmaps
  (5,000 books: first screen about 30 ms, scrolling about 8 ms a frame). Lengths come from a word count taken at
  import; books imported earlier are measured once in the background the first time the Shelf is shown.
- Screenshots: `zreader_shelf_shots OUTDIR [--real FILE]...` (a manual tool, run under a headless display; temporary
  library only).

## Page turn

In paged reading (View ▸ Reading Mode ▸ Paged, Ctrl+P) a page turn is animated. The style and speed are in
Preferences ▸ Reading (and View ▸ Reading Mode ▸ Page Turn): **Curl** (the default), **Slide**, **Fade** or **None**,
at Slow, Normal or Fast.

- **Curl**: the page lifts from its lower outer corner along a diagonal fold; its back shows the page text ghosted
  and mirrored; a lit crest and a shaded band run along the fold, a shadow falls on the page beneath, thin page-stack
  lines show on the outer edges and, with two pages on screen, a soft shadow lies in the gutter. 450 ms,
  `cubic-bezier(.45, .05, .25, 1)`. The text is never scaled or blurred.
- **Ways to turn**: the arrow keys, Page Up/Down and Space (Shift+Space goes back), the mouse wheel, the mouse's back
  and forward buttons, View ▸ Reading Mode ▸ Next / Previous Page, a click in the outer 12 % of the page on either side,
  or a **drag** from there: the page follows the pointer; let go past 35 % and it completes, otherwise it snaps back in
  200 ms. A second turn during one finishes it at once.
- **Chapter edges**: the last page of a chapter turns into the next chapter, and the first page back into the
  previous one (on its last page), with the same style, speed and reduced-motion rules. The page you leave is
  pictured at once; the new chapter loads (and MathJax settles, if it has math); then the turn plays onto its first
  (or last) page. A slow load never costs you input: after 2.5 s the picture is dropped and the chapter simply
  arrives, and keys pressed while it loads (up to four) are applied once it is there. At the very first or last page
  of the book nothing animates. Position, bookmarks, highlights and sub/superscripts are exactly as without the turn.
- **Reduced motion** (Preferences ▸ Reading, or `ZREADER_REDUCE_MOTION=1`) replaces every style with a 150 ms
  cross-fade: no curl, no slide.
- Each theme has its own paper, curl-back and shadow colors, all in `PageTurnTokens` (`gui/StyleTokens.cpp`).
- Screenshots and the curl GIF: `zreader_pageturn_shots OUTDIR [--real FILE]` (a manual tool, run only on a virtual
  display; temporary library only).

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

## Bookmarks, highlights and notes

- **Bookmarks:** **Reader ▸ Add bookmark** (Ctrl+D) bookmarks the current spot; the same entry reads **Remove bookmark**
  where one is already within a few hundred characters, so Ctrl+D toggles. The **Bookmarks** tab (Ctrl+B) lists them in
  reading order with chapter, date, snippet and note. Click to jump; right-click to rename, add a note or delete.
- **Highlights:** select text, then Ctrl+H (the color last used), **Reader ▸ Highlight as ▸** a color (yellow, green,
  blue, pink, orange), or right-click ▸ **Highlight as**. **Add note to selection…** (Ctrl+Shift+N) asks for a note and a
  color. Right-click a highlight to edit its note, change its color or remove it. Highlights with a note are dotted
  underneath and show the note as a tooltip. The **Highlights** tab (Ctrl+Shift+H) lists them per book with a filter; click
  to jump.
- **All books:** **Library ▸ Bookmarks and Notes…** (Ctrl+Shift+B, or **All Books…** in either tab) lists the bookmarks
  and the highlights and notes of every book, filtered by text, note or book title, opens the book at that place, and
  exports one book.
- **In a PDF:** select text, then **Highlight** (Ctrl+H; the arrow beside it picks the color) or **Add note**
  (Ctrl+Shift+N), or right-click the selection. Right-click a highlight to edit its note, change its color or remove it.
  The **Highlights** tab (Ctrl+Shift+H) lists them with a filter and **Export…**; a PDF highlight is listed by page. They
  are kept in the library database, anchored by page and text quote; **the PDF file is not changed**, so other PDF
  programs do not see them. Only text can be highlighted: not a figure, and nothing on a scanned page without a text
  layer. In a book that has both an ePub and a PDF, each keeps its own highlights (the export has both).
- **Export:** **Reader ▸ Export annotations…** (or **Export…** in the Highlights tab) writes Markdown (or HTML for a `.html`
  name): title, author, then each chapter with its quotes, notes and colors in reading order, and the bookmarks.
- **How a highlight is anchored:** by chapter, a text quote (up to 40 characters before and after) and the same UTF-16
  character offsets the reading position uses, never by pixels, so it survives font, size, theme, margin and paged or
  continuous changes. The page is wrapped in `<mark>` elements, which add no text, so offsets do not change. If the
  stored offsets no longer fit the chapter text the passage is found again by its quote (the occurrence with the
  matching surroundings, nearest to the old place) and the corrected range is saved; a passage that is gone stays in
  the list marked as no longer in the text.
- **Math:** equations are never wrapped. A selection inside an equation is refused (with a message); a selection that runs
  across one highlights the text around it, and the equation's own text stays in the quote and offsets. Sub- and
  superscripts are ordinary text and highlight normally.
- Stored in the library database (schema version 3: `annotations`, `annotation_fts`, and a `note` on bookmarks); notes and
  quoted text are searchable in the all-books window.

## Read aloud

**Read aloud** on the toolbar (Ctrl+Shift+S) reads an ePub or PDF from the selection, or from the top of the page.
The sentence being spoken is marked, the page follows it, and reading carries on into the next chapter or page.
Ctrl+Shift+X stops; Ctrl+Shift+Left / Right skip a sentence; Ctrl+Shift+Up / Down change the speed. In ePubs the same
actions are under **Reader ▸ Read aloud**; in PDFs they are in the arrow beside the button.

The voice comes from [Piper](https://github.com/OHF-Voice/piper1-gpl) (GPL-3.0), which zreader does **not** include: it
runs it as a separate program, bound to 127.0.0.1, so no book text leaves the computer. Install it and a voice once
(**Preferences ▸ Read Aloud** shows the same commands):

```sh
python3 -m venv ~/.local/share/zreader-tts/venv          # Debian/Ubuntu: needs the python3-venv package
~/.local/share/zreader-tts/venv/bin/pip install "piper-tts[http]"
mkdir -p ~/.local/share/zreader-tts/voices
~/.local/share/zreader-tts/venv/bin/python -m piper.download_voices \
    --download-dir ~/.local/share/zreader-tts/voices en_US-ryan-high
```

If pip finds no suitable `onnxruntime`, your Python is newer than Piper supports (Homebrew's `python3` can be): make the
environment with an older one, for example `python3.14 -m venv …`.

Voices are licensed one by one ([voice list](https://huggingface.co/rhasspy/piper-voices); `en_US-ryan` is CC BY-NC-SA,
non-commercial). To keep Piper or the voice elsewhere, set the paths in Preferences. A high-quality voice uses about
300 MB of memory while zreader is open and has read something.

- **Equations** are read as the word "equation". An ePub marks them; in a PDF zreader guesses from symbols and layout,
  and can miss some or take a line of symbols for one. Short math inside a sentence is read as written.
- **PDFs:** running headers and page numbers are left out (judged by where they sit and whether they repeat). A sentence
  that crosses a page break is read in two parts. Footnotes are read where they sit on the page, and two-column pages
  and tables have not been tried. Scanned pages have no text to read.
- On macOS the keys use Command instead of Ctrl.

## Install layout (.deb)

`cmake --install` puts `bin/zreader`, `share/zreader/mathjax/` (the bundled MathJax and its LICENSE),
`share/doc/zreader/THIRD_PARTY_NOTICES.md`, the icons (`share/icons/hicolor/<size>x<size>/apps/zreader.png` for
16 to 512 px and `hicolor/scalable/apps/zreader.svg`) and `share/applications/zreader.desktop` under the prefix.
The .deb (`scripts/package-deb.sh`) ships these plus Debian's doc files. In the build tree the MathJax files are copied next to
the binary (`build/app/mathjax/`). A macOS bundle keeps them in `zreader.app/Contents/Resources/mathjax`.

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

## Version, commit and Help > About

The main window title shows the version and the short git commit the build was made from, for example
`zreader 1.1.0 (abc1234)` (`abc1234-dirty` when tracked files had uncommitted changes, `tarball` when no commit is
known); while a book is open it is `<book> — zreader 1.1.0 (abc1234)`. `zreader --version` and Help > About show the
same `1.1.0 (abc1234)`. The commit is baked in by `cmake/GenerateBuildInfo.cmake`, which runs on **every** build and
rewrites `generated/zreader_build_info.hpp` only when the value changed, so incremental builds never show a stale
commit. Where the commit comes from, first match wins:

1. `-DZREADER_GIT_COMMIT=<sha>` or the environment variable `ZREADER_GIT_COMMIT` (7 to 40 hex digits, optionally with
   `-dirty`, or `tarball`). For a tarball build on the Mac:
   `ZREADER_GIT_COMMIT=abc1234 scripts/package-macos.sh --qt-prefix <Qt>` (the script needs no change; CMake reads the
   variable).
2. git, when the source directory is itself a clone or worktree: `git rev-parse --short=7 HEAD`, plus `-dirty`.
3. `core/git_archive_commit.txt`, which `git archive` fills in (`.gitattributes` `export-subst`), so
   `git archive --format=tar.gz -o zreader.tar.gz HEAD` already carries its commit.
4. `tarball`.

Help > About (`app/AboutDialog.cpp`) shows the name, version and commit, copyright, the repository, and two scrollable tabs: **License** and **Third-party notices**. Both are compiled in from
`LICENSE` (MIT) and
`THIRD_PARTY_NOTICES.md`. Tests: `tst_buildinfo`, `buildinfo_script`, `tst_about`; screenshots:
`zreader_about_shots OUTDIR [theme ...]` (run under `xvfb-run`).
