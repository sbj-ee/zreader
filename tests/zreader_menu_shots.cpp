// Saves screenshots of the menu bar: each menu (and its sub-menus) open on the main window, the Preferences
// tabs, the Library Statistics window and the right-click menus. Manual tool. Run under xvfb (no window
// manager there, so the menus are grabbed as widgets and composited onto a grab of the window):
//
//   zreader_menu_shots OUTDIR      (data dir: a fresh temp dir; never the real library)
#include "AppIcon.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "PreferencesDialog.hpp"
#include "ReaderWidget.hpp"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString out;

QString plain(QString s) { return s.remove(QLatin1Char('&')); }

QAction* findAction(const QMenu* m, const QString& text) {
  for (QAction* a : m->actions()) {
    if (plain(a->text()) == text) {
      return a;
    }
  }
  return nullptr;
}

// A grab of the window with `chain` drawn open: chain[0] hangs under its title in the menu bar, every further
// menu opens to the right of the entry that leads to it. `highlight` is the entry to mark in the last menu.
void shotMenus(MainWindow& win, const QString& file, const QList<QMenu*>& chain, const QString& highlight = {}) {
  QTest::qWait(150);
  QPixmap base = win.grab();
  QPainter p(&base);
  QPoint origin;
  QMenu* top = chain.first();
  const QRect titleRect = win.menuBar()->actionGeometry(top->menuAction());
  origin = win.menuBar()->mapTo(&win, titleRect.bottomLeft());
  QPoint pos = origin;
  for (int i = 0; i < chain.size(); ++i) {
    QMenu* m = chain.at(i);
    m->ensurePolished();
    m->resize(m->sizeHint());
    if (i + 1 == chain.size() && !highlight.isEmpty()) {
      m->setActiveAction(findAction(m, highlight));
    } else if (i + 1 < chain.size()) {
      m->setActiveAction(chain.at(i + 1)->menuAction());
    }
    const QPixmap shot = m->grab();
    p.drawPixmap(pos, shot);
    p.setPen(QColor(0, 0, 0, 90));
    p.drawRect(QRect(pos, shot.size() / shot.devicePixelRatio()).adjusted(0, 0, -1, -1));
    if (i + 1 < chain.size()) {
      const QRect ar = m->actionGeometry(chain.at(i + 1)->menuAction());
      pos = pos + QPoint(m->width() - 2, ar.top());
    }
  }
  // Mark the menu title in the bar.
  p.setPen(QPen(QColor(0x2b, 0x7f, 0xd6), 2));
  p.drawRect(QRect(win.menuBar()->mapTo(&win, titleRect.topLeft()), titleRect.size()));
  p.end();
  base.save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
}

