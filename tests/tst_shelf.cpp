// The Shelf view: spine sizes, colours and series grouping, the row layout, the view's selection, keyboard and
// context-menu behaviour against the other library views, and a 5,000-book benchmark. Everything uses a temporary
// library (never the real one) and the offscreen platform.
#include "BookListModel.hpp"
#include "EpubFixture.hpp"
#include "LibraryWidget.hpp"
#include "ShelfLayout.hpp"
#include "ShelfView.hpp"
#include "StyleTokens.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QListView>
#include <QScrollBar>
#include <QMenu>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <set>

using namespace zreader;
using namespace zreader::testing;

namespace {

BookRecord book(qint64 id, qint64 words = 0, qint64 size = 0) {
  BookRecord b;
  b.id = id;
  b.title = QStringLiteral("Book %1").arg(id);
  b.wordCount = words;
  b.size = size;
  return b;
}

bool pureBlackOrWhite(const QColor& c) {
  return c.alpha() == 255 && ((c.red() == 0 && c.green() == 0 && c.blue() == 0) ||
                              (c.red() == 255 && c.green() == 255 && c.blue() == 255));
}

}  // namespace

class TstShelf : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  int seq_ = 0;

  Library::Options options(const QString& name) {
    Library::Options o;
    o.dbPath = dir_.filePath(name + QStringLiteral("/library.db"));
    o.booksDir = dir_.filePath(name + QStringLiteral("/books"));
    return o;
  }
  qint64 add(Library& lib, const QString& title, const QString& author, const QString& series = {}, int index = 0) {
    const QString src = dir_.filePath(QStringLiteral("src"));
    QDir().mkpath(src);
    const QString meta = series.isEmpty()
                             ? QString()
                             : QStringLiteral("<meta name=\"calibre:series\" content=\"%1\"/><meta name=\"calibre:series_index\" "
                                              "content=\"%2\"/>").arg(series).arg(index);
    const ImportResult r = lib.importBook(writeSimpleEpub(src, QStringLiteral("b%1.epub").arg(++seq_), title, author,
                                                          {QStringLiteral("Words of %1 %2.").arg(title).arg(seq_)}, false, meta));
    return r.ok() ? r.bookId : -1;
  }

  struct Fx {
    std::unique_ptr<Library> lib;
    QList<qint64> ids;  // in the order imported
  };
  Fx makeLibrary(const QString& name, int n) {
    Fx f;
    f.lib = std::make_unique<Library>(options(name));
    if (!f.lib->open()) {
      qFatal("cannot open library");
    }
    for (int i = 0; i < n; ++i) {
      f.ids << add(*f.lib, QStringLiteral("Title %1").arg(QChar('A' + i)), QStringLiteral("Author %1").arg(i % 3));
      f.lib->setWordCount(f.ids.last(), 20000 + i * 9000);
    }
    return f;
  }

 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }

  // ---------- tokens ----------
  void everyThemeHasTokensFromTheSpec() {
    for (const char* id : {"light", "sepia", "dark", "zterminal"}) {
      const ShelfTokens& t = shelfTokens(id);
      QCOMPARE(t.themeId, QLatin1String(id));
      QCOMPARE(t.spines.size(), t.spineTextDark.size());
      QVERIFY(t.spines.size() >= 6);
      QCOMPARE(t.progressFill, QColor(QStringLiteral("#00CD00")));  // the family accent, in every theme
      QCOMPARE(t.progressBar, 3);
      QCOMPARE(t.hoverLift, 6);
      QCOMPARE(t.hoverMs, 140);
      // never pure black or white
      QList<QColor> all = t.spines;
      all << t.appBackground << t.wallTop << t.wallBottom << t.shelfTopBack << t.shelfTopFront << t.lip << t.lipTopEdge
          << t.lipBottomEdge << t.textOnDark << t.textOnLight << t.authorOnDark << t.authorOnLight << t.brass;
      for (const QColor& c : std::as_const(all)) {
        QVERIFY2(!pureBlackOrWhite(c), qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(id), c.name())));
      }
    }
    QCOMPARE(shelfTokens("nope").themeId, QStringLiteral("light"));  // unknown: light
    const ShelfTokens& light = shelfTokens("light");
    QCOMPARE(light.spines.size(), 8);
    QCOMPARE(light.spines[0], QColor(QStringLiteral("#7A2E2E")));
    QCOMPARE(light.spines[6], QColor(QStringLiteral("#E6D5A8")));
    QCOMPARE(light.shelfTopFront, QColor(QStringLiteral("#7A4E2D")));
    QCOMPARE(light.lip, QColor(QStringLiteral("#4E3019")));
    QCOMPARE(light.wallTop, QColor(QStringLiteral("#D2BC91")));
    QCOMPARE(light.lipHeight, 16);
    QCOMPARE(light.topSurface, 8);
    QCOMPARE(light.spineGap, 4);
    QCOMPARE(shelfTokens("dark").spines[2], QColor(QStringLiteral("#243248")));
    QCOMPARE(shelfTokens("sepia").lip, QColor(QStringLiteral("#45291A")));
    const ShelfTokens& z = shelfTokens("zterminal");
    QVERIFY(!z.wood);  // no wood on zterminal
    QCOMPARE(z.grainAlpha, 0.0);
    QCOMPARE(z.brassOneIn, 0);
    QCOMPARE(z.spines.size(), 6);
    QCOMPARE(z.textOnDark, QColor(QStringLiteral("#00CD00")));
    QVERIFY(shelfTokens("light").wood);
  }

  // ---------- spine width, height, colour ----------
  void widthFollowsLengthAndIsClamped() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(shelf::spineWidth(book(1, 300 * 20 * 10), t), 22 + 10);  // 200 pages
    QCOMPARE(shelf::spineWidth(book(1, 3000), t), 22);                // tiny: the minimum
    QCOMPARE(shelf::spineWidth(book(1, 300 * 20 * 22), t), 44);       // exactly the maximum
    QCOMPARE(shelf::spineWidth(book(1, 300 * 20 * 500), t), 44);      // huge: clamped
    int last = 0;
    for (qint64 words = 0; words <= 400000; words += 20000) {
      const int w = shelf::spineWidth(book(1, words + 1), t);
      QVERIFY(w >= 22 && w <= 44);
      QVERIFY(w >= last);  // longer books are never thinner
      last = w;
    }
    // not measured yet: falls back to the file size, and a book with nothing at all gets a default
    QVERIFY(shelf::spineWidth(book(1, 0, 6 * 300 * 20 * 10), t) == 32);
    const int dflt = shelf::spineWidth(book(1, 0, 0), t);
    QVERIFY(dflt >= 22 && dflt <= 44);
  }

  void heightIsDeterministicAndInRange() {
    const ShelfTokens& t = shelfTokens("light");
    std::set<int> seen;
    for (qint64 id = 1; id <= 2000; ++id) {
      const int h = shelf::spineHeight(book(id, 50000), t);
      QVERIFY(h >= 150 && h <= 190);
      QCOMPARE(h, shelf::spineHeight(book(id, 50000), t));  // same book, same height
      seen.insert(h);
    }
    QVERIFY(seen.size() > 30);                                // a real spread, not one height
    QCOMPARE(shelf::spineHeight(book(7, 0, 0), t), 168);      // nothing to measure
    QCOMPARE(shelf::spineHeight(book(8, 0, 0), t), 168);
  }

  void colourIsDeterministicAndUsesTheWholePalette() {
    const ShelfTokens& t = shelfTokens("light");
    std::set<int> used;
    for (qint64 id = 1; id <= 400; ++id) {
      const int i = shelf::paletteIndex(id, 8);
      QVERIFY(i >= 0 && i < 8);
      QCOMPARE(i, shelf::paletteIndex(id, 8));
      used.insert(i);
    }
    QCOMPARE(int(used.size()), 8);
    QCOMPARE(shelf::paletteIndex(5, 0), 0);
    // roughly even
    QVector<int> count(8, 0);
    for (qint64 id = 1; id <= 8000; ++id) {
      ++count[shelf::paletteIndex(id, 8)];
    }
    for (int c : std::as_const(count)) {
      QVERIFY2(c > 700 && c < 1300, qPrintable(QString::number(c)));
    }
    // brass trim on about one book in four, never on zterminal
    int brass = 0;
    for (qint64 id = 1; id <= 4000; ++id) {
      brass += shelf::hasBrass(id, t) ? 1 : 0;
      QCOMPARE(shelf::hasBrass(id, t), shelf::hasBrass(id, t));
      QVERIFY(!shelf::hasBrass(id, shelfTokens("zterminal")));
    }
    QVERIFY2(brass > 800 && brass < 1200, qPrintable(QString::number(brass)));
  }

  // ---------- series, progress ----------
  void seriesLabelsAndProgressStates() {
    BookRecord b = book(1);
    QCOMPARE(shelf::seriesLabel(b), QString());
    b.series = QStringLiteral("S");
    QCOMPARE(shelf::seriesLabel(b), QString());  // no number
    b.seriesIndex = 3.0;
    QCOMPARE(shelf::seriesLabel(b), QStringLiteral("3"));
    b.seriesIndex = 2.5;
    QCOMPARE(shelf::seriesLabel(b), QStringLiteral("2.5"));
    b.seriesIndex = 0.0;
    QCOMPARE(shelf::seriesLabel(b), QString());
    b.series.clear();
    b.seriesIndex = 4.0;
    QCOMPARE(shelf::seriesLabel(b), QString());  // a number without a series is not shown

    QCOMPARE(int(shelf::readState(0.0)), int(shelf::ReadState::Unread));
    QCOMPARE(int(shelf::readState(0.004)), int(shelf::ReadState::Unread));
    QCOMPARE(int(shelf::readState(0.01)), int(shelf::ReadState::Reading));
    QCOMPARE(int(shelf::readState(0.5)), int(shelf::ReadState::Reading));
    QCOMPARE(int(shelf::readState(0.994)), int(shelf::ReadState::Reading));
    QCOMPARE(int(shelf::readState(0.995)), int(shelf::ReadState::Finished));
    QCOMPARE(int(shelf::readState(1.0)), int(shelf::ReadState::Finished));
  }

  void seriesAreGroupedWhereTheyFirstAppearInNumberOrder() {
    auto mk = [](qint64 id, const QString& series, std::optional<double> idx) {
      BookRecord b = book(id);
      b.series = series;
      b.seriesIndex = idx;
      return b;
    };
    // model order: 0 plain, 1 Saga#3, 2 plain, 3 saga#1, 4 Other#2, 5 Saga#2, 6 Other (no number), 7 Other#1, 8 plain
    const QList<BookRecord> books = {mk(10, {}, {}),       mk(11, "Saga", 3),     mk(12, {}, {}),
                                     mk(13, "saga", 1),    mk(14, "Other", 2),    mk(15, "Saga", 2),
                                     mk(16, "Other", {}),  mk(17, "Other", 1),    mk(18, {}, {})};
    const QVector<int> order = shelf::shelfOrder(books);
    // Saga (case-insensitive) gathers at row 1: #1, #2, #3; Other at row 4: #1, #2, then the unnumbered one.
    QCOMPARE(order, (QVector<int>{0, 3, 5, 1, 2, 7, 4, 6, 8}));
    QCOMPARE(order.size(), books.size());
    QCOMPARE(shelf::shelfOrder({}), QVector<int>());
    // every book exactly once
    QVector<int> sorted = order;
    std::sort(sorted.begin(), sorted.end());
    for (int i = 0; i < sorted.size(); ++i) {
      QCOMPARE(sorted[i], i);
    }
  }

  // ---------- layout ----------
  void rowHeightAndWrapping() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(shelf::rowHeight(t), 28 + 190 + 6 + 16);
    QList<QSize> sizes;
    for (int i = 0; i < 25; ++i) {
      sizes << QSize(30, 150 + i);
    }
    // 400 px wide, 24 px margins, 4 px gaps: 10 spines of 30 px fit a row
    const shelf::Layout l = shelf::layoutSpines(sizes, 400, t);
    QCOMPARE(l.rowCount, 3);
    QCOMPARE(l.rowStart, (QList<int>{0, 10, 20}));
    QCOMPARE(l.rowOf[9], 0);
    QCOMPARE(l.rowOf[10], 1);
    QCOMPARE(l.contentHeight, 3 * l.rowHeight);
    QCOMPARE(l.rects[0].x(), t.marginLeft);
    QCOMPARE(l.rects[1].x(), t.marginLeft + 30 + t.spineGap);
    QCOMPARE(l.rects[10].x(), t.marginLeft);
    for (int i = 0; i < sizes.size(); ++i) {
      const QRect r = l.rects[i];
      QCOMPARE(r.size(), sizes[i]);
      QCOMPARE(r.bottom() + 1, l.rowTop(l.rowOf[i]) + l.baseLine);  // every book stands on its row's shelf
      QVERIFY(r.right() <= 400 - t.marginRight);
      QVERIFY(r.top() >= l.rowTop(l.rowOf[i]) + t.minGapAbove - 1);  // at least the gap below the shelf above
    }
    // a viewport too narrow for even one spine still puts one in each row
    const shelf::Layout narrow = shelf::layoutSpines(sizes, 10, t);
    QCOMPARE(narrow.rowCount, 25);
    // wider: fewer rows, never overlapping
    const shelf::Layout wide = shelf::layoutSpines(sizes, 2000, t);
    QCOMPARE(wide.rowCount, 1);
    for (int i = 1; i < wide.rects.size(); ++i) {
      QVERIFY(wide.rects[i].left() >= wide.rects[i - 1].right() + t.spineGap);
    }
    QCOMPARE(shelf::layoutSpines({}, 500, t).rowCount, 0);
    QCOMPARE(shelf::layoutSpines({}, 500, t).contentHeight, 0);
    // rows in a vertical span
    QCOMPARE(l.rowsIn(0, 1), (QPair<int, int>(0, 0)));
    QCOMPARE(l.rowsIn(l.rowHeight - 1, l.rowHeight + 1), (QPair<int, int>(0, 1)));
    QCOMPARE(l.rowsIn(0, 100000), (QPair<int, int>(0, 2)));
  }

  void keyboardMovesOverTheGrid() {
    const ShelfTokens& t = shelfTokens("light");
    QList<QSize> sizes;
    for (int i = 0; i < 25; ++i) {
      sizes << QSize(30, 160);
    }
    const shelf::Layout l = shelf::layoutSpines(sizes, 400, t);  // rows of 10, 10, 5
    using shelf::Move;
    QCOMPARE(shelf::moveCursor(l, 3, Move::Right), 4);
    QCOMPARE(shelf::moveCursor(l, 0, Move::Left), 0);
    QCOMPARE(shelf::moveCursor(l, 24, Move::Right), 24);
    QCOMPARE(shelf::moveCursor(l, 9, Move::Right), 10);  // wraps to the next shelf
    QCOMPARE(shelf::moveCursor(l, 3, Move::Down), 13);   // same column one shelf down
    QCOMPARE(shelf::moveCursor(l, 13, Move::Up), 3);
    QCOMPARE(shelf::moveCursor(l, 3, Move::Up), 3);      // top row: stays
    QCOMPARE(shelf::moveCursor(l, 8, Move::Down), 18);
    QCOMPARE(shelf::moveCursor(l, 18, Move::Down), 24);  // the last row has 5: the nearest one
    QCOMPARE(shelf::moveCursor(l, 24, Move::Down), 24);
    QCOMPARE(shelf::moveCursor(l, 12, Move::Home), 0);
    QCOMPARE(shelf::moveCursor(l, 12, Move::End), 24);
    QCOMPARE(shelf::moveCursor(l, 2, Move::PageDown, 1), 12);
    QCOMPARE(shelf::moveCursor(l, 2, Move::PageDown, 9), 22);
    QCOMPARE(shelf::moveCursor(l, 22, Move::PageUp, 1), 12);
    QCOMPARE(shelf::moveCursor(l, -1, Move::Right), 0);  // nothing current yet
    QCOMPARE(shelf::moveCursor(l, -1, Move::End), 24);
    QCOMPARE(shelf::moveCursor(shelf::Layout(), 0, Move::Right), -1);
  }

  // ---------- the view ----------
  void viewPlacesEveryBookAndHitTests() {
    Fx f = makeLibrary(QStringLiteral("view1"), 8);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(520, 520);
    view.show();
    QCOMPARE(view.spineCount(), 8);
    QCOMPARE(view.themeId(), QStringLiteral("light"));
    std::set<int> positions;
    for (int r = 0; r < model.rowCount(); ++r) {
      const int pos = view.positionOfRow(r);
      QVERIFY(pos >= 0 && pos < 8);
      positions.insert(pos);
      QCOMPARE(view.rowAtPosition(pos), r);  // no series here: shelf order is model order
      const QRect rect = view.spineRect(r);
      QVERIFY(view.viewport()->rect().adjusted(0, -400, 0, 400).intersects(rect));
      QCOMPARE(view.indexAt(rect.center()).row(), r);
      QCOMPARE(view.visualRect(model.index(r, 0)), rect);
      QCOMPARE(view.indexAt(rect.topLeft()).row(), r);
    }
    QCOMPARE(int(positions.size()), 8);
    QVERIFY(!view.indexAt(QPoint(1, 1)).isValid());  // the margin
    // the gap between two neighbours is empty
    const QRect a = view.spineRect(0);
    const QRect b = view.spineRect(1);
    if (b.top() == a.top() || view.layout().rowOf[1] == view.layout().rowOf[0]) {
      QVERIFY(!view.indexAt(QPoint(a.right() + 2, a.center().y())).isValid());
    }
    // above a short book there is empty wall
    const QRect shortest = [&] {
      QRect s = view.spineRect(0);
      for (int r = 1; r < 8; ++r) {
        if (view.spineRect(r).height() < s.height() && view.layout().rowOf[view.positionOfRow(r)] == 0) {
          s = view.spineRect(r);
        }
      }
      return s;
    }();
    QVERIFY(!view.indexAt(QPoint(shortest.center().x(), shortest.top() - 3)).isValid());
  }

  void seriesGroupingInTheView() {
    auto lib = std::make_unique<Library>(options(QStringLiteral("series")));
    QVERIFY(lib->open());
    const qint64 p = add(*lib, QStringLiteral("Aaa Plain"), QStringLiteral("X"));
    const qint64 s3 = add(*lib, QStringLiteral("Saga Three"), QStringLiteral("X"), QStringLiteral("Saga"), 3);
    const qint64 q = add(*lib, QStringLiteral("Mmm Plain"), QStringLiteral("X"));
    const qint64 s1 = add(*lib, QStringLiteral("Saga One"), QStringLiteral("X"), QStringLiteral("Saga"), 1);
    const qint64 s2 = add(*lib, QStringLiteral("Saga Two"), QStringLiteral("X"), QStringLiteral("Saga"), 2);
    BookListModel model(lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(900, 400);
    QList<qint64> shelfIds;
    for (int pos = 0; pos < view.spineCount(); ++pos) {
      shelfIds << model.bookIdAt(model.index(view.rowAtPosition(pos), 0));
    }
    // sorted by title: Aaa, Mmm, Saga One, Saga Three, Saga Two; the series stays together, in number order
    QCOMPARE(shelfIds, (QList<qint64>{p, q, s1, s2, s3}));
    Q_UNUSED(s3);
  }

  void hoverPullsTheBookOutAndTipsTellTheStory() {
    Fx f = makeLibrary(QStringLiteral("hover"), 4);
    ReadingState st;
    st.bookId = f.ids[1];
    st.spineHref = QStringLiteral("x");
    st.progress = 0.42;
    f.lib->saveReadingState(st);
    st.bookId = f.ids[2];
    st.progress = 1.0;
    st.finished = true;
    f.lib->saveReadingState(st);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(520, 420);
    view.show();
    QCOMPARE(view.hoveredRow(), -1);
    QCOMPARE(view.hoverAmount(), 0.0);
    const QImage before = view.viewport()->grab().toImage();
    view.setHoveredRow(1);
    QCOMPARE(view.hoveredRow(), 1);
    view.finishHoverAnimation();
    QCOMPARE(view.hoverAmount(), 1.0);
    const QImage hovered = view.viewport()->grab().toImage();
    QVERIFY(before != hovered);  // the book moved
    view.setHoveredRow(-1);
    QCOMPARE(view.viewport()->grab().toImage(), before);  // and goes back
    // animated: it starts at 0 and reaches 1 within the token duration
    view.setHoveredRow(2);
    QCOMPARE(view.hoverAmount(), 0.0);
    QTRY_COMPARE_WITH_TIMEOUT(view.hoverAmount(), 1.0, 1000);

    const QString unread = view.toolTipFor(0);
    QVERIFY(unread.contains(QStringLiteral("Title A")) && unread.contains(QStringLiteral("Author 0")) &&
            unread.contains(QStringLiteral("Not started")));
    QVERIFY(view.toolTipFor(1).contains(QStringLiteral("42% read")));
    QVERIFY(view.toolTipFor(2).contains(QStringLiteral("Finished")));
    QCOMPARE(view.toolTipFor(99), QString());
  }

  void spinesAreCachedAndDeterministic() {
    Fx f = makeLibrary(QStringLiteral("cache"), 6);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(520, 420);
    QCOMPARE(view.cachedSpines(), 0);
    const QPixmap one = view.spinePixmap(2);
    QVERIFY(!one.isNull());
    QCOMPARE(view.cachedSpines(), 1);
    QCOMPARE(view.spinePixmap(2).toImage(), one.toImage());  // from the cache, identical
    QCOMPARE(view.cachedSpines(), 1);
    // the spine is at least as big as the layout says, plus its shadow margin
    const QSize logical = one.size() / one.devicePixelRatio();
    QVERIFY(logical.width() > view.spineRect(2).width());
    QVERIFY(logical.height() > view.spineRect(2).height());
    // a second view of the same data draws the same pixels
    SpineShelfView other;
    other.setModel(&model);
    QCOMPARE(other.spinePixmap(2).toImage(), one.toImage());
    // switching theme redraws with the new colours
    view.setThemeId(QStringLiteral("dark"));
    QCOMPARE(view.themeId(), QStringLiteral("dark"));
    QCOMPARE(view.cachedSpines(), 0);
    QVERIFY(view.spinePixmap(2).toImage() != one.toImage());
    QVERIFY(view.spinePixmap(99).isNull());
  }

  void everyProgressStateDrawsDifferently() {
    Fx f = makeLibrary(QStringLiteral("states"), 3);
    for (int i : {1, 2}) {
      ReadingState st;
      st.bookId = f.ids[i];
      st.spineHref = QStringLiteral("x");
      st.progress = i == 1 ? 0.5 : 1.0;
      st.finished = i == 2;
      f.lib->saveReadingState(st);
    }
    // identical looks apart from progress: same size and colour for the three
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    const ShelfTokens& t = view.tokens();
    auto barPixels = [&](int row, double xFraction) {
      const QImage img = view.spinePixmap(row).toImage();
      const qreal dpr = view.spinePixmap(row).devicePixelRatio();
      const QRect r = view.spineRect(row);
      Q_UNUSED(r);
      const QSize logical = img.size() / dpr;
      const int y = int((logical.height() - 8 /*bottom margin*/ - 1) * dpr);
      const int x = int((2 + shelf::spineWidth(model.books()[row], t) * xFraction) * dpr);
      return img.pixelColor(x, y);
    };
    const QColor accent = t.progressFill;
    auto isGreen = [&](const QColor& c) { return std::abs(c.green() - accent.green()) < 30 && c.red() < 60; };
    QVERIFY(!isGreen(barPixels(0, 0.25)));  // unread: no bar
    QVERIFY(!isGreen(barPixels(0, 0.75)));
    QVERIFY(isGreen(barPixels(1, 0.25)));   // half read: the first half is filled ...
    QVERIFY(!isGreen(barPixels(1, 0.85)));  // ... the rest is only the dark track
    QVERIFY(isGreen(barPixels(2, 0.25)));   // finished: all filled
    QVERIFY(isGreen(barPixels(2, 0.85)));
  }

  void keyboardSelectionAndActivationMatchTheOtherViews() {
    Fx f = makeLibrary(QStringLiteral("keys"), 12);
    LibraryWidget w(f.lib.get());
    w.resize(1000, 700);
    w.show();
    w.reload();
    w.setViewMode(LibraryWidget::ViewMode::Shelf);
    SpineShelfView* shelfView = w.spineShelfView();
    QCOMPARE(w.currentView(), static_cast<QAbstractItemView*>(shelfView));
    QCOMPARE(w.viewMode(), LibraryWidget::ViewMode::Shelf);
    QCOMPARE(shelfView->spineCount(), 12);
    QVERIFY(QTest::qWaitFor([&] { return shelfView->viewport()->width() > 100; }));
    QSignalSpy opened(&w, &LibraryWidget::openBookRequested);

    // click selects one; Ctrl+click adds; shift+click selects the span (as in the grid)
    auto click = [&](int row, Qt::KeyboardModifiers mod = Qt::NoModifier) {
      QTest::mouseClick(shelfView->viewport(), Qt::LeftButton, mod, shelfView->spineRect(row).center());
    };
    click(2);
    QCOMPARE(w.selectedBookIds(), (QList<qint64>{w.model()->bookIdAt(w.model()->index(2, 0))}));
    QCOMPARE(w.currentBookId(), w.model()->bookIdAt(w.model()->index(2, 0)));
    click(5, Qt::ControlModifier);
    QCOMPARE(w.selectedBookIds().size(), 2);
    click(5, Qt::ControlModifier);  // toggles it off
    QCOMPARE(w.selectedBookIds().size(), 1);
    click(7, Qt::ControlModifier);
    click(9, Qt::ControlModifier);
    QCOMPARE(w.selectedBookIds().size(), 3);
    click(4);  // a plain click replaces the selection
    QCOMPARE(w.selectedBookIds().size(), 1);

    // arrows move the current book along the shelf; Home/End jump
    shelfView->setCurrentIndex(w.model()->index(0, 0));
    QTest::keyClick(shelfView, Qt::Key_Right);
    QCOMPARE(shelfView->currentIndex().row(), shelfView->rowAtPosition(1));
    QTest::keyClick(shelfView, Qt::Key_Left);
    QCOMPARE(shelfView->currentIndex().row(), shelfView->rowAtPosition(0));
    QTest::keyClick(shelfView, Qt::Key_End);
    QCOMPARE(shelfView->currentIndex().row(), shelfView->rowAtPosition(11));
    QTest::keyClick(shelfView, Qt::Key_Home);
    QCOMPARE(shelfView->currentIndex().row(), shelfView->rowAtPosition(0));
    QCOMPARE(w.selectedBookIds().size(), 1);
    QTest::keyClick(shelfView, Qt::Key_Right, Qt::ShiftModifier);  // extends
    QTest::keyClick(shelfView, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(w.selectedBookIds().size(), 3);
    QTest::keyClick(shelfView, Qt::Key_A, Qt::ControlModifier);  // select all
    QCOMPARE(w.selectedBookIds().size(), 12);
    // Down reaches the next shelf row when there is one
    if (shelfView->layout().rowCount > 1) {
      shelfView->setCurrentIndex(w.model()->index(shelfView->rowAtPosition(0), 0));
      QTest::keyClick(shelfView, Qt::Key_Down);
      QCOMPARE(shelfView->layout().rowOf[shelfView->positionOfRow(shelfView->currentIndex().row())], 1);
    }

    // double-click and Enter open the book, as in the grid and the list
    shelfView->setCurrentIndex(w.model()->index(3, 0));
    {
      // a real double-click arrives as press, release, double-click, release
      const QPoint at = shelfView->spineRect(3).center();
      QTest::mousePress(shelfView->viewport(), Qt::LeftButton, Qt::NoModifier, at);
      QTest::mouseRelease(shelfView->viewport(), Qt::LeftButton, Qt::NoModifier, at);
      QTest::mouseDClick(shelfView->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    }
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.last().at(0).toLongLong(), w.model()->bookIdAt(w.model()->index(3, 0)));
    shelfView->setCurrentIndex(w.model()->index(6, 0));
    QTest::keyClick(shelfView, Qt::Key_Return);
    QCOMPARE(opened.size(), 2);
    QCOMPARE(opened.last().at(0).toLongLong(), w.model()->bookIdAt(w.model()->index(6, 0)));

    // the same gestures in the grid give the same answers
    w.setViewMode(LibraryWidget::ViewMode::Grid);
    QListView* grid = w.gridView();
    QVERIFY(QTest::qWaitFor([&] { return grid->viewport()->width() > 100; }));
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, grid->visualRect(w.model()->index(2, 0)).center());
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::ControlModifier, grid->visualRect(w.model()->index(7, 0)).center());
    QCOMPARE(w.selectedBookIds().size(), 2);
    opened.clear();
    grid->setCurrentIndex(w.model()->index(3, 0));
    QTest::keyClick(grid, Qt::Key_Return);  // (the grid's double-click goes through the same activated() signal)
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.last().at(0).toLongLong(), w.model()->bookIdAt(w.model()->index(3, 0)));
  }

  void contextMenuIsTheSameAsInTheOtherViews() {
    Fx f = makeLibrary(QStringLiteral("menu"), 6);
    LibraryWidget w(f.lib.get());
    w.resize(1000, 700);
    w.show();
    w.reload();
    auto popupTexts = [&](QAbstractItemView* view, const QPoint& at) {
      QStringList texts;
      QTimer::singleShot(150, &w, [&] {
        if (auto* m = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
          for (QAction* a : m->actions()) {
            texts << (a->isSeparator() ? QStringLiteral("-") : a->text());
          }
          m->close();
        }
      });
      QMetaObject::invokeMethod(view, "customContextMenuRequested", Q_ARG(QPoint, at));
      return texts;
    };
    const QModelIndex r1 = w.model()->index(1, 0);
    const QModelIndex r3 = w.model()->index(3, 0);

    w.setViewMode(LibraryWidget::ViewMode::Grid);
    QListView* grid = w.gridView();
    QVERIFY(QTest::qWaitFor([&] { return grid->viewport()->width() > 100; }));
    grid->setCurrentIndex(r1);
    const QStringList gridOne = popupTexts(grid, grid->visualRect(r1).center());
    QVERIFY(gridOne.size() > 3);
    grid->selectionModel()->select(r3, QItemSelectionModel::Select);
    const QStringList gridTwo = popupTexts(grid, grid->visualRect(r3).center());
    const QList<qint64> gridIds = w.selectedBookIds();
    QCOMPARE(gridIds.size(), 2);

    w.setViewMode(LibraryWidget::ViewMode::Shelf);
    SpineShelfView* sv = w.spineShelfView();
    QVERIFY(QTest::qWaitFor([&] { return sv->viewport()->width() > 100; }));
    sv->setCurrentIndex(r1);
    const QStringList shelfOne = popupTexts(sv, sv->spineRect(1).center());
    QCOMPARE(shelfOne, gridOne);
    sv->selectionModel()->select(r3, QItemSelectionModel::Select);
    const QStringList shelfTwo = popupTexts(sv, sv->spineRect(3).center());
    QCOMPARE(shelfTwo, gridTwo);
    const QList<qint64> shelfIds = w.selectedBookIds();
    QCOMPARE(QSet<qint64>(shelfIds.begin(), shelfIds.end()), QSet<qint64>(gridIds.begin(), gridIds.end()));
    // right-click on a book that is not selected selects just that one
    sv->clearSelection();
    popupTexts(sv, sv->spineRect(4).center());
    QCOMPARE(w.selectedBookIds(), (QList<qint64>{w.model()->bookIdAt(w.model()->index(4, 0))}));
  }

  void viewScrollsAndFollowsTheCurrentBook() {
    Fx f = makeLibrary(QStringLiteral("scroll"), 40);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(420, 330);
    view.show();
    QVERIFY(view.layout().rowCount > 3);
    QVERIFY(view.verticalScrollBar()->maximum() > 0);
    const int last = view.rowAtPosition(view.spineCount() - 1);
    view.scrollTo(model.index(last, 0));
    QVERIFY(view.verticalScrollBar()->value() > 0);
    QVERIFY(view.viewport()->rect().intersects(view.spineRect(last)));
    view.scrollTo(model.index(view.rowAtPosition(0), 0));
    QCOMPARE(view.verticalScrollBar()->value(), 0);
    // a narrower view wraps into more rows
    const int rows = view.layout().rowCount;
    view.resize(300, 330);
    QVERIFY(view.layout().rowCount > rows);
    // a reload keeps it consistent
    model.reload();
    QCOMPARE(view.spineCount(), 40);
  }

  // ---------- 5,000 books ----------
  void benchmarkFiveThousandBooks() {
    const QString name = QStringLiteral("bench");
    auto lib = std::make_unique<Library>(options(name));
    QVERIFY(lib->open());
    const int n = 5000;
    {
      // Seed the rows directly: importing 5,000 real ePubs would take minutes and measure the importer.
      const QString conn = QStringLiteral("bench-seed");
      {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(dir_.filePath(name + QStringLiteral("/library.db")));
        QVERIFY(db.open());
        QVERIFY(QSqlQuery(db).exec(QStringLiteral("BEGIN")));
        QSqlQuery q(db);
        QVERIFY(q.prepare(QStringLiteral(
            "INSERT INTO books (uuid, content_hash, file_path, title, sort_title, author, sort_author, added_at, series, "
            "sort_series, series_index, word_count, size) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)")));
        QRandomGenerator rng(5000);
        for (int i = 0; i < n; ++i) {
          const bool inSeries = i % 9 == 0;
          q.addBindValue(QStringLiteral("uuid-%1").arg(i));
          q.addBindValue(QStringLiteral("hash-%1").arg(i));
          q.addBindValue(QStringLiteral("/nonexistent/%1.epub").arg(i));
          q.addBindValue(QStringLiteral("Synthetic book number %1 with a title of some length").arg(i));
          q.addBindValue(QStringLiteral("synthetic book number %1").arg(i, 5, 10, QLatin1Char('0')));
          q.addBindValue(QStringLiteral("Author %1").arg(i % 400));
          q.addBindValue(QStringLiteral("author %1").arg(i % 400, 4, 10, QLatin1Char('0')));
          q.addBindValue(qint64(1'700'000'000'000) + i);
          q.addBindValue(inSeries ? QStringLiteral("Series %1").arg(i / 90) : QStringLiteral(""));
          q.addBindValue(inSeries ? QStringLiteral("series %1").arg(i / 90) : QStringLiteral(""));
          q.addBindValue(inSeries ? QVariant(double(i % 5 + 1)) : QVariant());
          q.addBindValue(qint64(8000 + rng.bounded(300000)));
          q.addBindValue(qint64(200000));
          QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
        }
        QVERIFY(QSqlQuery(db).exec(QStringLiteral("COMMIT")));
        db.close();
      }
      QSqlDatabase::removeDatabase(conn);
    }
    QElapsedTimer t;
    t.start();
    auto lap = [&t] {
      const double ms = double(t.nsecsElapsed()) / 1e6;
      t.restart();
      return ms;
    };
    BookListModel model(lib.get());
    model.reload();
    const double loadMs = lap();
    QCOMPARE(model.rowCount(), n);

    SpineShelfView view;
    view.resize(1200, 800);
    view.setModel(&model);
    view.show();
    const double setupMs = lap();
    QVERIFY(view.layout().rowCount > 50);
    QCOMPARE(view.spineCount(), n);

    view.viewport()->grab();  // first paint: only the visible rows are drawn
    const double coldMs = lap();
    const int visibleCached = view.cachedSpines();
    QVERIFY2(visibleCached > 0 && visibleCached < 400, qPrintable(QString::number(visibleCached)));
    view.viewport()->grab();
    const double warmMs = lap();

    // scroll through the entire library, painting each screenful
    QScrollBar* bar = view.verticalScrollBar();
    int frames = 0;
    for (int y = 0; y <= bar->maximum(); y += 300) {
      bar->setValue(y);
      view.viewport()->grab();
      ++frames;
    }
    const double scrollMs = lap();
    QVERIFY2(view.cachedSpines() <= 900, qPrintable(QString::number(view.cachedSpines())));  // the cache is bounded

    // a resize re-wraps all 5,000 spines
    const int rowsBefore = view.layout().rowCount;
    lap();
    view.resize(700, 800);
    const double resizeMs = lap();
    QVERIFY(view.layout().rowCount > rowsBefore);  // a narrower shelf wraps into more rows
    QCOMPARE(view.spineCount(), n);
    // hit testing deep in the library
    bar->setValue(bar->maximum() / 2);
    int hits = 0;
    lap();
    for (int x = 0; x < 1200; x += 3) {
      for (int y = 0; y < 800; y += 20) {
        hits += view.indexAt(QPoint(x, y)).isValid() ? 1 : 0;
      }
    }
    const double hitMs = lap();
    QVERIFY(hits > 100);

    qInfo().noquote() << QStringLiteral("SHELF BENCHMARK %1 books: model load %2 ms, view setup+layout %3 ms, first paint %4 ms "
                                        "(%5 spines drawn), repaint %6 ms, full scroll %7 frames in %8 ms (%9 ms/frame, "
                                        "%10 spines cached), relayout on resize %11 ms, %12 hit tests %13 ms, %14 shelf rows")
                             .arg(n).arg(loadMs, 0, 'f', 1).arg(setupMs, 0, 'f', 2).arg(coldMs, 0, 'f', 1).arg(visibleCached)
                             .arg(warmMs, 0, 'f', 1).arg(frames).arg(scrollMs, 0, 'f', 0)
                             .arg(frames ? scrollMs / frames : 0.0, 0, 'f', 1).arg(view.cachedSpines()).arg(resizeMs, 0, 'f', 2)
                             .arg(400 * 40).arg(hitMs, 0, 'f', 2).arg(view.layout().rowCount);
    // generous bounds (a slow CI box is fine); the point is "not seconds, not per-book widgets"
    QVERIFY2(setupMs < 1500, qPrintable(QString::number(setupMs)));
    QVERIFY2(coldMs < 1500, qPrintable(QString::number(coldMs)));
    QVERIFY2(warmMs < 400, qPrintable(QString::number(warmMs)));
    QVERIFY2(resizeMs < 1500, qPrintable(QString::number(resizeMs)));
    QVERIFY2(frames == 0 || scrollMs / frames < 400, qPrintable(QString::number(scrollMs)));
  }
};

QTEST_MAIN(TstShelf)
#include "tst_shelf.moc"
