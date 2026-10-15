// Screenshots for the v1-polish work, driven through the real MainWindow with a throwaway data dir
// (never the real library):
//
//   zreader_polish_shots OUTDIR --ee EE-Book.epub [--math-demo demo.epub] [--real FILE]...
//
// Run under xvfb-run. The EE-Book is imported into the temp library; --real books fill the library shots.
#include "AppearanceDialog.hpp"
#include <QCheckBox>
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "InfinitySpinner.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "ReaderWidget.hpp"
#include "WatchFoldersDialog.hpp"

#include <QApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPixmap>
#include <QScreen>
#include <QSignalSpy>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>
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
    QTest::qWait(20);
  }
  return cond();
}
void shot(QWidget* w, const QString& name, int settle = 300) {
  QTest::qWait(settle);
  QPixmap pm;
  if (QScreen* s = w->screen(); s && QGuiApplication::platformName() != QLatin1String("offscreen")) {
    pm = s->grabWindow(w->window()->winId());
  }
  if (pm.isNull()) {
    pm = w->window()->grab();
  }
  const QString path = QDir(g_out).filePath(name + QStringLiteral(".png"));
  std::printf("%s %s (%dx%d)\n", pm.save(path) ? "shot" : "FAILED-shot", qPrintable(path), pm.width(), pm.height());
}
QVariant eval(MainWindow& win, const QString& js) {
  QVariant r;
  bool done = false;
  win.reader()->evaluate(js, [&](const QVariant& v) {
    r = v;
    done = true;
  });
  waitFor([&] { return done; }, 10000);
  return r;
}
void openBook(MainWindow& win, qint64 id) {
  win.openBook(id);
  waitFor([&] { return !win.reader()->isLoading() && win.reader()->hasBook(); }, 60000);
  QTest::qWait(1200);
}
void gotoChapter(MainWindow& win, int index, qint64 offset = 0) {
  QSignalSpy loaded(win.reader(), &ReaderWidget::chapterLoaded);
  win.reader()->jumpTo(win.reader()->book()->spine().at(index).href, offset);
  if (index != win.reader()->spineIndex() || loaded.isEmpty()) {
    loaded.wait(20000);
  }
  QTest::qWait(1200);
}
int chapterIndex(MainWindow& win, const QString& suffix) {
  for (int i = 0; i < win.reader()->spineCount(); ++i) {
    if (win.reader()->book()->spine().at(i).href.endsWith(suffix)) {
      return i;
    }
  }
  return -1;
}
void setPaged(MainWindow& win, bool paged, int cols) {
  ReaderSettings s = win.readerSettings();
  s.paged = paged;
  s.columns = cols;
  win.applyReaderSettings(s);
  QTest::qWait(700);
}
void theme(MainWindow& win, const char* id) {
  win.setThemeId(QString::fromLatin1(id));
  QTest::qWait(500);
}
// Scrolls the first element matching `selector` to the middle of the view (continuous mode).
void centreOn(MainWindow& win, const QString& selector) {
  eval(win, QStringLiteral("(function(){var e=document.querySelector('%1');if(e){e.scrollIntoView({block:'center'});}return 1;})()").arg(selector));
  QTest::qWait(500);
}
qint64 importOne(MainWindow& win, const QString& path) {
  const ImportResult r = win.library()->importBook(path);
  return r.ok() ? r.bookId : -1;
}
}  // namespace

