# Changelog

All notable changes to zreader. Newest first. Versions follow `CMakeLists.txt`.

## Unreleased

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
- **Shelf view**: a third library view (View ▸ Shelf, Ctrl+3, toolbar button, remembered) showing books as spines on
  wooden shelf rows. Spine width follows the book's length, height and colour are fixed per book, titles run down the
  spine, a series stays together in number order, and a 3 px bar shows reading progress. Hover pulls a book out with a
  tooltip. Themed for light, sepia, dark and zterminal (a flat dark slab, no wood). Virtualised: 5,000 books paint
  their first screen in about 20 ms.
- Schema 4: `books.word_count`, counted at import and measured in the background for books imported earlier.
- `zreader_shelf_shots`, a screenshot tool for the Shelf view.

### Fixed
- A page-turn answer that arrived after a jump to another chapter could advance one chapter too far; it is now ignored.
- `-Wshadow` warning in `ReaderTheme::highlight`.

## Earlier work (merged before the changelog was started)
- Menu bar with Preferences and rebindable shortcuts.
- Metadata editing (single and bulk), reset to the book's own metadata.
- Bookmarks, highlights and notes with text-quote anchors.
- ePub importer compliance tests; `.deb` / macOS packaging.
