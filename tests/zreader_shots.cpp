// Drives the real MainWindow in-process and saves screenshots: library grid and
// list, collections, search, the reader in every theme, contents panel, in-book
// search, and the spinner during an import and during book loading. Manual tool
// (also an end-to-end smoke test). Run under xvfb or QT_QPA_PLATFORM=offscreen:
//
//   zreader_shots OUTDIR [--epub FILE]...   (data dir: a fresh temp dir; never the real library)
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "InfinitySpinner.hpp"
#include "MainWindow.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPixmap>
#include <QScreen>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QWebEngineView>

#include <cstdio>
#include <functional>

using namespace zreader;

namespace {
QString g_out;
int g_failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

bool waitFor(const std::function<bool()>& cond, int timeoutMs = 30000) {
  QElapsedTimer t;
  t.start();
  while (!cond() && t.elapsed() < timeoutMs) {
    QTest::qWait(25);
  }
  return cond();
}

void shot(QWidget* w, const QString& name) {
  QTest::qWait(250);
  QPixmap pm;
  if (QScreen* s = w->screen(); s && QGuiApplication::platformName() != QLatin1String("offscreen")) {
    pm = s->grabWindow(w->window()->winId());
  }
  if (pm.isNull()) {
    pm = w->window()->grab();
  }
  const QString path = QDir(g_out).filePath(name + QStringLiteral(".png"));
  const bool ok = pm.save(path);
  std::printf("%s %s (%dx%d)\n", ok ? "shot" : "FAILED-shot", qPrintable(path), pm.width(), pm.height());
}

void openAndWait(MainWindow& win, qint64 id, int settleMs = 900) {
  win.openBook(id);
  waitFor([&] { return !win.reader()->isLoading() && win.reader()->hasBook(); }, 60000);
  QElapsedTimer t;
  t.start();
  const int idx = win.reader()->spineIndex();
  waitFor([&] { return win.reader()->spineIndex() == idx && !win.reader()->isLoading(); }, 5000);
  QTest::qWait(settleMs);
}
}  // namespace

