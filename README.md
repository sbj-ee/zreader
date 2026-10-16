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
- **View**: Cover Grid / List / Shelf (Ctrl+1 / Ctrl+2 / Ctrl+3), Sort By, Reading Mode (continuous, paged, two pages), Theme, Zoom
  (Ctrl+= / Ctrl+- / Ctrl+0), Appearance…. **Reader**: the reading actions. **Help**: About, Keyboard Shortcuts…,
  About Qt. There is no "Check for Updates": zreader never touches the network.
- Right-click a book (Open, Show File in Folder, Edit Metadata…, Add to collection, Remove…) or a tag / shelf in the sidebar.
- **Preferences** (File ▸ Preferences…): General (library location, import behaviour, watch-folder interval),
  Reading (the appearance controls) and Shortcuts (every menu action can be re-keyed; conflicts are refused). Changes
  apply at once and are kept in the settings file (`~/.config/sbj-ee/` on Linux). The library location is shown but
  fixed for now (start with `--data-dir` to use another), and books are always copied into the library on import.
- On macOS the menu bar is the native one and About / Preferences / Quit sit in the application menu.

## Shelf view

View ▸ **Shelf** (Ctrl+3, or the toolbar button) shows the library as a wall of dark mahogany bays, in the "Long Room"
style, next to the cover grid and the list. The choice is remembered.

- **The wall.** Bays 480–560 px wide (two to four across, by window width, sharing 28 px uprights), each with 4–6
  shelves of 120–150 px that share the window's height. A gold row letter on each bay's left upright marks every
  shelf, **a** at the bottom of a stack and going up (a–n, then aa, ab…); **click a letter to jump to that shelf**.
- **Spines.** Tightly packed (0–1 px apart), 14–38 px wide by length (14 + pages / 25; a page is 300 words), in five
  height steps (70–100 % of the shelf), at most one leaning book on a shelf with room. Colour is one of ten leather
  tones chosen from the book's id (never three of one colour in a row); wear is seeded from the id too: rubbed ends,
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
  colour and size is in one place, `gui/StyleTokens.cpp`.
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
- Each theme has its own paper, curl-back and shadow colours, all in `PageTurnTokens` (`gui/StyleTokens.cpp`).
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
- **Highlights:** select text, then Ctrl+H (the colour last used), **Reader ▸ Highlight as ▸** a colour (yellow, green,
  blue, pink, orange), or right-click ▸ **Highlight as**. **Add note to selection…** (Ctrl+Shift+N) asks for a note and a
  colour. Right-click a highlight to edit its note, change its colour or remove it. Highlights with a note are dotted
  underneath and show the note as a tooltip. The **Highlights** tab (Ctrl+Shift+H) lists them per book with a filter; click
  to jump.
- **All books:** **Library ▸ Bookmarks and Notes…** (Ctrl+Shift+B, or **All Books…** in either tab) lists the bookmarks
  and the highlights and notes of every book, filtered by text, note or book title, opens the book at that place, and
  exports one book.
- **Export:** **Reader ▸ Export annotations…** (or **Export…** in the Highlights tab) writes Markdown (or HTML for a `.html`
  name): title, author, then each chapter with its quotes, notes and colours in reading order, and the bookmarks.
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

## Packaging

- **Linux (.deb):** `scripts/package-deb.sh --inspect` (CPack; writes `build-pkg/zreader_<version>_<arch>.deb`).
  Install with `sudo apt install ./zreader_<version>_<arch>.deb`.
- **macOS (.dmg):** `scripts/package-macos.sh --qt-prefix <Qt 6 prefix with WebEngine>` (macdeployqt, ad-hoc signed,
  not notarized). Open the dmg, drag zreader to Applications; the first launch needs System Settings > Privacy &
  Security > Open Anyway (or `xattr -dr com.apple.quarantine /Applications/zreader.app`).

Details, dependencies, the Qt WebEngine situation on the Mac and the Gatekeeper behaviour are in
[docs/PACKAGING.md](docs/PACKAGING.md).

## Version, commit and Help > About

The main window title shows the version and the short git commit the build was made from, for example
`zreader 0.1.0 (abc1234)` (`abc1234-dirty` when tracked files had uncommitted changes, `tarball` when no commit is
known); while a book is open it is `<book> — zreader 0.1.0 (abc1234)`. `zreader --version` and Help > About show the
same `0.1.0 (abc1234)`. The commit is baked in by `cmake/GenerateBuildInfo.cmake`, which runs on **every** build and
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

Help > About (`app/AboutDialog.cpp`) shows the name, version and commit, copyright, the repository (a private Gitea on
the home LAN), and two scrollable tabs: **License** and **Third-party notices**. Both are compiled in from
`LICENSE` (MIT) and
`THIRD_PARTY_NOTICES.md`. Tests: `tst_buildinfo`, `buildinfo_script`, `tst_about`; screenshots:
`zreader_about_shots OUTDIR [theme ...]` (run under `~/bin/zr-headless`).
