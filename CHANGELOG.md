# Changelog

All notable changes to zreader. Newest first. Versions follow `CMakeLists.txt` (semantic versioning).

Every pull request bumps the version (patch for a fix or a documentation-only change, minor for a feature) and adds an
entry here and in `packaging/debian/changelog`. Releases are on GitHub (`docs/RELEASING.md`). Versions before
1.0.0 were private builds.

## 1.4.3 - 2026-12-31

### Changed
- **macOS releases are signed with Apple Developer ID and notarized.** The arm64 app and its DMG are signed with the
  hardened runtime, notarized and stapled by default. Only QtWebEngineProcess.app is signed with com.apple.security.cs.allow-jit, which Qt WebEngine needs under the hardened runtime. Ad-hoc signing for local test builds now requires `--adhoc`.

## 1.4.2 - 2026-12-31

### Fixed
- **Paged view shifted the final page right with no right margin** (and could report the wrong page number or snap back
  on odd-column two-page spreads). CSS multi-column overflow columns do not include `body`'s trailing right padding in
  `scrollWidth`, clamping `scrollTo` short on the last page. Paged mode now extends the scrollable width to an exact
  multiple of the viewport stride and resets `html`/`body` box metrics against book stylesheets.

## 1.4.1 - 2026-12-24

### Fixed
- **Opening a PDF crashed zreader** on macOS (1.4.0) and on Linux desktops with a global menu bar, such as a GNOME AppMenu
  extension (1.3.1 and 1.4.0).

## 1.4.0 - 2026-12-24

