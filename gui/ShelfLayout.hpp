#pragma once

#include "Library.hpp"
#include "StyleTokens.hpp"

#include <QList>
#include <QStringList>
#include <QPair>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>

#include <functional>

// The arithmetic of the Shelf view, with no widgets: how wide and tall a spine is, which colour and wear it gets,
// how series are grouped, and where each bay, shelf row and spine goes. Everything here is deterministic (the same
// book always gets the same spine) and is unit-tested without a display.
namespace zreader::shelf {

// A well-mixed 64-bit hash (splitmix64) of a book id, so neighbouring ids do not get neighbouring looks.
quint64 mix(quint64 value);

// Index into the theme's spine palette (0..count-1) for this book, from the hash of its id alone.
int paletteIndex(qint64 bookId, int count);
// The palette indexes for books in shelf order: paletteIndex, except that a book never makes three of one colour in a
// row (it takes the next colour instead).
QVector<int> paletteSequence(const QVector<qint64>& idsInShelfOrder, int count);

// Estimated pages of a book: words / wordsPerPage; a book never measured falls back to its file size.
int estimatedPages(const BookRecord& book, const ShelfTokens& t);
// Width 20 + pages/18, clamped to 20..52 (0.3.0; it was 14 + pages/25, 14..38).
int spineWidth(const BookRecord& book, const ShelfTokens& t);
// One of the five height steps (0..4) from a hash of the id; the middle one for a book there is nothing to measure for.
int heightStep(const BookRecord& book, const ShelfTokens& t);
// The tallest spine in a row of this height (the opening above the board less the headroom: 256 px for 280).
int spineMaxHeight(const ShelfTokens& t, int rowHeight);
// 78 %..100 % of the tallest spine, in those five steps (rowHeight 0: the full 280 px row).
int spineHeight(const BookRecord& book, const ShelfTokens& t, int rowHeight = 0);
// 0 or 1 px beside the book, from a hash of its id.
int gapAfter(qint64 bookId, const ShelfTokens& t);

// How a spine is worn, all from the book id (deterministic, theme-independent; zterminal ignores it).
struct Wear {
  int ridges = 0;             // raised bands across the spine: 2..4
  QList<double> ridgeAt;      // their positions, fractions of the spine height, irregularly spaced
  bool patch = false;         // a rubbed patch, on about one book in three
  double patchX = 0.5;        // its centre as fractions of width / height, and its size
  double patchY = 0.5;
  double patchW = 0.7;
  double patchH = 0.12;
  bool labelPanel = false;    // a dark label panel behind the title (about 40 %)
  int bandsTop = 1;           // thin gold bands near the top (1-2) and the bottom (1-2); at most 3 in all
  int bandsBottom = 1;
  int bandThickness = 1;      // 1 or 2 px
  quint32 grainSeed = 0;
  bool operator==(const Wear& o) const;
};
Wear wearFor(qint64 bookId, const ShelfTokens& t);

// "3" or "2.5": the series position printed at the top of a spine; empty when the book has no series or number.
QString seriesLabel(const BookRecord& book);

// ---- the stamped title ----
// The title as stamped on the spine: a leading article (The, A, An; any case) is dropped, so "The Winter of Compass"
// is stamped "Winter of Compass". The tooltip card keeps the full title. A title that is only an article, or has
// nothing after it, is left alone.
QString stampTitle(const QString& title);

// Width in px of `text` stamped at `px` with `spacingEm` of letter-spacing (the view measures real fonts; tests fake it).
using TitleMeasure = std::function<double(const QString& text, int px, double spacingEm)>;

// How a title is stamped on a spine so that it stays readable instead of being cut to "THE A...": first the type
// shrinks (11 px down to 9) and the letter-spacing tightens (.06em down to .03em) on one line; then, on a spine wider
// than the tokens' wideSpine (28 px), the title may break onto two lines (same sizes, largest first); only after that
// the text is cut with an ellipsis (two lines on a wide spine, one on a narrow one), at the smallest size.
struct TitleFit {
  QStringList lines;       // 1 or 2 lines of the stamp (empty: nothing to stamp)
  int px = 11;
  double spacingEm = 0.06;
  bool elided = false;     // the last line ends in an ellipsis
  double length = 0.0;     // the longest line, in px
};
// `maxLen`: the room along the spine for one line. `maxPx`: the largest type this spine takes (narrow spines take less).
TitleFit fitTitle(const QString& stamp, double maxLen, int spineWidth, int maxPx, const ShelfTokens& t,
                  const TitleMeasure& measure);

// The author line shows only on a spine wider than the tokens' wideSpine (28 px).
bool showsAuthor(int spineWidth, const ShelfTokens& t);

enum class ReadState { Unread, Reading, Finished };
ReadState readState(double progress);

// Shelf order: the books in model order, except that the members of a series are gathered where the series first
// appears, in series-number order (a member without a number follows the numbered ones, in model order).
// Returns indexes into `books`.
QVector<int> shelfOrder(const QList<BookRecord>& books);

// The shelf mark of the n-th shelf, counted from the top of the wall (the order books fill it): a..n, then aa, ab, ... an, ba, ...
QString rowLetter(int index);

// The wall: how many bays fit across `viewportWidth`, how wide they are, and how many shelf rows a bay holds.
struct WallGeometry {
  int bays = 1;
  int bayWidth = 0;       // the opening between two uprights
  int x0 = 0;             // left edge of the first upright (the wall is centred when it cannot fill the width)
  int uprightWidth = 28;
  int sectionRows = 4;    // shelf rows per bay
  int rowHeight = 280;    // 240-280: half the view's height, in steps of 20
  int wallWidth = 0;
  int uprightLeft(int i) const { return x0 + i * (bayWidth + uprightWidth); }  // i = 0..bays (the last closes the wall)
  int bayLeft(int bay) const { return uprightLeft(bay) + uprightWidth; }
};
WallGeometry wallGeometry(int viewportWidth, int viewportHeight, const ShelfTokens& t);

// What the layout needs to know of a book.
struct SpineSpec {
  QSize size;
  int gap = 0;      // to the next book
  quint64 key = 0;  // from the book id; decides leaning
};

// The grid of shelves. All rects are in content coordinates (y grows down, line 0 at the top). A "line" is one shelf
// row across the whole wall (all bays); books flow along it bay by bay and then drop to the next line.
struct Layout {
  QList<QRect> rects;    // per shelf position (a leaning book's rect is where it stands, unrotated)
  QList<int> rowOf;      // per position: its line
  QList<int> bayOf;      // per position: its bay
  QList<double> lean;    // per position: degrees of tilt (counter-clockwise, about the bottom-left corner); 0 = upright
  QList<int> rowStart;   // first position of each occupied line (size rowCount)
  int rowCount = 0;      // lines holding at least one book
  WallGeometry wall;
  int sections = 1;      // stacks of sectionRows lines
  int lineCount = 0;     // sections * sectionRows: every shelf of the wall, empty or not
  int rowHeight = 0;
  int contentHeight = 0;
  int baseLine = 0;      // where books stand, from the top of a line
  int clearHeight = 0;   // the opening above a board, from the top of a line
  QRect propRect;        // the Atlas, in content coordinates; null when there is none
  QRect ladderRect;      // bounding box of the leaning ladder, in content coordinates; null when there is none
  int ladderBodyHeight = 0;  // the ladder's own length (it is drawn tilted by the tokens' lean about its foot)
  QPoint ladderFoot;     // where the ladder's right rail stands (the pivot of the lean), content coordinates
  int rowTop(int line) const { return line * rowHeight; }
  // Occupied lines whose rect intersects [y0, y1): inclusive range, clamped to [0, rowCount-1].
  QPair<int, int> rowsIn(int y0, int y1) const;
  // The shelf mark of a line: a at the top, ascending downward, matching the fill and sort order (it is the line number).
  int letterIndexOfLine(int line) const;
  QString letterOfLine(int line) const { return rowLetter(letterIndexOfLine(line)); }
  // The clickable mark on the left upright of a bay, level with a line.
  QRect letterRect(int bay, int line) const;
};

// How much horizontal room a leaning ladder of this body height needs: its width and its lean.
int ladderRoom(const ShelfTokens& t, int bodyHeight);

// The pitch of the shelf rows (tokens: 280 at most).
int rowHeight(const ShelfTokens& t);
// Places spines left to right along each shelf, bay after bay, and wraps to the next line. Every shelf holds at
// least one spine. `props` is the user's setting; the Atlas gets its room only on a wall of 3+ bays, or when there are
// no books at all, and only in a theme that has props. It stands at the far left of the bottom shelf of the last
// section, where no book is placed (with no books at all, on the lowest shelf wholly in view: the wall is taller than
// the window). The ladder leans in the same bottom shelf, at the far right of the last bay,
// where no book is placed either. Both stand at least tokens.propClearance px above the bottom edge of the wall
// (never clipped), and every bay holds at least tokens.minSectionRows (4) shelves however few the books.
Layout layoutSpines(const QList<SpineSpec>& specs, int viewportWidth, int viewportHeight, const ShelfTokens& t,
                    bool props = true);

// Keyboard navigation over a layout. Returns the new shelf position, or `from` when it cannot move.
enum class Move { Left, Right, Up, Down, Home, End, PageUp, PageDown };
int moveCursor(const Layout& layout, int from, Move move, int pageRows = 1);

}  // namespace zreader::shelf
