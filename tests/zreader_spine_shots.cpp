// Screenshots of the Shelf view for the taller-spines change, driven through the real MainWindow with a throwaway data
// dir (never the real library):
//
//   zreader_spine_shots OUTDIR PREFIX [--real FILE]...
//
// Run only through ~/bin/zr-headless. The --real books (for example the EE book) are imported first, then a fixed set of
// dummy books with varied titles, lengths and one series. The Shelf view is captured at 1280x800 (light and dark) and
// at 1000x640, 720x520, 1600x1000 and 1920x1000 (light; the last also scrolled to the bottom shelf), as OUTDIR/PREFIX-WxH-theme.png, plus the spine sizes on stdout.
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "ShelfView.hpp"

#include <QApplication>
#include <QDir>
#include <QPixmap>
#include <QScrollBar>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  if (argc < 3) {
    std::printf("usage: zreader_spine_shots OUTDIR PREFIX [--real FILE]...\n");
    return 2;
  }
  const QString out = QString::fromLocal8Bit(argv[1]);
  const QString prefix = QString::fromLocal8Bit(argv[2]);
  QStringList real;
  for (int i = 3; i < argc; ++i) {
    if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--real") && i + 1 < argc) {
      real << QString::fromLocal8Bit(argv[++i]);
    }
  }
  QDir().mkpath(out);
  QTemporaryDir data;
  qputenv("ZREADER_DATA_DIR", data.path().toUtf8());
  qputenv("ZREADER_NO_DIALOGS", "1");

  MainWindow::Options opts;
  opts.startScanner = false;
  MainWindow win(opts);
  if (!win.libraryOpened()) {
    std::printf("FAIL library\n");
    return 1;
  }
  win.resize(1280, 800);
  win.show();
  win.shelfAction()->trigger();
  QTest::qWait(300);

  for (const QString& f : std::as_const(real)) {
    win.library()->importBook(f);
  }
  // dummy books: title, author, words (short pamphlets to a very long one), in a fixed order
  struct Dummy {
    const char* title;
    const char* author;
    qint64 words;
    int series;
  };
  const QList<Dummy> dummies = {
      {"Moby Dick", "Herman Melville", 210000, 0},
      {"The Secret Garden", "Frances Hodgson Burnett", 80000, 0},
      {"Walden", "Henry David Thoreau", 112000, 0},
      {"The Republic", "Plato", 120000, 0},
      {"Persuasion", "Jane Austen", 83000, 0},
      {"A Short Pamphlet", "Ada Writer", 9000, 0},
      {"War and Peace", "Leo Tolstoy", 560000, 0},
      {"The Wind in the Willows", "Kenneth Grahame", 58000, 0},
      {"A Remarkably Long Title That Needs To Be Wrapped Over Two Lines", "Ada Writer", 150000, 0},
      {"Anna Karenina", "Leo Tolstoy", 350000, 0},
      {"Dr. Jekyll and Mr. Hyde", "Robert Louis Stevenson", 25000, 0},
      {"Leaves of Grass", "Walt Whitman", 70000, 0},
      {"Marmot Chronicle 1", "Bob Naturalist", 95000, 1},
      {"Marmot Chronicle 2", "Bob Naturalist", 99000, 2},
      {"Marmot Chronicle 3", "Bob Naturalist", 102000, 3},
      {"Crime and Punishment", "Fyodor Dostoevsky", 211000, 0},
  };
  const QString src = data.filePath(QStringLiteral("src"));
  QDir().mkpath(src);
  int n = 0;
  for (const Dummy& d : dummies) {
    const QString extra = d.series > 0 ? QStringLiteral("<meta name=\"calibre:series\" content=\"The Marmot Chronicles\"/>"
                                                        "<meta name=\"calibre:series_index\" content=\"%1\"/>")
                                             .arg(d.series)
                                       : QString();
    win.library()->importBook(writeSimpleEpub(src, QStringLiteral("dummy%1.epub").arg(n++), QString::fromUtf8(d.title),
                                              QString::fromUtf8(d.author), {QStringLiteral("Text of %1.").arg(d.title)},
                                              false, extra));
  }
  for (const BookRecord& b : win.library()->listBooks()) {
    for (const Dummy& d : dummies) {
      if (b.title == QString::fromUtf8(d.title)) {
        win.library()->setWordCount(b.id, d.words);
      }
    }
  }
  win.libraryWidget()->reload();
  emit win.libraryWidget()->libraryEdited();
  QTest::qWait(300);
  SpineShelfView* view = win.libraryWidget()->spineShelfView();
  std::printf("library: %d book(s)\n", int(win.library()->bookCount()));

  auto shot = [&](int w, int h, const QString& theme, bool bottom = false) {
    win.resize(w, h);
    win.setThemeId(theme);
    win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::Shelf);
    QTest::qWait(400);
    view->verticalScrollBar()->setValue(bottom ? view->verticalScrollBar()->maximum() : 0);
    QTest::qWait(200);
    const QString file = QStringLiteral("%1-%2x%3-%4%5.png").arg(prefix).arg(w).arg(h).arg(theme, bottom ? QStringLiteral("-bottom") : QString());
    const QPixmap pm = win.grab();
    pm.save(QDir(out).filePath(file));
    const shelf::Layout& l = view->layout();
    int minH = 100000, maxH = 0;
    for (const QRect& r : l.rects) {
      minH = std::min(minH, r.height());
      maxH = std::max(maxH, r.height());
    }
    std::printf("saved %s (%dx%d): view %dx%d, rowHeight %d, %d bay(s), %d rows/bay, spine height %d..%d\n", qPrintable(file),
                pm.width(), pm.height(), view->viewport()->width(), view->viewport()->height(), l.rowHeight, l.wall.bays,
                l.wall.sectionRows, minH, maxH);
  };
  shot(1280, 800, QStringLiteral("light"));
  shot(1280, 800, QStringLiteral("dark"));
  shot(1000, 640, QStringLiteral("light"));
  shot(720, 520, QStringLiteral("light"));
  shot(1600, 1000, QStringLiteral("light"));
  shot(1920, 1000, QStringLiteral("light"));
  shot(1920, 1000, QStringLiteral("light"), true);  // the bottom shelf: the Atlas and the ladder
  return 0;
}