void shotWidget(QWidget* w, const QString& file) {
  w->show();
  QTest::qWait(250);
  w->grab().save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
}
}  // namespace

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setWindowIcon(appIcon());
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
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
  win.resize(1100, 720);
  win.show();

  // A small library with covers, a couple of collections and a missing book (so Statistics has something to say).
  const QString src = data.filePath(QStringLiteral("src"));
  QDir().mkpath(src);
  const QStringList titles = {"The Long Book", "Field Notes on Marmots", "A Treatise on Tea", "Letters from the Orchard",
                              "Quartz and Other Stories", "The Lighthouse Keeper"};
  const QStringList authors = {"Ada Writer", "Bob Naturalist", "Ada Writer", "Carol Poet", "Dan Geologist", "Eve Novelist"};
  QStringList files;
  for (int i = 0; i < titles.size(); ++i) {
    files << writeSimpleEpub(src, QStringLiteral("book%1.epub").arg(i), titles.at(i), authors.at(i),
                             {QStringLiteral("Chapter text for %1, with the marmot.").arg(titles.at(i))}, true);
  }
  win.importPaths(files);
  win.service()->waitForIdle();
  QTest::qWait(500);
  const qint64 tag = win.libraryWidget()->createCollection(QStringLiteral("to-read"), CollectionKind::Tag);
  win.libraryWidget()->createCollection(QStringLiteral("Favourites"), CollectionKind::Shelf);
  const QList<BookRecord> books = win.library()->listBooks();
  win.libraryWidget()->addBooksToCollection({books.at(0).id, books.at(1).id}, tag);
  win.library()->addWatchFolder(src);
  QTest::qWait(300);

  win.grab().save(QDir(out).filePath(QStringLiteral("00-library-window.png")));

  auto menu = [&](const char* name) { return win.menu(QString::fromLatin1(name)); };
  shotMenus(win, "01-file-menu.png", {menu("fileMenu")});
  shotMenus(win, "02-library-menu.png", {menu("libraryMenu")});
  shotMenus(win, "03-view-menu.png", {menu("viewMenu")});
  shotMenus(win, "04-view-sort-menu.png", {menu("viewMenu"), menu("sortMenu")});
  shotMenus(win, "05-view-reading-mode-menu.png", {menu("viewMenu"), menu("readingModeMenu")});
  shotMenus(win, "06-view-theme-menu.png", {menu("viewMenu"), menu("themeMenu")});
  shotMenus(win, "07-view-zoom-menu.png", {menu("viewMenu"), menu("zoomMenu")});
  shotMenus(win, "08-reader-menu-library-page.png", {menu("readerMenu")});
  shotMenus(win, "09-help-menu.png", {menu("helpMenu")});

  // Preferences, three tabs.
  win.showPreferences(PreferencesDialog::General);
  shotWidget(win.preferencesDialog(), "10-preferences-general.png");
  win.showPreferences(PreferencesDialog::Reading);
  shotWidget(win.preferencesDialog(), "11-preferences-reading.png");
  win.showPreferences(PreferencesDialog::Shortcuts);
  shotWidget(win.preferencesDialog(), "12-preferences-shortcuts.png");
  win.preferencesDialog()->hide();

  // Statistics.
  {
    QDialog* st = win.buildStatisticsDialog();
    shotWidget(st, "13-library-statistics.png");
    delete st;
  }

  // Right-click menus.
  {
    const qint64 id = books.at(0).id;
    auto bm = win.libraryWidget()->bookContextMenu({id});
    QMenu* add = nullptr;
    for (QAction* a : bm->actions()) {
      if (a->menu()) {
        add = a->menu();
      }
    }
    bm->ensurePolished();
    bm->resize(bm->sizeHint());
    bm->setActiveAction(add ? add->menuAction() : nullptr);
    QPixmap shot(bm->width() + (add ? add->sizeHint().width() + 4 : 0), std::max(bm->height(), add ? add->sizeHint().height() + 40 : 0));
    shot.fill(win.palette().window().color());
    QPainter p(&shot);
    p.drawPixmap(0, 0, bm->grab());
    if (add) {
      add->ensurePolished();
      add->resize(add->sizeHint());
      const QRect ar = bm->actionGeometry(add->menuAction());
      p.drawPixmap(bm->width() - 2, ar.top(), add->grab());
    }
    p.end();
    shot.save(QDir(out).filePath(QStringLiteral("14-book-context-menu.png")));
    std::printf("saved 14-book-context-menu.png\n");

    QTreeWidgetItemIterator it(win.libraryWidget()->sidebar());
    QTreeWidgetItem* item = nullptr;
    while (*it) {
      if ((*it)->data(0, SidebarTree::KindRole).toInt() == SidebarTree::CollectionItem) {
        item = *it;
        break;
      }
      ++it;
    }
    auto sm = win.libraryWidget()->sidebarContextMenu(item);
    sm->ensurePolished();
    sm->resize(sm->sizeHint());
    sm->grab().save(QDir(out).filePath(QStringLiteral("15-sidebar-context-menu.png")));
    std::printf("saved 15-sidebar-context-menu.png\n");
  }

  // A dark theme (zterminal): File menu and the View > Theme menu, to show the menus follow the theme.
  win.setThemeId(QStringLiteral("zterminal"));
  QTest::qWait(300);
  shotMenus(win, "16-zterminal-view-menu.png", {menu("viewMenu"), menu("themeMenu")});
  win.setThemeId(QStringLiteral("dark"));
  QTest::qWait(300);
  shotMenus(win, "17-dark-library-menu.png", {menu("libraryMenu")});
  win.setThemeId(QStringLiteral("light"));

  // The reader menu with a book open (reading actions enabled), paged mode ticked.
  win.openBook(books.at(0).id);
  QTest::qWait(2500);
  win.pagedAction()->trigger();
  QTest::qWait(800);
  shotMenus(win, "18-reader-menu-reading.png", {menu("readerMenu")});
  shotMenus(win, "19-view-reading-mode-paged.png", {menu("viewMenu"), menu("readingModeMenu")});
  std::printf("done\n");
  return 0;
}