int main(int argc, char** argv) {
  registerEpubScheme();
  qputenv("ZREADER_NO_DIALOGS", "1");
  QTemporaryDir dataDir;
  QTemporaryDir srcDir;
  if (!dataDir.isValid() || !srcDir.isValid() || argc < 2) {
    std::fprintf(stderr, "usage: zreader_shots OUTDIR [--epub FILE]...\n");
    return 2;
  }
  qputenv("ZREADER_DATA_DIR", dataDir.path().toUtf8());
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader-shots"));
  QApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  g_out = QString::fromLocal8Bit(argv[1]);
  QDir().mkpath(g_out);
  QStringList realBooks;
  for (int i = 2; i + 1 < argc; ++i) {
    if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--epub")) {
      realBooks << QString::fromLocal8Bit(argv[++i]);
    }
  }

  // Generated books (a long pdf2epub-style text book, a few with covers and without).
  const QString src = srcDir.path();
  const QString longBook = testing::writeLongBook(src, QStringLiteral("long-book.epub"), 6, 40);
  QStringList books = {longBook, testing::writeSubSupBook(src, QStringLiteral("subsup.epub"))};
  struct Spec { const char* file; const char* title; const char* author; bool cover; };
  const Spec specs[] = {
      {"a.epub", "Signals and Systems", "Alan Oppenheim", true},
      {"b.epub", "The Art of Electronics", "Paul Horowitz, Winfield Hill", true},
      {"c.epub", "Gödel, Escher, Bach", "Douglas Hofstadter", false},
      {"d.epub", "A Field Guide to Wireless", "Ada Writer", true},
      {"e.epub", "Practical Filter Design", "Zoë Larsen", false},
  };
  for (const Spec& s : specs) {
    books << testing::writeSimpleEpub(src, QString::fromLatin1(s.file), QString::fromUtf8(s.title),
                                      QString::fromUtf8(s.author),
                                      {QStringLiteral("A short test book about %1.").arg(QString::fromUtf8(s.title)),
                                       QStringLiteral("Second paragraph with the word marmalade in it.")},
                                      s.cover);
  }
  books << testing::writePdf2EpubStyle(src, QStringLiteral("scanned_manual_v2.epub"), 4);

  MainWindow::Options opts;
  opts.startScanner = false;
  MainWindow win(opts);
  check(win.libraryOpened(), "library opens in the temp data dir");
  win.resize(1180, 760);
  win.show();
  QTest::qWait(300);
  shot(&win, QStringLiteral("00-empty-library"));

  // Import (shows the spinner), then capture it mid-import with the biggest book.
  win.importPaths(books);
  check(waitFor([&] { return win.isBusy(); }, 5000), "spinner busy while importing");
  QTest::qWait(150);
  shot(&win, QStringLiteral("01-import-spinner"));
  check(waitFor([&] { return !win.isBusy(); }, 120000), "import finished");
  QTest::qWait(400);
  check(win.library()->bookCount() == books.size(), "all books imported");

  if (!realBooks.isEmpty()) {
    win.importPaths(realBooks);
    QTest::qWait(300);
    shot(&win, QStringLiteral("02-import-big-book-spinner"));
    check(waitFor([&] { return !win.isBusy(); }, 300000), "big import finished");
    QTest::qWait(500);
  }

  // Collections.
  win.libraryWidget()->createCollection(QStringLiteral("Reference"), CollectionKind::Tag);
  const qint64 shelfId = win.libraryWidget()->createCollection(QStringLiteral("To read"), CollectionKind::Shelf);
  QList<qint64> ids;
  for (const BookRecord& b : win.library()->listBooks()) {
    if (b.title.contains(QLatin1String("Signals")) || b.title.contains(QLatin1String("Electronics"))) {
      ids << b.id;
    }
  }
  win.libraryWidget()->addBooksToCollection(ids, shelfId);
  win.libraryWidget()->showAllBooks();
  QTest::qWait(300);
  shot(&win, QStringLiteral("10-library-grid"));
  win.setViewMode(LibraryWidget::ViewMode::List);
  QTest::qWait(300);
  shot(&win, QStringLiteral("11-library-list"));
  win.setViewMode(LibraryWidget::ViewMode::Grid);
  win.libraryWidget()->showCollection(shelfId);
  QTest::qWait(300);
  shot(&win, QStringLiteral("12-collection-shelf"));
  win.libraryWidget()->showAllBooks();

  // Library search.
  win.searchBox()->setText(QStringLiteral("filter"));
  QTest::qWait(500);
  check(win.libraryWidget()->model()->bookCount() == 1, "library search finds one book for 'filter'");
  shot(&win, QStringLiteral("13-library-search"));
  win.searchBox()->clear();
  QTest::qWait(400);

  // Reader: the long text-only book.
  qint64 longId = -1;
  qint64 eeId = -1;
  for (const BookRecord& b : win.library()->listBooks()) {
    if (b.title == QLatin1String("The Long Book")) {
      longId = b.id;
    }
    if (b.title.contains(QLatin1String("EE")) || b.title.contains(QLatin1String("Electrical"))) {
      eeId = b.id;
    }
  }
  check(longId > 0, "found the long book");
  win.openBook(longId);
  QTest::qWait(120);
  shot(&win, QStringLiteral("20-loading-book-spinner"));
  waitFor([&] { return !win.reader()->isLoading() && win.reader()->hasBook(); }, 60000);
  QTest::qWait(1500);
  for (const char* theme : {"light", "sepia", "dark", "zterminal"}) {
    win.setThemeId(QString::fromLatin1(theme));
    QTest::qWait(700);
    shot(&win, QStringLiteral("21-reader-%1").arg(QString::fromLatin1(theme)));
  }
  win.setThemeId(QStringLiteral("light"));
  QTest::qWait(500);

  // Contents panel and search panel.
  win.reader()->showPanel(0);
  QTest::qWait(500);
  shot(&win, QStringLiteral("22-reader-contents"));
  win.reader()->nextChapter();
  QTest::qWait(1200);
  win.reader()->showPanel(2);
  win.reader()->searchEdit()->setText(QStringLiteral("zeitgeist"));
  win.reader()->runSearch(QStringLiteral("zeitgeist"));
  QTest::qWait(300);
  check(win.reader()->searchResults()->count() == 6, "in-book search finds the 6 chapter markers");
  win.reader()->searchResults()->setCurrentRow(3);
  win.reader()->searchResults()->itemActivated(win.reader()->searchResults()->item(3));
  QTest::qWait(1500);
  check(win.reader()->spineIndex() == 3, "search hit jumped to chapter 4");
  shot(&win, QStringLiteral("23-reader-search"));
  win.reader()->addBookmark();
  QTest::qWait(300);
  win.reader()->showPanel(1);
  QTest::qWait(300);
  check(win.reader()->bookmarkList()->count() == 1, "bookmark added");
  shot(&win, QStringLiteral("24-reader-bookmarks"));
  win.reader()->showPanel(-1);

  // Position: scroll, close, reopen.
  win.reader()->evaluate(QStringLiteral("window.scrollTo(0, 3000); 1"), nullptr);
  QTest::qWait(2500);
  const qint64 savedOffset = win.reader()->currentOffset();
  const int savedIdx = win.reader()->spineIndex();
  std::printf("info position before closing: chapter %d offset %lld\n", savedIdx, static_cast<long long>(savedOffset));
  win.showLibrary();
  QTest::qWait(300);
  const auto st = win.library()->readingState(longId);
  check(st && st->charOffset > 0, "reading position saved");
  win.libraryWidget()->showAllBooks();
  QTest::qWait(300);
  shot(&win, QStringLiteral("14-library-continue-reading"));
  win.openBook(longId);
  waitFor([&] { return !win.reader()->isLoading() && win.reader()->hasBook(); }, 60000);
  QTest::qWait(1800);
  check(win.reader()->spineIndex() == savedIdx, "reopen restores the chapter");
  shot(&win, QStringLiteral("25-reader-restored-position"));
  win.showLibrary();

  if (eeId > 0) {
    openAndWait(win, eeId, 2500);
    win.reader()->showPanel(0);
    QTest::qWait(500);
    shot(&win, QStringLiteral("30-ee-book-contents"));
    win.reader()->nextChapter();
    win.reader()->nextChapter();
    QTest::qWait(2500);
    win.reader()->showPanel(-1);
    shot(&win, QStringLiteral("31-ee-book-reader"));
    win.reader()->showPanel(2);
    win.reader()->searchEdit()->setText(QStringLiteral("impedance"));
    win.reader()->runSearch(QStringLiteral("impedance"));
    QTest::qWait(300);
    check(win.reader()->searchResults()->count() > 0, "EE-Book search has hits");
    shot(&win, QStringLiteral("32-ee-book-search"));
    win.showLibrary();
  }

  // Subscripts, superscripts and MathML: the fixture and a real EE-Book chapter.
  {
    qint64 subsupId = -1;
    for (const BookRecord& b : win.library()->listBooks()) {
      if (b.title == QLatin1String("Sub, Sup and Math")) {
        subsupId = b.id;
      }
    }
    check(subsupId > 0, "found the sub/sup fixture");
    const auto scrollTo = [&](const char* needle) {
      win.reader()->evaluate(
          QStringLiteral("(function(){var e=Array.prototype.slice.call(document.querySelectorAll('p,h1,h2')).filter(function(p){"
                         "return p.textContent.indexOf('%1')>=0;})[0];"
                         "if(e){window.scrollTo(0,e.getBoundingClientRect().top+window.scrollY-110);}return !!e;})()")
              .arg(QString::fromLatin1(needle)),
          nullptr);
      QTest::qWait(900);
    };
    if (subsupId > 0) {
      win.setThemeId(QStringLiteral("light"));
      openAndWait(win, subsupId, 1500);
      win.reader()->showPanel(-1);
      win.reader()->jumpTo(win.reader()->book()->spine().at(0).href, 0);
      QTest::qWait(1500);
      shot(&win, QStringLiteral("subsup-fixture"));
      win.setThemeId(QStringLiteral("dark"));
      QTest::qWait(500);
      shot(&win, QStringLiteral("subsup-fixture-dark"));
      win.setThemeId(QStringLiteral("light"));
      win.reader()->jumpTo(win.reader()->book()->spine().at(1).href, 0);
      QTest::qWait(1800);
      shot(&win, QStringLiteral("mathml-fixture"));
      win.showLibrary();
    }
    if (eeId > 0) {
      // Chapter 9 (Electromagnetics), the paragraph with 8.854 x 10^-12 and C/m^3: about the densest
      // sub/superscript prose in the book (ch012.xhtml has 656 <sub> and 345 <sup>).
      openAndWait(win, eeId, 1500);
      const auto& spine = win.reader()->book()->spine();
      int eeIdx = -1;
      for (int i = 0; i < int(spine.size()); ++i) {
        if (spine.at(i).href.endsWith(QLatin1String("ch012.xhtml"))) {
          eeIdx = i;
        }
      }
      check(eeIdx >= 0, "EE-Book ch012.xhtml in the spine");
      if (eeIdx >= 0) {
        win.setThemeId(QStringLiteral("light"));
        win.reader()->showPanel(-1);
        win.reader()->jumpTo(spine.at(eeIdx).href, 0);
        QTest::qWait(3000);
        scrollTo("8.854");
        shot(&win, QStringLiteral("subsup-ee-book-light"));
        win.setThemeId(QStringLiteral("dark"));
        QTest::qWait(600);
        shot(&win, QStringLiteral("subsup-ee-book-dark"));
        // The same spot with the publisher's own styling.
        ReaderSettings rs = win.reader()->settings();
        rs.publisherStyles = true;
        win.reader()->setSettings(rs);
        win.setThemeId(QStringLiteral("light"));
        QTest::qWait(900);
        shot(&win, QStringLiteral("subsup-ee-book-publisher-styles"));
      }
      win.showLibrary();
    }
  }

  win.close();
  std::printf("%s\n", g_failures ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED");
  return g_failures ? 1 : 0;
}
