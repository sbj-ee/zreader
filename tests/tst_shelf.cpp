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

#include <algorithm>
#include <cmath>
#include <map>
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
  static QStringList hexes(const QList<QColor>& colors) {
    QStringList out;
    for (const QColor& c : colors) {
      out << c.name().toUpper();
    }
    return out;
  }

  void everyThemeHasTokensFromTheSpec() {
    for (const char* id : {"light", "sepia", "dark", "zterminal"}) {
      const ShelfTokens& t = shelfTokens(id);
      QCOMPARE(t.themeId, QLatin1String(id));
      QVERIFY(t.spines.size() >= 6);
      // never pure black or white
      QList<QColor> all = t.spines;
      all << t.appBackground << t.panelTop << t.panelBottom << t.uprightFace << t.boardTopSurface << t.boardFrontColor
          << t.boardBottomEdge << t.gold << t.progressFill << t.tipBackground << t.tipText << t.emptyText << t.labelPanel;
      for (const QColor& c : std::as_const(all)) {
        if (c.alpha() == 0) {
          continue;
        }
        QVERIFY2(!pureBlackOrWhite(c), qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(id), c.name())));
      }
      // geometry and motion are the same in every theme (spec section 1)
      QCOMPARE(t.uprightWidth, 28);
      QCOMPARE(t.bayMin, 480);
      QCOMPARE(t.bayMax, 560);
      QCOMPARE(t.progressBar, 3);
      QCOMPARE(t.finishedBand, 4);
      QCOMPARE(t.hoverLift, 8);
      QCOMPARE(t.hoverMs, 140);
      QCOMPARE(t.widthMin, 20);
      QCOMPARE(t.widthMax, 52);
      QCOMPARE(t.heightSteps.size(), 5);
      QCOMPARE(t.letterPx, 12);
    }
    QCOMPARE(shelfTokens("nope").themeId, QStringLiteral("light"));  // unknown: light
  }

  void perThemePalettesAreTheSpecHexes() {
    const ShelfTokens& light = shelfTokens("light");
    QCOMPARE(hexes(light.spines), (QStringList{"#B88458", "#9E6238", "#C99C6A", "#5E3A22", "#7B4A2B",
                                               "#6A2A28", "#D8C494", "#6B5A36", "#9C5A36", "#4A2E1C"}));
    QCOMPARE(light.gold, QColor(QStringLiteral("#D4AE55")));
    QCOMPARE(light.uprightFace, QColor(QStringLiteral("#6B4630")));
    QCOMPARE(light.uprightHighlight, QColor(QStringLiteral("#8A5E3A")));
    QCOMPARE(light.boardTopSurface, QColor(QStringLiteral("#7A5233")));
    QCOMPARE(light.boardFrontColor, QColor(QStringLiteral("#5A3A22")));
    QCOMPARE(light.panelTop, QColor(QStringLiteral("#4A3222")));
    QCOMPARE(light.panelBottom, QColor(QStringLiteral("#5A3E2A")));
    QCOMPARE(light.appBackground, QColor(QStringLiteral("#EFE6D2")));
    QCOMPARE(light.rowLetter.name().toUpper(), QStringLiteral("#E3C878"));
    QCOMPARE(light.topLight, QColor(255, 196, 110, 51));
    QCOMPARE(light.vignette, 0.18);
    QCOMPARE(light.vellumIndex, 6);

    const ShelfTokens& sepia = shelfTokens("sepia");
    QCOMPARE(hexes(sepia.spines), (QStringList{"#A3825A", "#85583A", "#AD8C62", "#51361F", "#66432A",
                                               "#55302A", "#CDBA8E", "#5F5233", "#84533A", "#3F2B1B"}));
    QCOMPARE(sepia.gold, QColor(QStringLiteral("#BE9B4E")));
    QCOMPARE(sepia.uprightFace, QColor(QStringLiteral("#5A3A22")));
    QCOMPARE(sepia.boardTopSurface, QColor(QStringLiteral("#5F3E24")));
    QCOMPARE(sepia.boardFrontColor, QColor(QStringLiteral("#402614")));
    QCOMPARE(sepia.panelTop, QColor(QStringLiteral("#3E2817")));
    QCOMPARE(sepia.panelBottom, QColor(QStringLiteral("#4C321D")));
    QCOMPARE(sepia.appBackground, QColor(QStringLiteral("#E2D2AC")));

    const ShelfTokens& dark = shelfTokens("dark");
    QCOMPARE(hexes(dark.spines), (QStringList{"#8A5F3B", "#70431F", "#94704A", "#3E2414", "#55311A",
                                              "#471B19", "#A8956C", "#4A3C22", "#6F3A21", "#2B1A0F"}));
    QCOMPARE(dark.gold, QColor(QStringLiteral("#B8933F")));
    QCOMPARE(dark.titleOnVellum, QColor(QStringLiteral("#4A3312")));
    QCOMPARE(dark.rowLetter.name().toUpper(), QStringLiteral("#D9B860"));
    QCOMPARE(dark.uprightFace, QColor(QStringLiteral("#2A180D")));
    QCOMPARE(dark.uprightHighlight, QColor(QStringLiteral("#4A2E1A")));
    QCOMPARE(dark.boardTopSurface, QColor(QStringLiteral("#3A2212")));
    QCOMPARE(dark.boardFrontColor, QColor(QStringLiteral("#26150A")));
    QCOMPARE(dark.panelTop, QColor(QStringLiteral("#130B06")));
    QCOMPARE(dark.panelBottom, QColor(QStringLiteral("#1C110A")));
    QCOMPARE(dark.vignette, 0.45);
    QCOMPARE(dark.appBackground, QColor(QStringLiteral("#130B06")));

    // what every wood theme shares from the spec's "Library" base: 10 colours, the label panel, the Atlas bronze, the tip card
    for (const ShelfTokens* t : {&light, &sepia, &dark}) {
      QCOMPARE(t->spines.size(), 10);
      QVERIFY(t->wood && t->props);
      QCOMPARE(t->labelPanel, QColor(QStringLiteral("#2E1A0E")));
      QCOMPARE(t->bronze, QColor(QStringLiteral("#7A5A2E")));
      QCOMPARE(t->bronzeHighlight, QColor(QStringLiteral("#B08A4A")));
      QCOMPARE(t->bronzeShadow, QColor(QStringLiteral("#2E1F0E")));
      QCOMPARE(t->pedestal, QColor(QStringLiteral("#2E1A0E")));
      QCOMPARE(t->tipBackground, QColor(QStringLiteral("#2A180D")));
      QCOMPARE(t->tipText, QColor(QStringLiteral("#EAD9A8")));
      QCOMPARE(t->progressFill, t->gold);  // gold bars ...
      QVERIFY(t->progressFill != QColor(QStringLiteral("#00CD00")));  // ... never the family green
    }
    QCOMPARE(light.titleOnVellum, QColor(QStringLiteral("#6B4A1C")));
    QCOMPARE(light.gold.name().toUpper(), QStringLiteral("#D4AE55"));

    // zterminal: flat dark slabs, green outlines, no wood, leather, gold, amber or props
    const ShelfTokens& z = shelfTokens("zterminal");
    QVERIFY(!z.wood);
    QVERIFY(!z.props);
    QVERIFY(z.monospace);
    QCOMPARE(hexes(z.spines), (QStringList{"#141B24", "#1C2733", "#162A1E", "#1F2A36", "#1A2430", "#1B3326"}));
    QCOMPARE(z.progressFill, QColor(QStringLiteral("#00CD00")));  // green is for zterminal only
    QCOMPARE(z.selectionOutline, QColor(QStringLiteral("#00CD00")));
    QCOMPARE(z.appBackground, QColor(QStringLiteral("#0D1117")));
    QCOMPARE(z.uprightFace, QColor(QStringLiteral("#10161E")));
    QCOMPARE(z.boardTopSurface, QColor(QStringLiteral("#1B2230")));
    QCOMPARE(z.boardFrontColor, QColor(QStringLiteral("#0A0E11")));
    QCOMPARE(z.panelTop, QColor(QStringLiteral("#0A0E11")));
    QCOMPARE(z.panelBottom, QColor(QStringLiteral("#0D1117")));
    QCOMPARE(z.grainAlpha, 0.0);
    QCOMPARE(z.labelPercent, 0);
    QCOMPARE(z.bandLine.alpha(), 128);  // rgba(0,205,0,.5)
    QCOMPARE(z.spineOutline.alpha(), 89);
    QVERIFY(z.titleUppercase);
    // and no green anywhere in the wood themes
    for (const ShelfTokens* t : {&light, &sepia, &dark}) {
      for (const QColor& c : {t->gold, t->progressFill, t->selectionOutline, t->rowLetter, t->topLight, t->boardHighlight}) {
        QVERIFY2(!(c.green() > c.red() && c.green() > c.blue()), qPrintable(c.name()));
      }
    }
  }

  // ---------- spine width, height, colour, wear ----------
  void widthFollowsLengthAndIsClamped() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(shelf::spineWidth(book(1, 300 * 200), t), 20 + 11);  // 200 pages: 20 + 200/18
    QCOMPARE(shelf::spineWidth(book(1, 3000), t), 20);           // tiny: the minimum
    QCOMPARE(shelf::spineWidth(book(1, 300 * 576), t), 52);      // exactly the maximum (20 + 576/18)
    QCOMPARE(shelf::spineWidth(book(1, 300 * 5000), t), 52);     // huge: clamped
    int last = 0;
    for (qint64 words = 0; words <= 400000; words += 20000) {
      const int w = shelf::spineWidth(book(1, words + 1), t);
      QVERIFY(w >= 20 && w <= 52);
      QVERIFY(w >= last);  // longer books are never thinner
      last = w;
    }
    // not measured yet: falls back to the file size, and a book with nothing at all gets a default
    QCOMPARE(shelf::spineWidth(book(1, 0, 6 * 300 * 200), t), 20 + 11);
    const int dflt = shelf::spineWidth(book(1, 0, 0), t);
    QVERIFY(dflt >= 20 && dflt <= 52);
  }

  // Designer v2.1 change 7: rows looked too even (a shelf's worth of neighbours spreads over at least four steps, every
  // step is used about equally). 0.3.0: the steps are now 78 %..100 % of a 256 px spine, so books fill the shelf.
  void heightsVaryAcrossTheFiveSteps() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(t.heightSteps.size(), 5);
    QCOMPARE(t.heightSteps.first(), 0.78);
    QCOMPARE(t.heightSteps.last(), 1.0);
    const int maxH = shelf::spineMaxHeight(t, 280);
    QCOMPARE(maxH, 256);
    QCOMPARE(shelf::spineHeight(book(1, 0, 0), t, 280) > 0, true);
    std::map<int, int> count;
    for (qint64 id = 1; id <= 5000; ++id) {
      ++count[shelf::spineHeight(book(id, 50000), t, 280)];
    }
    QCOMPARE(int(count.size()), 5);
    QCOMPARE(count.begin()->first, int(std::lround(maxH * 0.78)));  // 200 px of 256
    for (const auto& kv : count) {
      QVERIFY2(kv.second > 800 && kv.second < 1200, qPrintable(QString::number(kv.first)));  // about a fifth each
    }
    // any shelf-sized run of books (30 in a row) shows at least four different heights and a 30 px spread
    for (qint64 start = 1; start < 600; start += 7) {
      std::set<int> seen;
      for (qint64 id = start; id < start + 30; ++id) {
        seen.insert(shelf::spineHeight(book(id, 50000), t, 280));
      }
      QVERIFY2(seen.size() >= 4, qPrintable(QString::number(start)));
      QVERIFY2(*seen.rbegin() - *seen.begin() >= 30, qPrintable(QString::number(start)));
    }
  }

  // Designer v2.1 change 7: about 40 % of books carry a label panel (hash of the id), also within one shelf, the
  // zterminal theme none, and the same book always the same answer.
  void aboutFortyPercentOfSpinesGetALabelPanel() {
    const ShelfTokens& light = shelfTokens("light");
    int all = 0;
    for (qint64 id = 1; id <= 4000; ++id) {
      all += shelf::wearFor(id, light).labelPanel ? 1 : 0;
      QCOMPARE(shelf::wearFor(id, light).labelPanel, shelf::wearFor(id, shelfTokens("dark")).labelPanel);
    }
    QVERIFY2(all > 4000 * 0.37 && all < 4000 * 0.43, qPrintable(QString::number(all)));
    // a run of 30 books (one shelf) is never nearly all panels, and never none
    int worstHigh = 0;
    int worstLow = 30;
    for (qint64 start = 1; start < 3000; start += 11) {
      int n = 0;
      for (qint64 id = start; id < start + 30; ++id) {
        n += shelf::wearFor(id, light).labelPanel ? 1 : 0;
      }
      worstHigh = std::max(worstHigh, n);
      worstLow = std::min(worstLow, n);
    }
    QVERIFY2(worstHigh <= 21, qPrintable(QString::number(worstHigh)));  // 70 %
    QVERIFY2(worstLow >= 3, qPrintable(QString::number(worstLow)));
    for (qint64 id = 1; id <= 200; ++id) {
      QVERIFY(!shelf::wearFor(id, shelfTokens("zterminal")).labelPanel);
    }
  }

  void heightIsOneOfFiveStepsAndDeterministic() {
    const ShelfTokens& t = shelfTokens("light");
    for (int rowHeight : {280, 260, 240}) {
      const int maxH = rowHeight - 6 - 12 - 6;  // the opening above the board less the headroom
      QCOMPARE(shelf::spineMaxHeight(t, rowHeight), maxH);
      std::set<int> seen;
      for (qint64 id = 1; id <= 2000; ++id) {
        const int h = shelf::spineHeight(book(id, 50000), t, rowHeight);
        QVERIFY(h >= int(std::lround(maxH * 0.78)) && h <= maxH);  // 78 %..100 % of the row's opening
        QCOMPARE(h, shelf::spineHeight(book(id, 50000), t, rowHeight));  // same book, same height
        seen.insert(h);
      }
      QCOMPARE(int(seen.size()), 5);  // five discrete steps
      QCOMPARE(*seen.rbegin(), maxH);
      QCOMPARE(shelf::spineHeight(book(7, 0, 0), t, rowHeight), shelf::spineHeight(book(8, 0, 0), t, rowHeight));  // nothing to measure
    }
    QCOMPARE(shelf::spineMaxHeight(t, 280), 256);
    QCOMPARE(shelf::spineHeight(book(1, 50000), t), shelf::spineHeight(book(1, 50000), t, 280));
    for (qint64 id = 1; id <= 500; ++id) {
      const int g = shelf::gapAfter(id, t);
      QVERIFY(g == 0 || g == 1);
      QCOMPARE(g, shelf::gapAfter(id, t));
    }
  }

  // ---------- 0.3.0: books stand at least twice as tall as in 0.2.0 ----------
  // What 0.2.0 did, kept here as the yardstick: rows of 120-150 px (as the window allowed), the tallest spine the row
  // less 24 px (126 at most), five steps of 62 %..100 %.
  static int oldRowHeight(int viewportHeight) {
    const int rows = std::clamp((viewportHeight + 149) / 150, 4, 6);
    return std::clamp(viewportHeight / rows / 10 * 10, 120, 150);
  }
  static int oldSpineHeight(int step, int rowHeight) {
    static const double steps[5] = {0.62, 0.715, 0.81, 0.905, 1.0};
    return int(std::lround((rowHeight - 24) * steps[step]));
  }

  void spinesAreAtLeastTwiceAsTallAsBefore() {
    const ShelfTokens& t = shelfTokens("light");
    // the same book, the same step, in a full row (150 px before, 280 now): at least double, never past the row's opening
    for (qint64 id = 1; id <= 5000; ++id) {
      const BookRecord b = book(id, 50000);
      const int step = shelf::heightStep(b, t);
      const int before = oldSpineHeight(step, 150);
      const int now = shelf::spineHeight(b, t, 280);
      QVERIFY2(now >= 2 * before, qPrintable(QStringLiteral("book %1: %2 -> %3").arg(id).arg(before).arg(now)));
      QVERIFY(now <= shelf::spineMaxHeight(t, 280));
    }
    QVERIFY(shelf::spineMaxHeight(t, 280) >= 2 * 126);  // the tallest: 256 against 126
    // ... and at every window height, against the rows the 0.2.0 wall had at that same height
    for (int vh = 0; vh <= 3000; vh += 3) {
      const int rowNow = shelf::wallGeometry(1280, vh, t).rowHeight;
      const int rowOld = oldRowHeight(vh);
      QVERIFY2(shelf::spineMaxHeight(t, rowNow) >= 2 * (rowOld - 24), qPrintable(QString::number(vh)));
      for (int step = 0; step < 5; ++step) {
        const int now = int(std::lround(shelf::spineMaxHeight(t, rowNow) * t.heightSteps.value(step)));
        QVERIFY2(now >= 2 * oldSpineHeight(step, rowOld), qPrintable(QStringLiteral("%1 px, step %2").arg(vh).arg(step)));
      }
    }
  }

  void spineHeightsVarySlightlyAndDeterministically() {
    const ShelfTokens& t = shelfTokens("light");
    const int maxH = shelf::spineMaxHeight(t, 280);
    int lowest = maxH;
    int highest = 0;
    for (qint64 id = 1; id <= 3000; ++id) {
      const int h = shelf::spineHeight(book(id, 50000), t, 280);
      // the same book always gets the same height: on a second call, in another theme, whatever its length or neighbours
      QCOMPARE(h, shelf::spineHeight(book(id, 50000), t, 280));
      QCOMPARE(h, shelf::spineHeight(book(id, 50000), shelfTokens("dark"), 280));
      QCOMPARE(h, shelf::spineHeight(book(id, 50000), shelfTokens("sepia"), 280));
      QCOMPARE(h, shelf::spineHeight(book(id, 450000), t, 280));
      lowest = std::min(lowest, h);
      highest = std::max(highest, h);
      QVERIFY(h >= int(std::lround(0.78 * maxH)) && h <= maxH);  // bounds: books fill 78 %..100 % of the opening
    }
    QCOMPARE(highest, maxH);
    QCOMPARE(lowest, 200);
    QVERIFY(double(highest) / lowest < 1.3);  // "slightly": the shortest book is within 22 % of the tallest
    QVERIFY(highest - lowest >= 50);           // yet the row is visibly uneven
    for (const char* id : {"light", "sepia", "dark", "zterminal"}) {
      QCOMPARE(shelfTokens(id).heightSteps, t.heightSteps);
    }
    // the tokens' own ordering: ascending, inside (0, 1]
    for (int i = 1; i < t.heightSteps.size(); ++i) {
      QVERIFY(t.heightSteps[i] > t.heightSteps[i - 1]);
    }
    QVERIFY(t.heightSteps.first() >= 0.75 && t.heightSteps.last() == 1.0);
  }

  void spineProportionsLookLikeBooks() {
    const ShelfTokens& t = shelfTokens("light");
    for (qint64 words = 5000; words <= 700000; words += 5000) {
      for (qint64 id : {1, 2, 3, 4, 5, 6, 7}) {
        const BookRecord b = book(id, words);
        const double w = shelf::spineWidth(b, t);
        const double h = shelf::spineHeight(b, t, 280);
        QVERIFY(w >= 20 && w <= 52);
        const double ratio = h / w;
        QVERIFY2(ratio >= 3.8 && ratio <= 13.0, qPrintable(QStringLiteral("%1 words: %2").arg(words).arg(ratio)));
      }
    }
    // a 300-page book (90,000 words) is a believable 37 px wide on a 256 px spine: about 7:1
    const double r = double(shelf::spineHeight(book(1, 90000), t, 280)) / shelf::spineWidth(book(1, 90000), t);
    QVERIFY(r > 5.0 && r < 8.5);
    // the stamped type is bigger than before, and the author line appears on nearly every spine
    QVERIFY(t.titlePx >= 13 && t.authorPx >= 9);
    QVERIFY(shelf::showsAuthor(shelf::spineWidth(book(1, 90000), t), t));
  }

  // The books stand ON the board: bottoms on the shelf's base line, tops under the shelf above with the headroom left,
  // at every window size and library size, and the shelf row itself grew to fit.
  void tallSpinesStandOnTheShelfAndNeverClip() {
    for (const char* theme : {"light", "zterminal"}) {
      const ShelfTokens& t = shelfTokens(theme);
      for (int w : {300, 700, 1100, 1920}) {
        for (int h : {100, 440, 520, 700, 800, 1000, 1500}) {
          const shelf::WallGeometry g = shelf::wallGeometry(w, h, t);
          const QList<shelf::SpineSpec> specs = specsFor(120, t, g.rowHeight);
          const shelf::Layout l = shelf::layoutSpines(specs, w, h, t);
          QCOMPARE(l.rowHeight, g.rowHeight);
          QVERIFY(l.clearHeight >= shelf::spineMaxHeight(t, g.rowHeight) + t.headroom);  // the opening holds the tallest + headroom
          for (int i = 0; i < l.rects.size(); ++i) {
            const QRect& r = l.rects[i];
            const int top = l.rowTop(l.rowOf[i]);
            const QString what = QStringLiteral("%1 %2x%3 book %4").arg(QLatin1String(theme)).arg(w).arg(h).arg(i);
            QVERIFY2(r.height() >= int(std::lround(0.78 * shelf::spineMaxHeight(t, g.rowHeight))), qPrintable(what));
            QVERIFY2(r.bottom() + 1 == top + l.baseLine, qPrintable(what));              // stands on the board
            QVERIFY2(r.top() >= top + t.headroom, qPrintable(what));                     // headroom under the board above
            QVERIFY2(r.bottom() + 1 <= top + l.rowHeight - t.boardFront, qPrintable(what));  // not into the front edge
          }
        }
      }
    }
  }

  void theViewDrawsTheTallerSpines() {
    Fx f = makeLibrary(QStringLiteral("tall"), 30);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    for (const QSize& size : {QSize(1100, 800), QSize(1100, 400), QSize(700, 1000)}) {
      view.resize(size);
      view.show();
      const shelf::Layout& l = view.layout();
      QCOMPARE(l.rowHeight, shelf::wallGeometry(view.viewport()->width(), view.viewport()->height(), shelfTokens("light")).rowHeight);
      QVERIFY(l.rowHeight >= 240 && l.rowHeight <= 280);
      QCOMPARE(l.rects.size(), 30);
      for (const QRect& r : l.rects) {
        QVERIFY(r.height() >= int(std::lround(0.78 * (l.rowHeight - 24))) && r.height() <= l.rowHeight - 24);
        QVERIFY(r.height() >= 2 * 62 * 126 / 100);  // twice the shortest 0.2.0 spine, at least
      }
      // a spine's drawn pixmap is as tall as its rect (plus the margins), so nothing is stretched or cut
      for (int row = 0; row < 3; ++row) {
        const QPixmap pm = view.spinePixmap(row);
        QVERIFY(!pm.isNull());
        QVERIFY(pm.height() / pm.devicePixelRatio() >= view.layout().rects[view.positionOfRow(row)].height());
      }
    }
  }

  void colourIsDeterministicAndUsesTheWholePalette() {
    std::set<int> used;
    for (qint64 id = 1; id <= 400; ++id) {
      const int i = shelf::paletteIndex(id, 10);
      QVERIFY(i >= 0 && i < 10);
      QCOMPARE(i, shelf::paletteIndex(id, 10));
      used.insert(i);
    }
    QCOMPARE(int(used.size()), 10);
    QCOMPARE(shelf::paletteIndex(5, 0), 0);
    // roughly even
    QVector<int> count(10, 0);
    for (qint64 id = 1; id <= 10000; ++id) {
      ++count[shelf::paletteIndex(id, 10)];
    }
    for (int c : std::as_const(count)) {
      QVERIFY2(c > 800 && c < 1200, qPrintable(QString::number(c)));
    }
    // the same colour is never used three times in a row
    for (int n : {10, 6}) {
      QVector<qint64> ids;
      for (qint64 id = 1; id <= 6000; ++id) {
        ids << id;
      }
      const QVector<int> seq = shelf::paletteSequence(ids, n);
      QCOMPARE(seq.size(), ids.size());
      std::set<int> seen;
      for (int i = 0; i < seq.size(); ++i) {
        QVERIFY(seq[i] >= 0 && seq[i] < n);
        seen.insert(seq[i]);
        if (i >= 2) {
          QVERIFY2(!(seq[i] == seq[i - 1] && seq[i] == seq[i - 2]), qPrintable(QString::number(i)));
        }
      }
      QCOMPARE(int(seen.size()), n);
      QCOMPARE(shelf::paletteSequence(ids, n), seq);  // deterministic
    }
    // a run of the very same id (worst case) still never repeats three times
    const QVector<int> same = shelf::paletteSequence(QVector<qint64>(20, 42), 10);
    for (int i = 2; i < same.size(); ++i) {
      QVERIFY(!(same[i] == same[i - 1] && same[i] == same[i - 2]));
    }
  }

  void wearIsSeededPerBookAndDeterministic() {
    const ShelfTokens& light = shelfTokens("light");
    const ShelfTokens& dark = shelfTokens("dark");
    int patches = 0;
    int labels = 0;
    std::set<quint32> seeds;
    std::set<int> ridgeCounts;
    const int n = 6000;
    for (qint64 id = 1; id <= n; ++id) {
      const shelf::Wear w = shelf::wearFor(id, light);
      QVERIFY(w == shelf::wearFor(id, light));                    // same book, same wear
      QVERIFY(w == shelf::wearFor(id, dark));                     // independent of the colours of the theme
      QVERIFY(w.ridges >= 2 && w.ridges <= 4);                    // 2-4 raised bands
      QCOMPARE(int(w.ridgeAt.size()), w.ridges);
      double prev = 0;
      for (double at : w.ridgeAt) {
        QVERIFY(at > 0.05 && at < 0.95);
        QVERIFY(at > prev);                                       // irregular, but in order
        prev = at;
      }
      QVERIFY(w.bandsTop >= 1 && w.bandsTop <= 2 && w.bandsBottom >= 1 && w.bandsBottom <= 2);
      QVERIFY(w.bandsTop + w.bandsBottom <= 3);                   // 1-3 gold bands in all
      QVERIFY(w.bandThickness >= 1 && w.bandThickness <= 2);
      patches += w.patch ? 1 : 0;
      labels += w.labelPanel ? 1 : 0;
      seeds.insert(w.grainSeed);
      ridgeCounts.insert(w.ridges);
    }
    QCOMPARE(int(ridgeCounts.size()), 3);
    QVERIFY2(patches > n * 0.28 && patches < n * 0.39, qPrintable(QString::number(patches)));  // about 1 in 3
    QVERIFY2(labels > n * 0.36 && labels < n * 0.44, qPrintable(QString::number(labels)));     // about 40 %
    QVERIFY(seeds.size() > 5900);  // each book its own grain
    // neighbouring ids do not wear alike
    int same = 0;
    for (qint64 id = 1; id < 500; ++id) {
      same += shelf::wearFor(id, light) == shelf::wearFor(id + 1, light) ? 1 : 0;
    }
    QVERIFY(same < 5);
    // zterminal has no label panels
    for (qint64 id = 1; id <= 200; ++id) {
      QVERIFY(!shelf::wearFor(id, shelfTokens("zterminal")).labelPanel);
    }
  }

  // the painted wear is the same on two runs (and in two views): the pixels are seeded, not random
  void paintedWearIsDeterministic() {
    Fx f = makeLibrary(QStringLiteral("wear"), 5);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView a;
    a.setModel(&model);
    a.resize(600, 500);
    SpineShelfView b;
    b.setModel(&model);
    b.resize(600, 500);
    for (int r = 0; r < 5; ++r) {
      QCOMPARE(a.spinePixmap(r).toImage(), b.spinePixmap(r).toImage());
    }
    // different books wear differently
    QVERIFY(a.spinePixmap(0).toImage() != a.spinePixmap(1).toImage());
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
  static QList<shelf::SpineSpec> specsFor(int n, const ShelfTokens& t, int rowHeight, qint64 firstId = 1) {
    QList<shelf::SpineSpec> specs;
    for (int i = 0; i < n; ++i) {
      const BookRecord b = book(firstId + i, 20000 + (i * 7919) % 200000);
      shelf::SpineSpec s;
      s.size = QSize(shelf::spineWidth(b, t), shelf::spineHeight(b, t, rowHeight));
      s.gap = shelf::gapAfter(b.id, t);
      s.key = shelf::mix(quint64(b.id));
      specs << s;
    }
    return specs;
  }

  void wallGeometryFollowsTheWindow() {
    const ShelfTokens& t = shelfTokens("light");
    struct Case {
      int width;
      int bays;
    };
    for (const Case& c : {Case{700, 1}, Case{1100, 2}, Case{1280, 2}, Case{1600, 3}, Case{1920, 3}, Case{2100, 4}, Case{3000, 4}}) {
      const shelf::WallGeometry g = shelf::wallGeometry(c.width, 800, t);
      QVERIFY2(g.bays == c.bays, qPrintable(QStringLiteral("%1 px: %2 bays").arg(c.width).arg(g.bays)));
      QVERIFY2(g.bayWidth >= 480 && g.bayWidth <= 560, qPrintable(QStringLiteral("%1 px: bay %2").arg(c.width).arg(g.bayWidth)));
      QCOMPARE(g.uprightWidth, 28);
      QVERIFY(g.wallWidth <= std::max(c.width, 536));
      QCOMPARE(g.wallWidth, g.bays * g.bayWidth + (g.bays + 1) * 28);
      QCOMPARE(g.bayLeft(0), g.x0 + 28);
      QCOMPARE(g.bayLeft(1), g.uprightLeft(1) + 28);  // neighbours share an upright
      QVERIFY(g.x0 >= 0);
    }
    // narrower than a bay: one bay, shrunk to fit; never zero
    const shelf::WallGeometry tiny = shelf::wallGeometry(300, 800, t);
    QCOMPARE(tiny.bays, 1);
    QVERIFY(tiny.bayWidth > 0 && tiny.bayWidth <= 300);
    // rows (0.3.0): 4-6 per bay, 240-280 px each in steps of 20 (half the window's height; a short window gets shorter
    // rows, a tall one the full 280), so books are twice as tall as before
    for (int h : {0, 200, 480, 560, 600, 640, 700, 800, 900, 940, 1080, 1440, 4000}) {
      const shelf::WallGeometry g = shelf::wallGeometry(1280, h, t);
      QVERIFY2(g.sectionRows >= 4 && g.sectionRows <= 6, qPrintable(QString::number(h)));
      QVERIFY2(g.rowHeight >= 240 && g.rowHeight <= 280 && g.rowHeight % 20 == 0, qPrintable(QString::number(h)));
      QVERIFY2(g.rowHeight == std::clamp(h / 2 / 20 * 20, 240, 280), qPrintable(QString::number(h)));
    }
    QCOMPARE(shelf::wallGeometry(1280, 600, t).rowHeight, 280);
    QCOMPARE(shelf::wallGeometry(1280, 600, t).sectionRows, 4);
    QCOMPARE(shelf::wallGeometry(1280, 800, t).rowHeight, 280);
    QCOMPARE(shelf::wallGeometry(1280, 520, t).rowHeight, 260);
    QCOMPARE(shelf::wallGeometry(1280, 440, t).rowHeight, 240);
    QCOMPARE(shelf::wallGeometry(1280, 100, t).rowHeight, 240);  // a tiny window: never shorter than 240
    QCOMPARE(shelf::rowHeight(t), 280);
  }

  // ---------- the stamped title (Designer v2.1, change 2) ----------
  void stampDropsALeadingArticle() {
    QCOMPARE(shelf::stampTitle(QStringLiteral("The Winter of Compass")), QStringLiteral("Winter of Compass"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("A Thistle of Signal")), QStringLiteral("Thistle of Signal"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("An Essay on Tides")), QStringLiteral("Essay on Tides"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("THE REPUBLIC")), QStringLiteral("REPUBLIC"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("  the   odyssey ")), QStringLiteral("odyssey"));
    // only a whole leading word, and never down to nothing
    QCOMPARE(shelf::stampTitle(QStringLiteral("Anna Karenina")), QStringLiteral("Anna Karenina"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("Theory of Games")), QStringLiteral("Theory of Games"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("Atlas Shrugged")), QStringLiteral("Atlas Shrugged"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("The")), QStringLiteral("The"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("A")), QStringLiteral("A"));
    QCOMPARE(shelf::stampTitle(QStringLiteral("The The")), QStringLiteral("The"));  // one article only
    QCOMPARE(shelf::stampTitle(QString()), QString());
  }

  void titleFitShrinksThenWrapsThenCuts() {
    const ShelfTokens& t = shelfTokens("light");
    // a fake font: every character is 0.55 em wide, plus the letter-spacing
    const shelf::TitleMeasure measure = [](const QString& text, int px, double sp) {
      return text.size() * (0.55 * px + sp * px);
    };
    auto width = [&](const QString& s, int px, double sp) { return measure(s, px, sp); };
    // fits at full size: unchanged
    shelf::TitleFit f = shelf::fitTitle(QStringLiteral("Walden"), 70, 20, 13, t, measure);
    QCOMPARE(f.lines, QStringList{QStringLiteral("Walden")});
    QCOMPARE(f.px, 13);
    QCOMPARE(f.spacingEm, 0.06);
    QVERIFY(!f.elided);
    // too long for 13 px but fits smaller: shrinks one line, no cut, no second line even on a wide spine
    const QString mid = QStringLiteral("Winter of Compass");  // 17 chars
    QVERIFY(width(mid, 13, 0.06) > 100);
    QVERIFY(width(mid, 10, 0.03) < 100);
    f = shelf::fitTitle(mid, 100, 36, 13, t, measure);
    QCOMPARE(f.lines.size(), 1);
    QVERIFY(f.px < 13 && f.px >= 10);
    QVERIFY(f.spacingEm < 0.06 && f.spacingEm >= 0.03 - 1e-9);
    QVERIFY(!f.elided);
    QVERIFY(f.length <= 100);
    // never below 10 px or tighter than .03em
    for (int w : {20, 28, 29, 38, 52}) {
      f = shelf::fitTitle(QStringLiteral("A very long title that cannot possibly fit"), 60, w, 13, t, measure);
      QVERIFY2(f.px >= 10 && f.px <= 13, qPrintable(QString::number(w)));
      QVERIFY2(f.spacingEm >= 0.03 - 1e-9 && f.spacingEm <= 0.06 + 1e-9, qPrintable(QString::number(w)));
    }
    // too long even at 10 px: a wide spine breaks it onto two lines (whole words) before any ellipsis ...
    const QString longer = QStringLiteral("Cartography of the Winter Harbour");  // 33 chars: about 190 px at 10 px/.03
    QVERIFY(width(longer, 10, 0.03) > 110);
    f = shelf::fitTitle(longer, 110, 36, 13, t, measure);
    QCOMPARE(f.lines.size(), 2);
    QVERIFY(!f.elided);
    QCOMPARE(f.lines.join(QLatin1Char(' ')), longer);
    QVERIFY(f.length <= 110);
    // ... a narrow one (28 px or less) has one line, cut with an ellipsis at the smallest type
    f = shelf::fitTitle(longer, 110, 28, 13, t, measure);
    QCOMPARE(f.lines.size(), 1);
    QVERIFY(f.elided);
    QVERIFY(f.lines.first().endsWith(QChar(0x2026)));
    QCOMPARE(f.px, 10);
    QCOMPARE(f.spacingEm, 0.03);
    QVERIFY(f.length <= 110);
    // a wide spine with a title that is too long even for two lines: two lines, the second cut
    const QString huge = QStringLiteral("A Remarkably Long Title That Needs To Be Wrapped Over Two Lines And More");
    f = shelf::fitTitle(huge, 80, 38, 13, t, measure);
    QCOMPARE(f.lines.size(), 2);
    QVERIFY(f.elided);
    QVERIFY(f.lines.last().endsWith(QChar(0x2026)));
    QVERIFY(!f.lines.first().endsWith(QChar(0x2026)));
    QVERIFY(f.length <= 80);
    // nothing to stamp, nowhere to stamp it
    QVERIFY(shelf::fitTitle(QString(), 80, 30, 13, t, measure).lines.isEmpty());
    QVERIFY(shelf::fitTitle(QStringLiteral("x"), 0, 30, 13, t, measure).lines.isEmpty());
    // a narrow spine takes smaller type (maxPx), never more than the tokens allow
    f = shelf::fitTitle(QStringLiteral("Ab"), 80, 20, 11, t, measure);
    QCOMPARE(f.px, 11);
    f = shelf::fitTitle(QStringLiteral("Ab"), 80, 20, 30, t, measure);
    QCOMPARE(f.px, 13);
    QCOMPARE(t.titlePx, 13);
    QCOMPARE(t.titleMinPx, 10);
    QCOMPARE(t.titleSpacingEm, 0.06);
    QCOMPARE(t.titleMinSpacingEm, 0.03);
    QCOMPARE(t.titleMaxLines, 2);
  }

  void authorLineOnlyOnWideSpines() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(t.wideSpine, 28);
    for (int w = 14; w <= 28; ++w) {
      QVERIFY2(!shelf::showsAuthor(w, t), qPrintable(QString::number(w)));
    }
    for (int w = 29; w <= 52; ++w) {
      QVERIFY2(shelf::showsAuthor(w, t), qPrintable(QString::number(w)));
    }
  }

  void rowLettersCountDownFromTheTop() {
    QCOMPARE(shelf::rowLetter(0), QStringLiteral("a"));
    QCOMPARE(shelf::rowLetter(1), QStringLiteral("b"));
    QCOMPARE(shelf::rowLetter(5), QStringLiteral("f"));
    QCOMPARE(shelf::rowLetter(13), QStringLiteral("n"));  // a..n
    QCOMPARE(shelf::rowLetter(14), QStringLiteral("aa"));  // then it wraps
    QCOMPARE(shelf::rowLetter(15), QStringLiteral("ab"));
    QCOMPARE(shelf::rowLetter(27), QStringLiteral("an"));
    QCOMPARE(shelf::rowLetter(28), QStringLiteral("ba"));
    std::set<QString> seen;
    for (int i = 0; i < 400; ++i) {
      QVERIFY(seen.insert(shelf::rowLetter(i)).second);  // never the same mark twice
    }
    const ShelfTokens& t = shelfTokens("light");
    const shelf::Layout l = shelf::layoutSpines(specsFor(300, t, 280), 1100, 800, t);
    QVERIFY(l.sections >= 2);
    QCOMPARE(l.lineCount, l.sections * l.wall.sectionRows);
    const int rows = l.wall.sectionRows;
    // the TOP shelf is "a", ascending downward (the order books fill the wall); later sections carry on
    QCOMPARE(l.letterOfLine(0), QStringLiteral("a"));
    QCOMPARE(l.letterOfLine(1), QStringLiteral("b"));
    QCOMPARE(l.letterOfLine(rows - 1), shelf::rowLetter(rows - 1));
    QCOMPARE(l.letterOfLine(rows), shelf::rowLetter(rows));
    QCOMPARE(l.letterOfLine(2 * rows - 1), shelf::rowLetter(2 * rows - 1));
    for (int line = 0; line < l.lineCount; ++line) {
      QCOMPARE(l.letterIndexOfLine(line), line);  // matches the fill order: line n holds the n-th run of books
    }
    QCOMPARE(l.letterOfLine(14), QStringLiteral("aa"));  // after n comes aa
    std::set<QString> marks;
    for (int line = 0; line < l.lineCount; ++line) {
      QVERIFY(marks.insert(l.letterOfLine(line)).second);
      for (int bay = 0; bay < l.wall.bays; ++bay) {
        const QRect r = l.letterRect(bay, line);
        QVERIFY(!r.isEmpty());
        QVERIFY(r.left() >= l.wall.uprightLeft(bay) && r.right() < l.wall.uprightLeft(bay) + 28);  // on the bay's left upright
        QVERIFY(r.top() >= l.rowTop(line) && r.bottom() <= l.rowTop(line) + l.rowHeight);          // level with its shelf
      }
    }
  }

  void spinesAreTightlyPackedOnTheShelves() {
    const ShelfTokens& t = shelfTokens("light");
    for (int vw : {1100, 1920}) {
      const int vh = 800;
      const shelf::WallGeometry g = shelf::wallGeometry(vw, vh, t);
      const QList<shelf::SpineSpec> specs = specsFor(400, t, g.rowHeight);
      const shelf::Layout l = shelf::layoutSpines(specs, vw, vh, t, false);
      QCOMPARE(int(l.rects.size()), 400);
      QCOMPARE(l.rowHeight, g.rowHeight);
      QCOMPARE(l.contentHeight, l.lineCount * l.rowHeight);
      QVERIFY(l.rowCount >= 1);
      QMap<QPair<int, int>, QList<int>> byShelf;  // (line, bay) -> positions
      for (int i = 0; i < l.rects.size(); ++i) {
        byShelf[{l.rowOf[i], l.bayOf[i]}] << i;
      }
      for (auto it = byShelf.cbegin(); it != byShelf.cend(); ++it) {
        const QList<int>& pos = it.value();
        const int line = it.key().first;
        const int bay = it.key().second;
        const int left = l.wall.bayLeft(bay);
        const int right = left + l.wall.bayWidth;
        int leaning = 0;
        for (int k = 0; k < pos.size(); ++k) {
          const QRect r = l.rects[pos[k]];
          QCOMPARE(r.size(), specs[pos[k]].size);
          QCOMPARE(r.bottom() + 1, l.rowTop(line) + l.baseLine);  // every book stands on its shelf
          QVERIFY(r.left() >= left && r.right() < right);          // between its uprights
          QVERIFY(r.top() >= l.rowTop(line));                      // under the board above
          QVERIFY(r.width() >= 20 && r.width() <= 52);
          const bool leans = l.lean[pos[k]] != 0.0;
          if (k > 0 && !leans) {  // (a leaning book is given the room of its tilt)
            const QRect prev = l.rects[pos[k - 1]];
            const int gap = r.left() - (prev.right() + 1);
            QVERIFY2(gap == 0 || gap == 1, qPrintable(QString::number(gap)));  // 0-1 px between books
          }
          if (l.lean[pos[k]] != 0.0) {
            ++leaning;
            QVERIFY(std::abs(l.lean[pos[k]]) >= 5.0 && std::abs(l.lean[pos[k]]) <= 7.0);  // tilt 5-7 degrees
            QCOMPARE(k, int(pos.size()) - 1);                                              // the last book of its shelf
            QVERIFY(pos.size() >= 2);                                                      // it has one to lean on
          }
        }
        QVERIFY2(leaning <= 1, "at most one leaning book per shelf");
      }
      // some shelves do lean one book, and not every one
      int leaningShelves = 0;
      for (auto it = byShelf.cbegin(); it != byShelf.cend(); ++it) {
        for (int p : it.value()) {
          leaningShelves += l.lean[p] != 0.0 ? 1 : 0;
        }
      }
      QVERIFY(leaningShelves > 0 && leaningShelves < byShelf.size());
      // all five heights occur
      std::set<int> heights;
      for (const QRect& r : l.rects) {
        heights.insert(r.height());
      }
      QCOMPARE(int(heights.size()), 5);
    }
    QCOMPARE(shelf::layoutSpines({}, 1100, 800, t).rowCount, 0);
    // a view too narrow for even one spine still puts one on each shelf
    const shelf::Layout narrow = shelf::layoutSpines(specsFor(25, t, 280), 10, 800, t);
    QCOMPARE(narrow.wall.bayWidth, 80);
    QVERIFY(narrow.rowCount >= 12 && narrow.rowCount <= 25);
    for (int line = 0; line < narrow.rowCount; ++line) {
      QVERIFY(narrow.rowStart[line] < int(narrow.rects.size()));
    }
  }

  void rowsInAVerticalSpan() {
    const ShelfTokens& t = shelfTokens("light");
    const shelf::Layout l = shelf::layoutSpines(specsFor(300, t, 280), 1100, 700, t, false);
    QVERIFY(l.rowCount > 3);
    QCOMPARE(l.rowsIn(0, 1), (QPair<int, int>(0, 0)));
    QCOMPARE(l.rowsIn(l.rowHeight - 1, l.rowHeight + 1), (QPair<int, int>(0, 1)));
    QCOMPARE(l.rowsIn(0, 1000000), (QPair<int, int>(0, l.rowCount - 1)));
    QCOMPARE(l.rowStart.size(), l.rowCount);
    QCOMPARE(l.rowStart.value(0), 0);
  }

  // ---------- small libraries: at least four rows per bay; the Atlas and the ladder in the empty area (v2.1, change 6) ----------
  void everyBayHasAtLeastFourRowsHoweverFewTheBooks() {
    for (const char* id : {"light", "dark", "zterminal"}) {
      const ShelfTokens& t = shelfTokens(id);
      for (int w : {300, 700, 1100, 1280, 1920, 2600}) {
        for (int h : {100, 300, 480, 700, 940, 1500}) {
          for (int n : {0, 1, 2, 5, 12, 40}) {
            const shelf::Layout l = shelf::layoutSpines(specsFor(n, t, 280), w, h, t);
            const QString what = QStringLiteral("%1 %2x%3 %4 books").arg(QString::fromLatin1(id)).arg(w).arg(h).arg(n);
            QVERIFY2(l.wall.sectionRows >= 4 && l.wall.sectionRows <= 6, qPrintable(what));
            QVERIFY2(l.lineCount >= 4, qPrintable(what));
            QVERIFY2(l.lineCount % l.wall.sectionRows == 0, qPrintable(what));
            QCOMPARE(l.contentHeight, l.lineCount * l.rowHeight);
            // books keep filling from the top: the first shelf holds the first book, and lines never go backwards
            if (n > 0) {
              QCOMPARE(l.rowOf.first(), 0);
              for (int i = 1; i < l.rowOf.size(); ++i) {
                QVERIFY2(l.rowOf[i] >= l.rowOf[i - 1], qPrintable(what));
              }
              // a few books leave the lower shelves empty, and they are still part of the wall
              if (n <= 5 && l.wall.bays >= 2) {
                QVERIFY2(l.rowCount < l.lineCount, qPrintable(what));
              }
            }
          }
        }
      }
    }
  }

  void theAtlasAndTheLadderStandInTheEmptyAreaWithClearance() {
    for (const char* id : {"light", "sepia", "dark"}) {
      const ShelfTokens& t = shelfTokens(id);
      QCOMPARE(t.propClearance, 16);
      for (int n : {0, 1, 3, 9, 40, 150, 400, 900}) {
        for (int h : {500, 700, 940, 1300}) {
          const shelf::WallGeometry g = shelf::wallGeometry(1920, h, t);
          const shelf::Layout l = shelf::layoutSpines(specsFor(n, t, g.rowHeight), 1920, h, t);
          const QString what = QStringLiteral("%1 %2 books at %3").arg(QString::fromLatin1(id)).arg(n).arg(h);
          QVERIFY2(l.wall.bays >= 3, qPrintable(what));
          QVERIFY2(!l.propRect.isNull() && !l.ladderRect.isNull(), qPrintable(what));
          // (an empty wall is taller than the window: the statue stands on the lowest shelf wholly in view)
          const int bottomLine = n == 0 ? std::min(std::max(1, h / g.rowHeight) - 1, l.lineCount - 1) : l.lineCount - 1;
          // 16 px of wall below the statue and below the ladder's foot: neither is clipped by the bottom edge
          QVERIFY2(l.contentHeight - (l.propRect.bottom() + 1) >= 16, qPrintable(what));
          QVERIFY2(l.contentHeight - l.ladderRect.bottom() - 1 >= 16, qPrintable(what));
          QVERIFY2(l.contentHeight - l.ladderFoot.y() >= 16, qPrintable(what));
          // the whole figure and the whole ladder are inside the wall, on the bottom shelf
          QVERIFY2(l.propRect.top() >= l.rowTop(bottomLine), qPrintable(what));
          QVERIFY2(l.ladderRect.top() >= l.rowTop(bottomLine), qPrintable(what));
          QVERIFY2(l.propRect.left() >= l.wall.bayLeft(0), qPrintable(what));
          // the statue at the far left of the first bay, the ladder at the far right of the last bay: apart, inside their bays
          const int lastBay = l.wall.bays - 1;
          QVERIFY2(l.ladderRect.left() >= l.wall.bayLeft(lastBay), qPrintable(what));
          QVERIFY2(l.ladderRect.right() < l.wall.bayLeft(lastBay) + l.wall.bayWidth, qPrintable(what));
          QVERIFY2(!l.ladderRect.intersects(l.propRect), qPrintable(what));
          QCOMPARE(l.ladderRect.width(), shelf::ladderRoom(t, l.ladderBodyHeight));
          QVERIFY(l.ladderBodyHeight > 40 && l.ladderBodyHeight < l.clearHeight);
          // never over a book, however many there are (a leaning book included)
          for (int i = 0; i < l.rects.size(); ++i) {
            QVERIFY2(!l.rects[i].intersects(l.ladderRect), qPrintable(what + QStringLiteral(" book %1").arg(i)));
            QVERIFY2(!l.rects[i].intersects(l.propRect), qPrintable(what + QStringLiteral(" book %1").arg(i)));
          }
        }
      }
      // none with fewer than three bays (unless the wall is empty), in zterminal, or when Library props is off
      QVERIFY(shelf::layoutSpines(specsFor(40, t, 280), 1100, 700, t).ladderRect.isNull());
      QVERIFY(!shelf::layoutSpines({}, 1100, 700, t).ladderRect.isNull());
      QVERIFY(shelf::layoutSpines(specsFor(40, t, 280), 1920, 940, t, false).ladderRect.isNull());
    }
    QVERIFY(shelf::layoutSpines({}, 1920, 940, shelfTokens("zterminal")).ladderRect.isNull());
    QVERIFY(shelf::layoutSpines({}, 1920, 940, shelfTokens("zterminal")).propRect.isNull());
  }

  void theLadderIsDarkWoodAndLeansTwelveDegrees() {
    const ShelfTokens& t = shelfTokens("light");
    QCOMPARE(t.ladderLeanDeg, 12.0);
    QCOMPARE(t.ladderWidth, 20);
    QCOMPARE(t.ladderRungPitch, 40);
    QCOMPARE(t.ladderRailColor.name().toUpper(), QStringLiteral("#3A2214"));
    QCOMPARE(t.ladderRungColor.name().toUpper(), QStringLiteral("#4A2C18"));
    // the room it takes is its width plus the lean: 20 cos 12 + 120 sin 12
    QCOMPARE(shelf::ladderRoom(t, 120), int(std::ceil(20 * std::cos(12 * M_PI / 180) + 120 * std::sin(12 * M_PI / 180))) + 2);
  }

  void theLadderAppearsInTheViewAndNeverCoversASpine() {
    Fx f = makeLibrary(QStringLiteral("ladder"), 30);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(1920, 940);
    view.show();
    QVERIFY(view.bayCount() >= 3);
    QVERIFY(!view.ladderRect().isNull());
    QVERIFY(!view.propRect().isNull());
    view.verticalScrollBar()->setValue(view.verticalScrollBar()->maximum());
    // fully inside the viewport with 16 px of wall to spare when scrolled to the bottom
    QVERIFY(view.viewport()->rect().contains(view.ladderRect()));
    QVERIFY(view.viewport()->rect().contains(view.propRect()));
    QVERIFY(view.viewport()->height() - view.propRect().bottom() - 1 >= 16);
    for (int r = 0; r < model.bookCount(); ++r) {
      QVERIFY(!view.spineRect(r).intersects(view.ladderRect()));
    }
    // painted: the pixels of the ladder's rails are the rail colour somewhere in its box
    const QImage img = view.viewport()->grab().toImage();
    bool rail = false;
    const QRect b = view.ladderRect();
    for (int y = b.top(); y <= b.bottom() && !rail; ++y) {
      for (int x = b.left(); x <= b.right(); ++x) {
        const QColor c = img.pixelColor(x, y);
        if (qAbs(c.red() - 0x3A) <= 6 && qAbs(c.green() - 0x22) <= 6 && qAbs(c.blue() - 0x14) <= 6) {
          rail = true;
          break;
        }
      }
    }
    QVERIFY(rail);
    view.setPropsEnabled(false);
    QVERIFY(view.ladderRect().isNull());
    QVERIFY(view.propRect().isNull());
    view.setPropsEnabled(true);
    QVERIFY(!view.ladderRect().isNull());
  }

  void theAtlasHasRoomOnlyWhereNoBookStands() {
    const ShelfTokens& t = shelfTokens("light");
    const shelf::WallGeometry three = shelf::wallGeometry(1920, 940, t);
    QCOMPARE(three.bays, 3);
    // no books: the Atlas stands in the empty wall, at the far left of the bottom shelf
    {
      const shelf::Layout l = shelf::layoutSpines({}, 1100, 700, t);
      QVERIFY(!l.propRect.isNull());
      QCOMPARE(l.rowCount, 0);
      QVERIFY(l.propRect.left() >= l.wall.bayLeft(0));
      QVERIFY(l.propRect.right() < l.wall.bayLeft(0) + l.wall.bayWidth);
      QVERIFY(l.propRect.bottom() < l.contentHeight);
      // standing on the lowest shelf wholly in view (700 px: two shelves of 280, so the second), lifted just enough that
      // at least propClearance (16 px) of wall remain below it
      QCOMPARE(l.rowHeight, 280);
      QCOMPARE(l.propRect.bottom() + 1,
               l.rowTop(1) + l.baseLine - std::max(0, t.propClearance - (l.rowHeight - l.baseLine)));
      QVERIFY(l.contentHeight - (l.propRect.bottom() + 1) >= 16);
      QVERIFY(l.propRect.height() >= 150 && l.propRect.height() <= 198);          // about 200 px tall (less in a short row)
      QCOMPARE(l.propRect.height(), std::min(198, l.clearHeight));
      QVERIFY(l.propRect.top() >= l.rowTop(1) && l.propRect.bottom() < l.rowTop(2));  // inside its own shelf, in view
      QVERIFY(l.propRect.bottom() < 700);
      QVERIFY(shelf::layoutSpines({}, 1100, 700, t, false).propRect.isNull());     // the setting is off
      QVERIFY(shelf::layoutSpines({}, 1100, 700, shelfTokens("zterminal")).propRect.isNull());  // none in zterminal
      QVERIFY(!shelf::layoutSpines({}, 700, 700, t).propRect.isNull());            // empty: on any width
    }
    // with books: only on three or more bays, and never over a book, however many there are
    for (int n : {1, 3, 9, 40, 150, 400, 900, 3000}) {
      for (const char* id : {"light", "sepia", "dark"}) {
        const ShelfTokens& tk = shelfTokens(id);
        const shelf::Layout three3 = shelf::layoutSpines(specsFor(n, tk, three.rowHeight), 1920, 940, tk);
        QVERIFY2(!three3.propRect.isNull(), qPrintable(QStringLiteral("%1 books").arg(n)));  // one prop
        for (int i = 0; i < three3.rects.size(); ++i) {
          QVERIFY2(!three3.rects[i].intersects(three3.propRect), qPrintable(QStringLiteral("%1 books, book %2").arg(n).arg(i)));
          // nor the tilt of a leaning neighbour: it stays beside the prop's column or higher
          if (three3.lean[i] != 0.0) {
            QVERIFY(!three3.rects[i].adjusted(-20, -20, 20, 20).intersects(three3.propRect) ||
                    three3.rowOf[i] != three3.lineCount - 1);
          }
        }
        QVERIFY(three3.propRect.left() >= three3.wall.bayLeft(0));
        QVERIFY(three3.propRect.bottom() < three3.contentHeight);
        // fewer bays: none (the books keep every shelf)
        const shelf::Layout two = shelf::layoutSpines(specsFor(n, tk, 280), 1100, 700, tk);
        QVERIFY(two.propRect.isNull());
        // switched off, or in zterminal: none; and the books flow into the room it would have used
        QVERIFY(shelf::layoutSpines(specsFor(n, tk, three.rowHeight), 1920, 940, tk, false).propRect.isNull());
        QVERIFY(shelf::layoutSpines(specsFor(n, shelfTokens("zterminal"), three.rowHeight), 1920, 940, shelfTokens("zterminal"))
                    .propRect.isNull());
      }
    }
    // every book is still on the wall when the prop takes room
    const shelf::Layout many = shelf::layoutSpines(specsFor(900, t, three.rowHeight), 1920, 940, t);
    QCOMPARE(int(many.rects.size()), 900);
  }

  void keyboardMovesOverTheGrid() {
    const ShelfTokens& t = shelfTokens("light");
    // 30 px books on a one-bay wall: rows of equal length, so the arithmetic below is exact
    QList<shelf::SpineSpec> specs;
    for (int i = 0; i < 40; ++i) {
      shelf::SpineSpec s;
      s.size = QSize(30, 100);
      s.gap = 0;
      s.key = 1;  // never leans
      specs << s;
    }
    const shelf::Layout l = shelf::layoutSpines(specs, 600, 600, t, false);
    QVERIFY(l.rowCount >= 3);
    const int perRow = l.rowStart.value(1) - l.rowStart.value(0);
    QVERIFY(perRow >= 4);
    const int n = int(l.rects.size());
    using shelf::Move;
    QCOMPARE(shelf::moveCursor(l, 3, Move::Right), 4);
    QCOMPARE(shelf::moveCursor(l, 0, Move::Left), 0);
    QCOMPARE(shelf::moveCursor(l, n - 1, Move::Right), n - 1);
    QCOMPARE(shelf::moveCursor(l, perRow - 1, Move::Right), perRow);  // wraps to the next shelf
    QCOMPARE(shelf::moveCursor(l, 3, Move::Down), perRow + 3);        // same column one shelf down
    QCOMPARE(shelf::moveCursor(l, perRow + 3, Move::Up), 3);
    QCOMPARE(shelf::moveCursor(l, 3, Move::Up), 3);                   // top row: stays
    QCOMPARE(shelf::moveCursor(l, n - 1, Move::Down), n - 1);
    QCOMPARE(shelf::moveCursor(l, 12, Move::Home), 0);
    QCOMPARE(shelf::moveCursor(l, 12, Move::End), n - 1);
    QCOMPARE(shelf::moveCursor(l, 2, Move::PageDown, 1), 2 + perRow);
    QCOMPARE(shelf::moveCursor(l, 2 + perRow, Move::PageUp, 1), 2);
    QCOMPARE(shelf::moveCursor(l, -1, Move::Right), 0);  // nothing current yet
    QCOMPARE(shelf::moveCursor(l, -1, Move::End), n - 1);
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
    // neighbours on a shelf are tightly packed: 0 or 1 px between them
    const QRect a = view.spineRect(0);
    const QRect b = view.spineRect(1);
    if (view.layout().rowOf[1] == view.layout().rowOf[0] && view.layout().bayOf[1] == view.layout().bayOf[0]) {
      const int gap = b.left() - a.right() - 1;
      QVERIFY2(gap == 0 || gap == 1, qPrintable(QString::number(gap)));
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
    auto pixel = [&](int row, double xFraction, bool top = false) {
      const QImage img = view.spinePixmap(row).toImage();
      const qreal dpr = view.spinePixmap(row).devicePixelRatio();
      const QRect r = view.spineRect(row);
      const int y = SpineShelfView::spineOrigin().y() + (top ? 1 : r.height() - 2);  // inside the 3 px bar / the 4 px band
      const int x = SpineShelfView::spineOrigin().x() + int(r.width() * xFraction);
      return img.pixelColor(int(x * dpr), int(y * dpr));
    };
    const QColor gold = t.progressFill;
    QVERIFY(gold != QColor(QStringLiteral("#00CD00")));  // gold bars; green is zterminal's alone
    auto isGold = [&](const QColor& c) {
      return std::abs(c.red() - gold.red()) < 12 && std::abs(c.green() - gold.green()) < 12 && std::abs(c.blue() - gold.blue()) < 12;
    };
    QVERIFY(!isGold(pixel(0, 0.25)));  // unread: no bar
    QVERIFY(!isGold(pixel(0, 0.75)));
    QVERIFY(isGold(pixel(1, 0.25)));   // half read: the first half is filled ...
    QVERIFY(!isGold(pixel(1, 0.85)));  // ... the rest is only the dark track
    QVERIFY(isGold(pixel(2, 0.25)));   // finished: all filled
    QVERIFY(isGold(pixel(2, 0.85)));
    QVERIFY(isGold(pixel(2, 0.5, true)));   // and wears a gold band at the top
    QVERIFY(!isGold(pixel(1, 0.5, true)));  // (a book being read does not)
    // zterminal alone fills its bars with the family green
    view.setThemeId(QStringLiteral("zterminal"));
    const QColor green = view.tokens().progressFill;
    QCOMPARE(green, QColor(QStringLiteral("#00CD00")));
    const QColor zc = pixel(2, 0.5);
    QVERIFY(std::abs(zc.green() - 205) < 12 && zc.red() < 30);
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

  // ---------- row letters, the Atlas and the empty wall in the view ----------
  void rowLettersJumpToTheirShelf() {
    Fx f = makeLibrary(QStringLiteral("letters"), 40);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(300, 560);  // one bay: four shelves of 280 px (two windows high); 40 books spill into a second stack
    view.show();
    const shelf::Layout& l = view.layout();
    QCOMPARE(l.wall.bays, 1);
    QCOMPARE(l.wall.sectionRows, 4);
    QCOMPARE(l.rowHeight, 280);
    QVERIFY(l.sections >= 2);
    QVERIFY(l.rowCount > l.wall.sectionRows);
    QScrollBar* bar = view.verticalScrollBar();
    QCOMPARE(bar->value(), 0);
    QCOMPARE(bar->maximum(), l.contentHeight - view.viewport()->height());

    // the marks are on the bay's left upright, level with their shelf, and name the shelf (a at the top)
    for (int line = 0; line < l.wall.sectionRows; ++line) {
      const QRect r = view.letterRect(0, line);
      QCOMPARE(view.letterAt(r.center()), line);
      QCOMPARE(view.letterAt(r.topLeft()), line);
      QVERIFY(l.wall.uprightLeft(0) <= r.left() && r.right() < l.wall.uprightLeft(0) + 28);
    }
    QCOMPARE(l.letterOfLine(0), QStringLiteral("a"));
    QCOMPARE(l.letterOfLine(3), QStringLiteral("d"));
    QCOMPARE(view.letterAt(QPoint(view.viewport()->width() / 2, 100)), -1);  // the wall is not a mark
    QCOMPARE(view.letterAt(QPoint(-5, -5)), -1);

    // clicking a mark scrolls to its shelf (as far as the wall allows) and makes its first book current
    QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, view.letterRect(0, 2).center());
    QCOMPARE(bar->value(), std::min(2 * 280, bar->maximum()));
    QCOMPARE(view.currentIndex().row(), view.rowAtPosition(l.rowStart[2]));
    QVERIFY(view.selectionModel()->selectedIndexes().isEmpty());  // a mark is navigation, not selection
    bar->setValue(bar->maximum());
    const int last = l.lineCount - 1;
    QVERIFY(l.rowTop(last) - bar->value() < view.viewport()->height());
    QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, view.letterRect(0, last - 1).center());
    QCOMPARE(bar->value(), std::min(l.rowTop(last - 1), bar->maximum()));
    const int target = l.wall.sectionRows;  // the first shelf of the second stack
    QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, view.letterRect(0, target).center());
    QCOMPARE(bar->value(), std::min(l.rowTop(target), bar->maximum()));
    QCOMPARE(l.letterOfLine(target), shelf::rowLetter(l.wall.sectionRows));
    view.jumpToLine(0);
    QCOMPARE(bar->value(), 0);
    view.jumpToLine(9999);  // not a shelf: nothing happens
    QCOMPARE(bar->value(), 0);
    // a click on a book is still a book click
    QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, view.spineRect(view.rowAtPosition(0)).center());
    QCOMPARE(view.selectionModel()->selectedIndexes().size(), 1);
  }

  void atlasIsOnTheEmptyWallAndNeverOverBooks() {
    auto lib = std::make_unique<Library>(options(QStringLiteral("atlas")));
    QVERIFY(lib->open());
    BookListModel empty(lib.get());
    empty.reload();
    SpineShelfView view;
    view.setModel(&empty);
    view.resize(1100, 700);
    view.show();
    QVERIFY(view.propsEnabled());
    QVERIFY(!view.propRect().isNull());
    const ShelfTokens& t = view.tokens();
    auto bronzePixels = [&] {
      const QImage img = view.viewport()->grab().toImage();
      const QRect r = view.propRect().intersected(img.rect());
      int n = 0;
      for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
          const QColor c = img.pixelColor(x, y);
          auto near = [&](const QColor& k) {
            return std::abs(c.red() - k.red()) < 22 && std::abs(c.green() - k.green()) < 22 && std::abs(c.blue() - k.blue()) < 22;
          };
          n += (near(t.bronze) || near(t.bronzeHighlight)) ? 1 : 0;
        }
      }
      return n;
    };
    QVERIFY2(bronzePixels() > 400, qPrintable(QString::number(bronzePixels())));
    QVERIFY(!view.atlasPixmap().isNull());
    view.setPropsEnabled(false);  // Settings: library props off
    QVERIFY(!view.propsEnabled());
    QVERIFY(view.propRect().isNull());
    view.setPropsEnabled(true);
    QVERIFY(!view.propRect().isNull());
    view.setThemeId(QStringLiteral("zterminal"));  // none in zterminal
    QVERIFY(view.propRect().isNull());
    view.setThemeId(QStringLiteral("dark"));
    QVERIFY(!view.propRect().isNull());

    // with books: on a three-bay wall the statue keeps its corner free; on a smaller wall there is none
    Fx f = makeLibrary(QStringLiteral("atlas2"), 30);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView wide;
    wide.setModel(&model);
    wide.resize(1920, 940);
    wide.show();
    QCOMPARE(wide.bayCount(), 3);
    QVERIFY(!wide.propRect().isNull());
    QCOMPARE(wide.propRect().height() <= 198, true);
    for (int r = 0; r < model.rowCount(); ++r) {
      QVERIFY(!wide.spineRect(r).intersects(wide.propRect()));
    }
    wide.resize(1100, 940);
    QCOMPARE(wide.bayCount(), 2);
    QVERIFY(wide.propRect().isNull());
  }

  void anEmptyLibraryShowsTheShelfWithItsStatue() {
    auto lib = std::make_unique<Library>(options(QStringLiteral("emptyshelf")));
    QVERIFY(lib->open());
    LibraryWidget w(lib.get());
    w.resize(1000, 700);
    w.show();
    w.reload();
    w.setViewMode(LibraryWidget::ViewMode::Shelf);
    SpineShelfView* sv = w.spineShelfView();
    QVERIFY(QTest::qWaitFor([&] { return sv->viewport()->width() > 100; }));
    QVERIFY(sv->isVisibleTo(&w));
    QVERIFY(!sv->propRect().isNull());
    w.setShelfProps(false);
    QVERIFY(!w.shelfProps());
    QVERIFY(sv->propRect().isNull());
    w.setShelfProps(true);
    QVERIFY(!sv->propRect().isNull());
    // the other views keep their own empty message
    w.setViewMode(LibraryWidget::ViewMode::Grid);
    QVERIFY(!sv->isVisibleTo(&w));
  }

  void hoverShowsATooltipCard() {
    Fx f = makeLibrary(QStringLiteral("tipcard"), 3);
    BookListModel model(f.lib.get());
    model.reload();
    SpineShelfView view;
    view.setModel(&model);
    view.resize(520, 420);
    view.show();
    QVERIFY(view.tipCard() == nullptr || !view.tipCard()->isVisible());
    view.showTipFor(1, view.viewport()->mapToGlobal(view.spineRect(1).center()));
    QVERIFY(view.tipCard() != nullptr);
    QVERIFY(view.tipCard()->isVisible());
    // the card is the spec's #2A180D with #EAD9A8 text
    QVERIFY(view.tipCard()->styleSheet().contains(QStringLiteral("2a180d"), Qt::CaseInsensitive) ||
            view.tipCard()->palette().color(QPalette::Window) == view.tokens().tipBackground ||
            view.tipCard()->grab().toImage().pixelColor(2, 2).lightness() < 80);
    view.hideTip();
    QVERIFY(!view.tipCard()->isVisible());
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