### Added
- **Read aloud on macOS**, as on Linux: install [Piper](https://github.com/OHF-Voice/piper1-gpl) and a voice as
  Preferences > Read Aloud describes.

## 1.3.1 - 2026-12-24

### Fixed
- **Reader > Read aloud was greyed out with a PDF open.** The menu now has the actions of whichever reader is on screen.

## 1.3.0 - 2026-12-24

### Added
- **Read aloud** in the ePub and PDF readers (Linux), with a natural voice from [Piper](https://github.com/OHF-Voice/piper1-gpl),
  which you install yourself and zreader runs on your own computer (127.0.0.1 only). The sentence being spoken is marked
  and the page follows it, into the next chapter or page. Pause, skip by sentence, change the speed; start at a selection.
- **Equations are read as "equation"** (marked in ePubs; guessed in PDFs). PDF running headers and page numbers are left out.
- **Preferences > Read Aloud:** where Piper and the voice are, the speed, and how to install them.

## 1.2.0 - 2026-12-23

### Added
- **Highlights and notes in PDFs.** Select text and press Ctrl+H (five colours), or Ctrl+Shift+N to add a note;
  right-click a highlight to edit, recolour or remove it. A Highlights tab lists them with a filter and export, and they
  appear in Bookmarks and Notes (all books) as "Page N". They are stored in the library database (the `annotations`
  table, no schema change); the PDF file is never written. Text only: no area highlights yet.
- A book's export now includes its PDF bookmarks and highlights.

### Fixed
- **The PDF reader's keyboard shortcuts work from the page.** Ctrl+D, Ctrl+T, Ctrl+2, Ctrl+0, zoom and Copy only
  worked while the toolbar had the focus.
- **Closing the window with a PDF open could crash** when the PDF was scrolled.

## 1.1.0 - 2026-12-23

### Added
- **An "Update to …" button** in the library and reader toolbars while a newer release is available. It stays until you install or
  skip the release, also after a restart, and becomes "Restart to update" once the update only needs a restart.
- **macOS: zreader updates itself.** Install replaces zreader.app with the one from the verified `.dmg` as zreader quits, and
  Restart Now opens the new version. The installed app is exchanged in one step, and stays as it was if anything is wrong. When
  zreader can't replace itself it opens the `.dmg`, as before. The update to 1.1.0 itself is still a drag to Applications.

### Changed
- The automatic update check runs at start-up at most once an hour (it was once a day), and opens the update window only once per
  release: after "Later" there is just the button.

## 1.0.1 - 2026-12-23

### Added
- **A macOS package.** The release has a `.dmg` for Apple Silicon, macOS 14 and later (tested on macOS 27).
- `scripts/macos-libzip.sh` builds a libzip that runs on macOS 14, and `package-macos.sh` warns when a bundled library needs a
  newer macOS than the app does.

### Fixed
- **macOS: Return opens the selected item.** Qt on macOS does not treat Return as "open", so it did nothing in the library's
  views, or in the reader's contents, bookmarks, highlights and search results. It now works as on Linux.
- **macOS: books in older text encodings are read correctly.** Text extracted from chapters in Windows-1252 and other
  non-Unicode encodings lost its curly quotes and accented letters, for example in search. Books imported before
  this version keep the text that was stored then.
- **A dragged page turn can no longer get stuck.** If the mouse button's release was missed during the drag, the turning page
  stayed on the screen. It now finishes or goes back, as after a normal release.

## 1.0.0 - 2026-12-23

First public release: https://github.com/sbj-ee/zreader

### Changed
- **Updates come from GitHub.** Help ▸ Check for Updates… and the daily check ask `github.com/sbj-ee/zreader`, and the About
  box links there. A self-hosted Gitea mirror can still be set in Preferences ▸ Updates.
- Installs of 0.4.3 and older look at the previous update server and will not find this release by themselves: install
  1.0.0 by hand once.
- Documentation brought up to date for a public repository.

### Security
- Release files are downloaded only from this repository's release path, and a download may be redirected only to
  GitHub's release-asset hosts (for a mirror, only within the mirror). The minisign signature and SHA-256 checks are
  unchanged.
- An access token saved for a mirror is never sent to GitHub.

## 0.4.3 - 2026-10-29

### Changed
- **The PDF reader's Library button says "Library".** The button at the left of the PDF toolbar showed only a faint
  arrow, so the way back to the shelf was easy to miss. It now shows "Library" beside the arrow, like the ePub reader's
  button, with the tooltip "Back to the library (Esc)". Esc and Alt+Left both go back; with text selected, the first Esc
  still clears the selection.

## 0.4.1 - 2026-10-27

### Fixed
- **Contents keeps the section you clicked.** Clicking a section (say 10.5) in an ePub's Contents moved the highlight
  back to its chapter once the page loaded, so a second click was needed. The highlight now goes to the deepest entry
  that matches the document *and* its `#fragment`, and the entry you clicked stays selected while it still matches
  (`core/TocMatch`).
- **PDF Contents follows the page.** The PDF reader's Contents now highlights the deepest outline entry reached (by
  page and position on the page), keeping a clicked entry until you read past a later one. Clicking an entry goes to
  its place on the page, not just the top of the page.
- **Figure links show the figure.** A link to a figure (a List of Figures, a cross-reference, Contents) landed on a
  page without the figure, notably in paged mode, and a re-layout could move it away again. A `#fragment` link now
  shows its target; for a figure the image itself (a `<figure>`, or pandoc-style markup with the id on an empty `<a>`
  in the caption paragraph and the image in the next one, as in the EE Book). The target is re-resolved after
  re-pagination (settings, window size, MathJax, late images) until you turn, scroll or click.

## 0.4.0 - 2026-10-26

### Added
- **PDF books.** File ▸ Import Books… (and Import Folder…, and opening a file) now take `.pdf` as well as `.epub`. A PDF
  is copied into the library like an ePub, with its title and author from the PDF's metadata (else the file name), a
  cover from page 1, its page count, and its text in the full-text search index. Password-protected or broken PDFs
  are refused with a message. Rendering is Qt PDF (PDFium), linked dynamically like the rest of Qt.
- **The PDF reader.** The original pages in a continuous scroll; zoom (toolbar, Ctrl +/−, Ctrl+wheel), Fit width
  (Ctrl+2) and Fit page (Ctrl+0); Contents from the PDF's outline (Ctrl+T); search in the PDF (Ctrl+F) with the hits
  listed and drawn on the page; text selection and Copy; bookmarks per page (Ctrl+D), also listed in All Annotations;
  "Page N of M · x%" in the status bar; the page, place on the page, and zoom are kept per book.
- **Themes never recolour a page.** Paper (Light), Sepia and Night (Dark) change only what is around the pages
  (`PdfTokens` in `gui/StyleTokens`); a PDF page is always shown as the file draws it.
- **One book, two formats.** Importing a PDF and an ePub of the same book (same title, and the same author or one has
  none) makes one book on the shelf with both files; opening it asks which to read (the format read last is the
  default). Each format keeps its own reading position. The shelf and the grid mark PDFs ("PDF" in the spine's foot,
  "EPUB" over "PDF" on a linked book; a "PDF" / "ePub + PDF" pill on the cover).

### Changed
- **Library schema 5** (runs once, on first start): `books.format` and `books.page_count`; new `book_formats` (every
  file of a book) and `pdf_state` (PDF reading positions). Existing rows are kept; each ePub gets its `book_formats` row.
- File ▸ Import ePubs… is now Import Books….
- Watch folders still import only `.epub` files (so a watched folder full of PDFs is not pulled in wholesale);
  import PDFs with Import Books… or Import Folder….

### Tests
- `tst_pdf` (new): PdfBook (metadata, outline, text, render on white, password/broken refusal), PDF import, duplicates,
  search, linking in either order, positions, bookmarks, removal, index rebuild, and schema 5 on a copy of a real
  0.3.2 library (`ZREADER_TEST_LIBRARY_COPY`; skipped when unset). Fixture: `tests/data/pdf/outline.pdf` (+ `.tex`).
- `tst_pdf_reader` (new): fit, zoom, contents, search hits painted, selection and copy, bookmarks, position restore,
  and that every theme leaves the page white and changes only the surround.
- `tst_schema`: upgrade from schema 4 keeps every row and adds the formats and PDF state. `tst_menus`: Import Books….
- `zreader_pdf_shots`: screenshots of the shelf, grid and reader (manual tool, run under `xvfb-run`).

## 0.3.2 - 2026-10-25

### Changed
- **Updates come from the public `zreader-releases` repository** (same default server, on the local network). Its releases can be read without a login, so no access token is needed; a token set in
  Preferences ▸ Updates is still sent (same server only) if present. Release pages are trusted only under
  `/zreader-releases/releases/`. The About box links to the new repository.

### Tests
- `tst_update`: the update repository and the default `releases/latest` URL; a release page on the old private
  `zreader` is not trusted. Test fixtures and the mock Gitea use the new path.

## 0.3.1 - 2026-10-25

### Added
- **Release signing key built in.** `core/UpdateSigningKey.cpp` now carries the zreader release public key (minisign key ID
  `E6FF6C6C95786F70`), so in-app updates can verify a release's `SHA256SUMS.minisig` and install it. Builds before 0.3.1
  have no key and can't install updates; install 0.3.1 by hand once, and later releases update in place.
  Preferences ▸ Updates shows "Release signing key built in: E6FF6C6C95786F70".

### Tests
- `tst_update`: the built-in key parses and has the expected key ID; a build with no key still refuses to install
  (tests now force that state with `setUpdateSigningPublicKeyForTests(QString())` and restore the built-in key with
  `resetUpdateSigningPublicKeyForTests()`).

## 0.3.0 - 2026-10-18

### Changed
- **Shelf view: books stand at least twice as tall.** Spines were about 90 px on a shelf about 100 px high, so the books
  looked tiny; the tallest is now **256 px** in a shelf row of 280 (0.2.0: 126 px in 150), and the shortest **200 px**
  (0.2.0: 78). Every book is at least twice its old height at every window size (tested against 0.2.0's arithmetic for
  window heights from 0 to 3000 px).
  - **Heights.** The five steps are now 78 %–100 % of the opening above the board (0.2.0: 62 %–100 %), so books fill most of
    the shelf and differ only a little; a book's step still comes from a hash of its id, so it never changes between runs,
    themes or neighbours.
  - **Widths.** 20 + pages / 18, clamped to 20–52 px (0.2.0: 14 + pages / 25, 14–38), so a taller book is also thicker
    (a 300-page book is 36 px wide on a 256 px spine, about 7 : 1) instead of a thin stick.
  - **Shelf rows** are 240–280 px (0.2.0: 120–150), half the window's height in steps of 20; a window under 560 px tall
    gets shorter rows (never under 240), a taller one the full 280. A bay still holds 4–6 shelves and books still stand on
    the board with 6 px of headroom; the wall is taller than the window and scrolls. Books fill from the top as before.
  - **Type.** The spine title is 13 px (minimum 10; was 11 / 9) and the author line 9 px (was 8), so the text keeps its
    proportion to the book. No drop caps, nothing ornate, no pure black or white (unchanged).
  - **Props.** The Atlas is 1.5 × larger (142 × 198 px) and the ladder 1.4 × wider, to match the taller books. With no
    books at all the Atlas stands on the lowest shelf wholly in view (the wall is now taller than the window) and "No books
    yet" is drawn on the first shelf.
- Tests: `tst_shelf` now has the new geometry and five new checks (`spinesAreAtLeastTwiceAsTallAsBefore`,
  `spineHeightsVarySlightlyAndDeterministically`, `spineProportionsLookLikeBooks`, `tallSpinesStandOnTheShelfAndNeverClip`,
  and `theViewDrawsTheTallerSpines`). Screenshots: `zreader_spine_shots OUTDIR PREFIX [--real FILE]...`.

### Fixed
- A wall with exactly enough books to fill its last stack could keep the Atlas's room on one shelf and draw the Atlas on
  another; the stack that was needed is now kept.

## 0.2.0 - 2026-10-18

### Added
- **Update from the app** (Help ▸ Check for Updates…), the same flow as zterminal 1.6.0: check the release, download the
  package, verify it, install it, offer a restart. Nothing is installed unless the release's `SHA256SUMS` carries a valid
  **minisign signature** (`SHA256SUMS.minisig`) made with the release key built into the app **and** the package matches the
  signed checksum; an unsigned release is refused with "Unsigned release", and the package is not even downloaded when the
  signature does not verify.
  - **Release source:** the Gitea Releases API of the home server (`GET /api/v1/repos/zreader/releases/latest`,
    default a server on the local network). The check fails **quietly** when the server is off or this computer is off the LAN
    (an automatic check says nothing; Help ▸ Check for Updates… says why). The server address is a setting.
  - **Private repository:** anonymous access answers 404, so Preferences ▸ Updates takes an optional **read-only access
    token** (kept in the settings file, readable only by you; never built into the app). It is sent only to the configured
    server, and over plain http only to an address on your own network; asset links on any other server are refused.
  - **Startup check** (Preferences ▸ Updates, on by default): shortly after the window opens, at most once a day, offers a
    newer release with Install / Skip This Version / Later. Off means nothing is contacted.
  - **Linux:** `pkexec apt install` on a private, re-verified copy of the `.deb` (only for a packaged `/usr/bin/zreader`;
    otherwise the verified package is kept and the `sudo apt install` command is shown). **macOS:** the verified `.dmg` is
    opened so you can drag zreader.app to Applications (the same as zterminal). Then a restart prompt.
  - **Signing key:** `core/UpdateSigningKey.cpp` holds a **placeholder** until the owner generates the release key
    (`docs/RELEASING.md`); until then this build finds updates but refuses to install them and says so.
  - Ed25519 comes from vendored, public-domain **TweetNaCl** (`third_party/tweetnacl/`), so there is no new system library
    (no libsodium) in the `.deb` or the `.dmg`; Qt Network is the only new Qt module.
  - Tests: `tst_minisign` (real `minisign` output and every way a signature can be wrong), `tst_update` (versions, Gitea
    JSON including a real v0.1.8 record, the token rules, installability, and the check and download against a fake Gitea),
    `tst_update_gui` (dialog and the whole flow with a stand-in installer), `tst_update_app` (Help menu, Preferences ▸
    Updates). Screenshots: `docs/screenshots/update/`, made by `zreader_update_shots`.

### Changed
- Help ▸ About and the README no longer say "no network access at all": zreader makes no network connection except the
  optional update check to your own server (books are still isolated from the network).
- The README's test count is corrected (25 → 31, with the four new tests) and its stale version line updated.

## 0.1.8 - 2026-10-17

### Changed
- **Shelf view: label panels and heights.** About 40 % of spines carry the dark label panel behind the title (chosen by a
  hash of the book id, so the same book always gets the same answer; none in zterminal); a test now holds that share
  across 4000 ids and within any run of 30 books (one shelf). The five spine heights now span 62 %–100 % of the shelf
  opening (earlier 70 %–100 %), each used about a fifth of the time, so a shelf's books are visibly uneven. The gold bands
  stay thin lines. (Designer v2.1, change 7.)

## 0.1.7 - 2026-10-17

### Added
- **Shelf props: the ladder.** Beside the Atlas, a plain ladder (dark wood rails `#3A2214`, rungs `#4A2C18` every 28 px,
  leaning 12° to the right) stands at the far right of the bottom shelf of the last bay, in room kept free of books. It
  shows and hides with the Atlas (View ▸ Shelf Props; three or more bays, or an empty library; not in zterminal).

### Changed
- **Small libraries.** Every bay always has at least four shelf rows, however few the books (tested for 0 to 40 books
  at many window sizes); books keep filling from the top and the lower shelves stay empty. The Atlas and the ladder stand
  in that empty area with at least 16 px of wall below them (the Atlas is lifted 2 px so the bottom edge no longer
  clips the pedestal). (Designer v2.1, change 6.)

## 0.1.6 - 2026-10-17

### Changed
- **Bright covers are dimmed on the dark and sepia themes.** A cover whose average luminance is above 0.85 (the white
  covers of scanned and NAS books) glared against the dark page; in Cover Grid and the Continue reading strip it now
  gets an overlay `rgba(20,12,6,.22)` and a 1 px border `rgba(0,0,0,.4)`. Every other cover, including a book's own
  ornate artwork, is painted exactly as before; light and zterminal are unchanged. (Designer v2.1, change 5.)
- `CoverDelegate::averageLuminance`, `isBright`, `dimsOnTheme`, `paintDim`; `tst_cover_dim`.

## 0.1.5 - 2026-10-17

### Changed
- **Dark reader: a two-page spread now reads as two pages.** The dark spread gets a 30 px gutter shadow
  (`rgba(0,0,0,.35)`, painted once per window width so every spread has it) and a 1 px page edge `#3A2214` in the
  gutter. The dark page is `#1B1612` with `#E8DCC0` text and the light page `#FBF8F0` (set by the palette change, now
  covered by a test in the reader). Light, sepia and zterminal spreads are unchanged; one-page mode has no gutter.
  The page turn needs nothing more (its light front was already `#FBF8F0`). (Designer v2.1, changes 4 and 8.)
- `ReaderTheme::gutterShadow`, `pageEdge`, `gutterPx`; the reader's settings carry them to the page script.

## 0.1.4 - 2026-10-17

### Changed
- **Warm chrome palettes** for the whole window (menu, toolbar, sidebar, list and grid backgrounds, dialogs,
  Preferences, and the reading page): the app was neutral Qt grey and white, the Long Room is warm. Light: window
  `#F3EBD8`, base `#FBF8F0`, alternate row `#F0E7D0`, text `#2B2118`, secondary `#6B5A44`, borders `#D8C79A`. Sepia:
  window `#E9DFC4`, base `#F1E4C3`, alternate row `#E6D8B3`, text `#3B2A18`, borders `#CBB88A`. Dark: window `#1E1510`,
  base `#1B1612`, alternate row `#241C15`, text `#E8DCC0`, secondary `#A8956C`, borders `#3A2214`. No pure white or
  black and no neutral grey (`#FFFFFF`, `#1E1E1E`, `#2B2B2B`) remain in light, sepia or dark. Selection is russet
  (`#8C5430` light, `#6B3E22` sepia and dark) with warm text, never Qt blue. The zterminal theme is unchanged.
  (Designer v2.1, change 3. The reader page uses the base colour, so the light page is `#FBF8F0` and the dark page
  `#1B1612` with text `#E8DCC0` from this change on; the dark gutter shadow and page edge follow in the next one.)
- `ReaderTheme::altRow`; `tst_reader_theme` (palette values, no white/black/neutral grey, selection never blue).

## 0.1.3 - 2026-10-17

### Changed
- **Shelf view: spine titles are no longer cut to "THE A…".** The stamp drops a leading The / A / An (the hover card
  keeps the full title), then fits the title: the type shrinks from 11 px to 9 px and the letter-spacing tightens from
  .06 em to .03 em on one line; a spine wider than 28 px may break it onto two lines; only after that is it cut with an
  ellipsis. The author line shows only on spines wider than 28 px, and only when its column fits beside the title's.
  (Designer v2.1, change 2.)
- `shelf::stampTitle`, `shelf::fitTitle` and `shelf::showsAuthor` (widget-free, unit-tested with a fake font).

## 0.1.2 - 2026-10-17

### Changed
- **Shelf view: row letters run a at the TOP, ascending downward** (a to n, then aa, ab, ...), matching the order books
  fill the wall and the sort order. They used to count up from the bottom of each stack, which read as reversed.
  Clicking a letter still jumps to that shelf. (Designer v2.1, change 1.)

## 0.1.1 - 2026-10-17

### Changed
- Documentation only. README expanded: overview and feature list, install (Linux `.deb`, macOS `.dmg` with the ad-hoc
  signing / not notarized and libzip minimum-macOS caveats), building, testing (25 tests, `ZREADER_GIT_COMMIT`, sealed
  virtual display rule), versioning rule, known gaps, license.
- `docs/PACKAGING.md`: opening an `.epub` from Finder now works (PR #17), install example uses the current version.
- `THIRD_PARTY_NOTICES.md`: the first paragraph no longer says the license is a placeholder; it is MIT (`LICENSE`).
- Version bumped to 0.1.1 (`CMakeLists.txt`, `packaging/debian/changelog`); no code changes.

## 0.1.0 - main at 9b14986 (not tagged)

### Added
- **Page turn** in paged reading: the page lifts from its lower outer corner and curls over (450 ms,
  `cubic-bezier(.45, .05, .25, 1)`), with a shaded curl band, a shadow on the page beneath, page-stack lines and, in
  two-page mode, a gutter shadow. Also Slide, Fade and None, and a speed (Slow / Normal / Fast), all in Preferences ▸
  Reading and View ▸ Reading Mode ▸ Page Turn. Triggers: the arrow keys, Page Up/Down, Space, the wheel, a click in
  the outer margins, a drag from a margin (the page follows the pointer; let go past 35 % and it completes, else it
  snaps back in 200 ms), the mouse's back/forward buttons and View ▸ Reading Mode ▸ Next / Previous Page. Reduced
  motion (Preferences, or `ZREADER_REDUCE_MOTION=1`) is a 150 ms cross-fade with no curl. Light, sepia, dark and
  zterminal each have their own paper, curl-back and shading colours (`PageTurnTokens` in `gui/StyleTokens.cpp`).
- **Page turns across chapter edges** are animated like in-chapter turns (same style, speed and reduced-motion
  rules): the outgoing page is pictured, the next or previous chapter loads (previous opens on its last page, MathJax
  settles first), and the turn plays onto the new page. A chapter that is slow to load drops the picture after 2.5 s
  and just arrives; presses made meanwhile (up to four) are applied afterwards, and a quick second turn still
  finishes the first. The first and last ends of the book do not animate. Saved position, bookmarks, highlights,
  sub/superscripts and MathJax are unaffected.
- `tst_pageturn`, `tst_pageturn_reader`, `pageturn_strip` and `zreader_pageturn_shots`.
- **Shelf view** ("Long Room" style): a third library view (View ▸ Shelf, Ctrl+3, toolbar button, remembered) showing
  the library as a wall of mahogany bays (480–560 px, two to four across, 4–6 shelves of 120–150 px each) with tightly
  packed leather spines: ten colours chosen from the book id, wear seeded per book (rubbed ends, raised bands, grain,
  a rubbed patch), thin gold bands, a gold small-caps title down the spine, a dark label panel on about 40 % of the
  books, a gold progress bar, a warm amber light from above and an edge vignette. Gold row letters on the uprights
  (a at the bottom, up to n, then aa…) are also navigation: click one to jump to that shelf. Hover pulls a book 8 px
  forward and shows a card with title, author and percent read. A series stays together in number order. Themed for
  light, sepia, dark and zterminal (flat dark slabs, green outlines, monospace; no wood, leather, gold or props).
  Virtualised: 5,000 books paint their first screen in about 30 ms.
- **Shelf Props** (View menu, on by default): a dark bronze Atlas statue, kneeling and holding the globe, at the far left of
  the bottom shelf on a wall of three or more bays and in the empty-library state. At most one, never over a book.
- Schema 4: `books.word_count`, counted at import and measured in the background for books imported earlier.
- `zreader_shelf_shots`, a screenshot tool for the Shelf view.
- **Version and commit in the window title**: `zreader 0.1.0 (abc1234)` (`-dirty` with uncommitted changes, `tarball`
  when the build has no git), with the book title in front while reading. The short commit is baked in at build time
  (`cmake/GenerateBuildInfo.cmake`, refreshed on every build), can be passed with `-DZREADER_GIT_COMMIT=` or the
  `ZREADER_GIT_COMMIT` environment variable for tarball builds, and is carried by `git archive` tarballs
  (`.gitattributes` `export-subst`). `zreader --version` prints the same value.
- **Help > About** now shows the version and commit (same text as the title), copyright, the repository (a private server
  on the home LAN), and scrollable **License** and **Third-party notices** tabs, loaded from compiled-in resources.
  The License tab shows the repository's `LICENSE` (MIT, Copyright (c) 2026 Stephen B. Johnson).
- `THIRD_PARTY_NOTICES.md` rewritten from what is really in the tree: MathJax (bundled), Qt (LGPL v3, dynamic),
  Qt WebEngine/Chromium, libzip (BSD-3-Clause) and SQLite (public domain, via Qt's driver).
- Tests: `tst_buildinfo` (formatting, dirty and tarball cases), `buildinfo_script` (override, git, git archive, no git,
  no stale value), `tst_about` (title pattern, About contents in all four themes); `zreader_about_shots` for pictures.

### Fixed
- macOS: an `.epub` opened from Finder (double-click, Open With) is imported and opened in the reader; several
  books opened at once are one import. `--open FILE` now opens the book too, as its help text says (it only imported).
- `package-macos.sh`: finds Homebrew's separate `qtwebengine` keg (or `--webengine-prefix`), handles a Qt prefix with
  spaces, and stops early when Qt WebEngine's version differs from Qt's.
- .deb: `changelog.gz` (native package), rebuilt when `packaging/debian/changelog` changes; configure fails when its
  version is not the project version. The Debian doc files and CPack setup need `-DZREADER_DEB_PACKAGE=ON`, so a
  plain `cmake --install` installs none of them. The macOS bundle carries `THIRD_PARTY_NOTICES.md` from CMake.
- A page-turn answer that arrived after a jump to another chapter could advance one chapter too far; it is now ignored.
- `-Wshadow` warning in `ReaderTheme::highlight`.

### Changed
- The generated version header is `zreader_version.hpp` (it clashed with `core/Version.hpp` on case-insensitive macOS
  file systems; same change as the macOS packaging fix).

## Earlier work (merged before the changelog was started)
- Menu bar with Preferences and rebindable shortcuts.
- Metadata editing (single and bulk), reset to the book's own metadata.
- Bookmarks, highlights and notes with text-quote anchors.
- ePub importer compliance tests; `.deb` / macOS packaging.
