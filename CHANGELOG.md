# Changelog

All notable changes to zreader. Newest first. Versions follow `CMakeLists.txt`.

## Unreleased

### Added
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

### Fixed
- `-Wshadow` warning in `ReaderTheme::highlight`.

## Earlier work (merged before the changelog was started)
- Menu bar with Preferences and rebindable shortcuts.
- Metadata editing (single and bulk), reset to the book's own metadata.
- Bookmarks, highlights and notes with text-quote anchors.
- ePub importer compliance tests; `.deb` / macOS packaging.
