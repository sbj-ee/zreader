# zreader design (v1)

A native desktop ePub reader and library for macOS and Linux. It renders the output of pdf2epub (text-only in v1; images and formatting arrive in pdf2epub v2). Local only: no cloud, no telemetry.

## Stack
C++ and Qt 6, CMake, QtWebEngine for the reading view, QtSql (SQLite) for the library, libzip for ePub archives. Packaged as .deb (Linux) and .dmg (macOS), like the other z-apps. Built on the MacBook and vertex; no Gitea CI.

Why not Rust: egui/iced cannot render HTML/CSS; Tauri would use two different system web views (WebKitGTK, WKWebView). Qt gives one Chromium engine on both platforms and shares toolkit, themes and packaging with zterminal and zwriter. Cost: QtWebEngine adds roughly 100 MB.

## Rendering
- An ePub is a zip of XHTML and CSS. Open it with libzip; read container.xml and the OPF with QXmlStreamReader; support the EPUB 3 nav document and the EPUB 2 NCX for the table of contents.
- A custom URL scheme handler (epub://<book-id>/<path>) serves files from the zip into one QWebEngineView. Nothing is extracted to disk.
- Our reading stylesheet is layered over the book's CSS: font family and size, line height, margins, and the themes light, sepia, dark, plus the zterminal/zwriter palette as an extra theme. A "publisher styles" toggle exists from day one.
- Default is continuous scroll. Paged reading (View > Paged reading, Appearance dialog) uses CSS multi-columns: the body is one window high, `column-count` 1 or 2 (a spread), and a page is exactly one window width, so turning a page is scrolling by `innerWidth`. Keys: arrows, space/shift-space, PgUp/PgDn, Home/End, mouse wheel. Past the last page the next chapter opens; before the first page the previous chapter opens on its last page. Resize and font-size changes re-paginate and keep the character offset. The status bar shows "Page N of M · progress%". The position stays (spine href + UTF-16 offset), so it restores into the right page and works in both modes.
- Safety: scripts are disabled for book content, network access is blocked, and only our injected script runs, in an isolated world.
- v2 room: images, tables, headings and footnotes need no new renderer. The scheme handler already serves images and the CSS pipeline already handles formatting.

## Subscripts, superscripts, MathML and fonts
- `<sub>`/`<sup>`: the reading stylesheet carries defaults (0.75em, `line-height: 0`, `position: relative` with a small `top` offset and `vertical-align: baseline`, so a line holding them never grows or jumps; nested and adjacent cases work the same way). The defaults sit in a CSS cascade layer (`@layer zr-defaults`), so any rule the book writes beats them, whatever the order. In addition the injected script looks at the book's stylesheets: if the book styles `sub`/`sup` itself (and does not merely reset them to baseline) the defaults are switched off with `html[data-zr-book-subsup]`. This holds with "publisher styles" on or off. The EE-Book styles its own (0.7em, `vertical-align: sub/super`), pdf2epub output does not.
- Stacked pairs: an adjacent `<sub><sup>` or `<sup><sub>` (either order) is wrapped by the injected script in a `span.zr-ss`, an inline-block of zero height whose two children are blocks sharing one baseline, so the sub sits directly under the sup. This also applies when the book styles sub/sup itself (EE-Book has 130 such pairs). The wrapper holds no text, so character offsets are unchanged.
- MathML: Qt 6.4's Chromium (102) predates MathML Core (Chromium 109), so `<math>` is an unknown inline element there. When `MathMLElement` is missing the injected script adds a CSS layout for the common elements (mi, mn, mo, mrow, msup, msub, msubsup, mfrac, msqrt, mroot, munder/mover, mtable, mfenced, mtext); it changes no text, so offsets stay valid. Pandoc's `<semantics>` wrapper is handled (Chromium's own sheet hides its content). Newer builds render natively and skip it. XHTML chapters keep their MathML namespace; chapters that are not well-formed XML (checked up front with a strict parse, since Chromium turns any error, such as an HTML entity with no DTD, into an error page) are served as `text/html`, where `<math>` is also recognised.
- MathJax (bundled, offline): for real typesetting, the app ships MathJax 3.2.2 `es5/mml-svg.js` (`third_party/mathjax/`, Apache-2.0; see `THIRD_PARTY_NOTICES.md`). It is found relative to the binary (`../share/zreader/mathjax`, `../Resources/mathjax` for a macOS bundle, `mathjax/` next to the binary in the build tree) and injected with `runJavaScript` into our isolated world only, never into the page world, so book scripts stay disabled. The scheme handler decides on the served bytes whether a chapter contains `<math>` (a byte search, once per chapter); only then is MathJax injected, so a chapter without math pays nothing. After the load `MathJax.mathml2svg()` converts each `<math>` (display stays display, inline stays inline); the SVG uses `currentColor` and `ex` units, so theme and font-size changes need no re-typesetting. The original `<math>` stays in the DOM, visually hidden, so the text model, FTS text (the MathML text content) and offsets are exactly as before; MathJax's own output element is skipped by the text walk and its assistive-MathML copy is removed. No network is touched. If the asset is missing, MathJax throws, or a conversion fails, the originals stay visible and the CSS layout above is used.
- Fonts: the chosen family is followed by a fallback list used glyph by glyph (Noto Serif, Charis SIL, DejaVu Serif, Georgia, Times New Roman, STIX Two Text, Noto Sans Math, STIX Two Math, Cambria Math, Asana Math, Apple Symbols, Symbol, DejaVu Sans), so the Unicode super/subscripts and the math symbols never fall to tofu where any of them is installed. `tst_reader` checks the coverage on the machine it runs on.

## Busy indicator
One spinner everywhere: an infinity symbol (lemniscate of Bernoulli) drawn as a faint outline, with a small glowing green segment that continuously cycles around it. No assets: a `QPainterPath` outline plus a few strokes per frame, painted by `InfinitySpinner`, a small `QWidget` in the Widgets-only `zreader_gui` library (so it builds and is tested without WebEngine).
- Colours: the green is zterminal's ANSI green, `#00CD00` (colour 2 of its default xterm scheme), in every theme. The outline takes a muted colour from the active theme (light, sepia, dark; the zterminal/zwriter palette theme will map to one of these).
- Motion: the segment moves at constant speed along the curve (arc-length parametrised), one lap in about 1.4 s, with a fading tail. A looping `QVariantAnimation` (about 60 fps) runs only between `start()` and `stop()` and is paused while the widget is hidden. A stopped spinner shows only the outline.
- Size: size hint 48x24, scalable with `setScale()`; it paints correctly at any size a layout gives it. `InfinitySpinner::paintSpinner()` draws the same image onto any paint device.
- v1 use: importing a book, indexing its text, and loading a book into the reader. Planned later: the About box and the splash screen.

## Reading position
Stored as the spine item's href plus a character offset into that chapter's text, plus an overall progress percentage. This survives font-size changes, unlike page numbers. It is a simplified take on the ePub CFI. Bookmarks use the same anchor plus a text snippet.

## Library schema (SQLite, ~/.local/share/zreader/library.db)
- books: id, uuid, content_hash (sha256), file_path, title, sort_title, author, sort_author, language, publisher, description, identifier, cover_blob or cover_path, size, added_at, last_opened_at, source_id (null for a manual import), missing flag.
- reading_state: book_id (primary key), spine_href, char_offset, progress, finished, updated_at. The "continue reading" shelf is the books with a state that is not finished, newest first.
- bookmarks: id, book_id, spine_href, char_offset, snippet, label, created_at.
- collections: id, name, kind (tag or shelf). book_collections: book_id, collection_id.
- watch_folders: id, path, recursive, enabled, last_scan, require_mount.
- books_fts: FTS5 over title and author for the library search box.
- book_text_fts: FTS5 of chapter text per book (book_id, spine_href, text), built at import. It powers in-book search, which lists hits with snippets across chapters; jumping to a hit highlights it with the web view's findText.
- books.word_count (schema 4): words in the book, counted from the chapter text at import (and by a one-off background backfill for older books); 0 = not measured. It only sets a spine's thickness in the Shelf view.
- schema_version table; later changes go through migrations.

## Shelf view
A third library view beside the cover grid and the list (`gui/ShelfView.*`). It is a `QAbstractItemView` over the same `BookListModel`, so selection, current item, keyboard navigation, activation, drag and the context menu are the shared ones. It draws, never creates widgets: the visible shelf rows come from one cached backdrop pixmap per width (wall, top surface, lip) and a bounded `QCache` (900) of per-book spine pixmaps that include their shadows; the hover pull-out is the only per-frame work.
- `gui/ShelfLayout.*` is the widget-free arithmetic (spine width and height, palette index, series grouping, wrapping, keyboard movement), unit-tested without a display.
- `gui/StyleTokens.*` holds every colour and dimension per theme, from the Designer's style spec. Nothing in the painting code is a literal.
- Spine width = 22 + pages / 20 (clamped to 22–44), pages = words / 300; height = 150–190 from a hash of the book id; colour = one of eight from a hash of the id. Series stay together at the place the series first appears, in number order.
- Spec notes: the row pitch is 28 px gap + tallest book + the visible 6 px of top surface + 16 px lip (the spec's "tallest + 44" conflicts with its 28 px minimum gap and 24 px board); shadows are layered translucent shapes, not true blurs.

## Import
- Importing copies the ePub into the managed library folder, deduplicated by hash, so books from a NAS still open when the NAS is offline.
- Metadata fallback order: OPF metadata, then the filename. A book with no cover gets a generated cover tile (title on a coloured background). pdf2epub's text-only output may have sparse metadata.
- Watch folders: QFileSystemWatcher is unreliable on NFS, so use a periodic scan (mtime and size) every few minutes, plus inotify for local paths, with an optional require-mount check. Read-only against the NAS: it never writes there.

## v1 scope
In: import (drag and drop, file picker, watch folders); cover grid, list and shelf views; library search; sort by title, author, date added; tags and shelves; continue-reading shelf; remembered position; bookmarks; table of contents; font (family picker and size), theme and paged-reading controls; in-book search; keyboard navigation; the infinity-symbol busy indicator for import, indexing and loading a book.

Out of v1: annotations and highlights, dictionary lookup, cloud sync and telemetry (never), DRM (never), format conversion, an OPDS server.

## Testing
pdf2epub-style ePubs from eLibrary PDFs, plus real ePubs such as EE-Book.epub (maths, long chapters). Unit tests for the OPF parser, import, schema and position mapping.

`tests/tst_epub_compliance.cpp` (run with `ctest -R epub_compliance`) generates small fixture ePubs in code and checks the importer against the ePub specs: EPUB 3 nav, EPUB 2 NCX, odd OPF locations, percent-encoded and dotted hrefs, cover variants. It also covers malformed and hostile input: missing or bad container/OPF, empty spine, truncated or non-zip files, password-protected zips, zip-slip entry names and hrefs that climb out of the archive. Every failure must give a clear error and leave nothing in the library. Tolerated deviations are pinned down too (a deflated, misplaced or missing `mimetype` entry still opens). Known gaps: obfuscated fonts (`META-INF/encryption.xml`) are not decoded, and there is no total-size cap beyond 512 MB per entry.
