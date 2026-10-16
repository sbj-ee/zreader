#pragma once

#include "Library.hpp"
#include "StyleTokens.hpp"

#include <QList>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>

// The arithmetic of the Shelf view, with no widgets: how wide and tall a spine is, which colour it gets, how
// series are grouped, and where each spine and shelf row goes. Everything here is deterministic (the same book
// always gets the same spine) and is unit-tested without a display.
namespace zreader::shelf {

// A well-mixed 64-bit hash (splitmix64) of a book id, so neighbouring ids do not get neighbouring looks.
quint64 mix(quint64 value);

// Index into the theme's spine fills (0..count-1) for this book.
int paletteIndex(qint64 bookId, int count);
// One book in `brassOneIn` carries the two thin brass bands (never when the theme has none).
bool hasBrass(qint64 bookId, const ShelfTokens& t);

// Estimated pages of a book: words / wordsPerPage; a book never measured falls back to its file size.
int estimatedPages(const BookRecord& book, const ShelfTokens& t);
// Width 22 + pages/20, clamped to 22..44 (spec).
int spineWidth(const BookRecord& book, const ShelfTokens& t);
// 150..190 from a hash of the id; 168 for a book there is nothing to measure for (no word count, no size).
int spineHeight(const BookRecord& book, const ShelfTokens& t);

// "3" or "2.5": the series position printed at the top of a spine; empty when the book has no series or number.
QString seriesLabel(const BookRecord& book);

enum class ReadState { Unread, Reading, Finished };
ReadState readState(double progress);

// Shelf order: the books in model order, except that the members of a series are gathered where the series first
// appears, in series-number order (a member without a number follows the numbered ones, in model order).
// Returns indexes into `books`.
QVector<int> shelfOrder(const QList<BookRecord>& books);

// The grid of rows. All rects are in content coordinates (y grows down, row 0 at the top).
struct Layout {
  QList<QRect> rects;   // per shelf position
  QList<int> rowOf;     // per shelf position
  QList<int> rowStart;  // first shelf position of each row (size rowCount)
  int rowCount = 0;
  int rowHeight = 0;
  int contentHeight = 0;
  // y of the shelf's top surface and of the books' base line inside a row
  int surfaceTop = 0;
  int baseLine = 0;
  int rowTop(int row) const { return row * rowHeight; }
  // Shelf positions whose rect intersects [y0, y1)
  QPair<int, int> rowsIn(int y0, int y1) const;  // inclusive row range, clamped to [0, rowCount-1]
};

// The pitch of the shelf rows: 28 px gap + tallest book + the visible top surface + the 16 px lip. (The spec's
// "tallest book + 44" and its "28 px minimum gap above the books" cannot both hold with a 24 px board; the gap wins.)
int rowHeight(const ShelfTokens& t);
// Places spines of the given sizes left to right, wrapping to a new shelf row when the next one does not fit in
// `viewportWidth`. Every row holds at least one spine.
Layout layoutSpines(const QList<QSize>& sizes, int viewportWidth, const ShelfTokens& t);

// Keyboard navigation over a layout. Returns the new shelf position, or `from` when it cannot move.
enum class Move { Left, Right, Up, Down, Home, End, PageUp, PageDown };
int moveCursor(const Layout& layout, int from, Move move, int pageRows = 1);

}  // namespace zreader::shelf
