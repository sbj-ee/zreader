# Changelog

All notable changes to zreader. Newest first. Versions follow `CMakeLists.txt`.

## Unreleased

### Added
- **Shelf view**: a third library view (View ▸ Shelf, Ctrl+3, toolbar button, remembered) showing books as spines on
  wooden shelf rows. Spine width follows the book's length, height and colour are fixed per book, titles run down the
  spine, a series stays together in number order, and a 3 px bar shows reading progress. Hover pulls a book out with a
  tooltip. Themed for light, sepia, dark and zterminal (a flat dark slab, no wood). Virtualised: 5,000 books paint
  their first screen in about 20 ms.
- Schema 4: `books.word_count`, counted at import and measured in the background for books imported earlier.
- `zreader_shelf_shots`, a screenshot tool for the Shelf view.

### Fixed
- `-Wshadow` warning in `ReaderTheme::highlight`.

## Earlier work (merged before the changelog was started)
- Menu bar with Preferences and rebindable shortcuts.
- Metadata editing (single and bulk), reset to the book's own metadata.
- Bookmarks, highlights and notes with text-quote anchors.
- ePub importer compliance tests; `.deb` / macOS packaging.