int main(int argc, char** argv) {
  registerEpubScheme();
  qputenv("ZREADER_NO_DIALOGS", "1");
  QTemporaryDir dataDir, srcDir, emptyMj;
  if (!dataDir.isValid() || argc < 3) {
    std::fprintf(stderr, "usage: zreader_polish_shots OUTDIR --ee EE-Book.epub [--math-demo FILE] [--real FILE]...\n");
    return 2;
  }
  qputenv("ZREADER_DATA_DIR", dataDir.path().toUtf8());
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader-polish-shots"));
  QApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  g_out = QString::fromLocal8Bit(argv[1]);
  QDir().mkpath(g_out);
  QString ee, demo;
  QStringList real;
  for (int i = 2; i < argc; ++i) {
    const QString a = QString::fromLocal8Bit(argv[i]);
    if (a == QLatin1String("--ee") && i + 1 < argc) {
      ee = QString::fromLocal8Bit(argv[++i]);
    } else if (a == QLatin1String("--math-demo") && i + 1 < argc) {
      demo = QString::fromLocal8Bit(argv[++i]);
    } else if (a == QLatin1String("--real") && i + 1 < argc) {
      real << QString::fromLocal8Bit(argv[++i]);
    }
  }
  const bool onlyLibrary = qEnvironmentVariableIsSet("ZR_SHOTS_LIBRARY_ONLY");
  const bool onlyMath = qEnvironmentVariableIsSet("ZR_SHOTS_MATH_ONLY");

  MainWindow::Options opts;
  opts.startScanner = false;
  MainWindow win(opts);
  check(win.libraryOpened(), "library opens in the temp data dir");
  win.resize(1180, 780);
  win.show();
  check(QTest::qWaitForWindowExposed(&win), "window exposed");

  const QString src = srcDir.path();
  const qint64 subsup = importOne(win, testing::writeSubSupBook(src, QStringLiteral("subsup.epub")));
  const qint64 eeId = ee.isEmpty() ? -1 : importOne(win, ee);
  const qint64 demoId = demo.isEmpty() ? -1 : importOne(win, demo);
  QList<qint64> realIds;
  for (const QString& r : real) {
    const qint64 id = importOne(win, r);
    if (id > 0) {
      realIds << id;
    }
  }
  win.libraryWidget()->reload();

  if (!onlyLibrary) {
    // ---- stacked sub/sup: EE-Book chapter 4 has the most adjacent pairs ----
    if (eeId > 0 && !onlyMath) {
      openBook(win, eeId);
      if (win.reader()->panelVisible()) {
        win.reader()->showPanel(-1);
      }
      const int ch4 = chapterIndex(win, QStringLiteral("ch004.xhtml"));
      const int ch12 = chapterIndex(win, QStringLiteral("ch012.xhtml"));
      check(ch4 >= 0 && ch12 >= 0, "EE-Book chapters found");
      setPaged(win, false, 1);
      for (const char* t : {"light", "dark"}) {
        theme(win, t);
        gotoChapter(win, ch4);
        centreOn(win, QStringLiteral(".zr-ss"));
        shot(&win, QStringLiteral("stacked-subsup-eebook-%1").arg(QLatin1String(t)));
      }
      // Paged mode: one page and a two-page spread, light and dark.
      for (const char* t : {"light", "dark"}) {
        theme(win, t);
        setPaged(win, true, 1);
        gotoChapter(win, ch12);
        eval(win, QStringLiteral("window.__zr.gotoPage(3)"));
        QTest::qWait(500);
        shot(&win, QStringLiteral("paged-1page-eebook-%1").arg(QLatin1String(t)), 500);
        setPaged(win, true, 2);
        eval(win, QStringLiteral("window.__zr.gotoPage(2)"));
        QTest::qWait(500);
        shot(&win, QStringLiteral("paged-2page-eebook-%1").arg(QLatin1String(t)), 500);
      }
      setPaged(win, false, 1);
      theme(win, "light");

      // Font picker: the Appearance dialog, with the font list open.
      win.reader()->appearanceAction()->trigger();
      QTest::qWait(400);
      if (auto* dlg = win.findChild<AppearanceDialog*>()) {
        dlg->move(win.x() + 40, win.y() + 60);
        shot(dlg, QStringLiteral("font-picker-dialog"));
        dlg->fontCombo()->showPopup();
        QTest::qWait(500);
        if (QWidget* popup = dlg->fontCombo()->view()->window(); popup && popup != dlg) {
          const QPixmap pm = popup->grab();
          if (!pm.isNull() && pm.save(QDir(g_out).filePath(QStringLiteral("font-picker-list.png")))) {
            std::printf("shot font-picker-list.png (%dx%d)\n", pm.width(), pm.height());
          }
        }
        dlg->fontCombo()->hidePopup();
        // Pick a different family and show the page in it.
        const int idx = dlg->fontCombo()->findData(QStringLiteral("DejaVu Sans"));
        if (idx >= 0) {
          dlg->fontCombo()->setCurrentIndex(idx);
        }
        dlg->pagedCheck()->setChecked(true);
        dlg->columnsCombo()->setCurrentIndex(1);
        QTest::qWait(600);
        shot(dlg, QStringLiteral("font-picker-dialog-paged-two-page"));
        dlg->pagedCheck()->setChecked(false);
        dlg->close();
      }
      gotoChapter(win, ch4);
      shot(&win, QStringLiteral("font-picker-applied"));
      ReaderSettings fs = win.readerSettings();
      fs.fontFamily = QStringLiteral("Serif");
      win.applyReaderSettings(fs);

      // Search panel after the snippet fix.
      win.reader()->showPanel(2);
      win.reader()->runSearch(QStringLiteral("capacitor"));
      QTest::qWait(500);
      shot(&win, QStringLiteral("search-panel-rows"));
      win.reader()->showPanel(-1);
    }

    // ---- MathML: fixture and demo, CSS fallback ("before") vs MathJax ("after") ----
    struct MathSet { qint64 id; const char* name; int chapter; };
    const MathSet sets[] = {{subsup, "fixture", 1}, {demoId, "ee-demo", 1}};
    for (const MathSet& m : sets) {
      if (m.id <= 0) {
        continue;
      }
      openBook(win, m.id);
      if (win.reader()->panelVisible()) {
        win.reader()->showPanel(-1);
      }
      setPaged(win, false, 1);
      for (const char* t : {"light", "dark"}) {
        theme(win, t);
        qputenv("ZREADER_MATHJAX_DIR", emptyMj.path().toUtf8());  // no MathJax: the CSS layout
        gotoChapter(win, m.chapter == 0 ? 0 : 0);
        gotoChapter(win, m.chapter);
        shot(&win, QStringLiteral("math-%1-before-css-%2").arg(QLatin1String(m.name), QLatin1String(t)));
        qunsetenv("ZREADER_MATHJAX_DIR");
        gotoChapter(win, m.chapter == 0 && win.reader()->spineCount() > 1 ? 1 : 0);
        gotoChapter(win, m.chapter);
        waitFor([&] { return eval(win, QStringLiteral("window.__zr.mathState()")).toString().startsWith(QLatin1String("ok")); }, 30000);
        QTest::qWait(500);
        shot(&win, QStringLiteral("math-%1-after-mathjax-%2").arg(QLatin1String(m.name), QLatin1String(t)));
      }
      theme(win, "light");
    }
    // The stacked pair in the fixture next to its source (chapter 1).
    if (subsup > 0) {
      openBook(win, subsup);
      gotoChapter(win, 0);
      centreOn(win, QStringLiteral("#stackcmp"));
      shot(&win, QStringLiteral("stacked-subsup-fixture"));
    }

    // ---- watch-folder dialog ----
    if (!onlyMath) {
      const QString watch = srcDir.filePath(QStringLiteral("watch-books"));
      QDir().mkpath(watch);
      testing::writeSimpleEpub(watch, QStringLiteral("w1.epub"), QStringLiteral("Watched One"), QStringLiteral("A"), {QStringLiteral("x")});
      win.library()->addWatchFolder(watch, true, false);
      win.library()->addWatchFolder(QStringLiteral("/mnt/nas/eLibrary"), true, true);
      WatchFoldersDialog dlg(win.library(), win.service(), &win);
      dlg.show();
      QTest::qWait(300);
      shot(&dlg, QStringLiteral("watch-folders-dialog"));
      dlg.close();
      for (const WatchFolder& f : win.library()->watchFolders()) {
        win.library()->removeWatchFolder(f.id);
      }
    }
  }

  if (onlyMath) {
    win.close();
    return g_failures ? 1 : 0;
  }
  // ---- library views with real books ----
  win.showLibrary();
  win.libraryWidget()->reload();
  if (!realIds.isEmpty() || eeId > 0) {
    // Open a couple of books so the Continue Reading shelf has entries.
    QList<qint64> toOpen = realIds.mid(0, 2);
    if (toOpen.isEmpty() && eeId > 0) {
      toOpen << eeId;
    }
    for (qint64 id : toOpen) {
      openBook(win, id);
      win.reader()->saveNow();
      win.showLibrary();
    }
    win.libraryWidget()->reload();
  }
  win.setViewMode(LibraryWidget::ViewMode::Grid);
  theme(win, "light");
  shot(&win, QStringLiteral("library-grid-covers-light"), 800);
  theme(win, "dark");
  shot(&win, QStringLiteral("library-grid-covers-dark"), 600);
  theme(win, "light");
  win.setViewMode(LibraryWidget::ViewMode::List);
  shot(&win, QStringLiteral("library-list-light"), 600);
  win.setViewMode(LibraryWidget::ViewMode::Grid);
  shot(&win, QStringLiteral("library-continue-reading-shelf"), 600);

  // ---- indexing status: a fresh import of the biggest book, caught while "Indexing" shows ----
  if (!onlyLibrary && !ee.isEmpty()) {
    QTemporaryDir d2;
    MainWindow::Options o2;
    o2.library.dbPath = d2.filePath(QStringLiteral("library.db"));
    o2.library.booksDir = d2.filePath(QStringLiteral("books"));
    o2.startScanner = false;
    MainWindow w2(o2);
    w2.resize(1180, 780);
    w2.move(win.x() + 20, win.y() + 20);
    w2.show();
    QTest::qWait(400);
    QStringList seen;
    bool tookImporting = false, tookIndexing = false;
    QObject::connect(w2.service(), &LibraryService::statusMessage, &w2, [&](const QString& m) { seen << m; });
    w2.importPaths({ee, srcDir.filePath(QStringLiteral("subsup.epub"))});
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 120000 && w2.isBusy()) {
      QTest::qWait(15);
      const QString text = w2.busyLabel()->text();
      if (!tookImporting && text.startsWith(QLatin1String("Importing")) && text.contains(QLatin1String("EE-Book"))) {
        shot(&w2, QStringLiteral("status-importing"), 0);
        tookImporting = true;
      }
      if (!tookIndexing && text.startsWith(QLatin1String("Indexing"))) {
        shot(&w2, QStringLiteral("status-indexing"), 0);
        tookIndexing = true;
      }
    }
    std::printf("status texts: %s\n", qPrintable(seen.join(QStringLiteral(" | "))));
    check(tookImporting, "captured the Importing phase");
    check(tookIndexing, "captured the Indexing phase");
    w2.close();
  }
  win.close();
  std::printf("%d failure(s)\n", g_failures);
  return g_failures ? 1 : 0;
}
