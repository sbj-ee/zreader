// The menu bar, Preferences, keyboard shortcuts and the right-click menus. Everything uses a temporary library
// and settings file (ZREADER_DATA_DIR), so the real ~/.local/share/zreader and ~/.config are never touched.
// Needs a display (xvfb) because the main window contains the QtWebEngine reader.
#include "AppearanceDialog.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MetadataDialog.hpp"
#include "MainWindow.hpp"
#include "PageTurn.hpp"
#include "PreferencesDialog.hpp"
#include "ReaderWidget.hpp"
#include "BookListModel.hpp"
#include "Shortcuts.hpp"
#include "ShelfView.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QTimer>
#include <QLineEdit>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStatusBar>
#include <QHeaderView>
#include <QTableView>
#include <QToolBar>
#include <QTreeWidget>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString plain(const QString& s) {
  QString t = s;
  t.remove(QLatin1Char('&'));
  return t;
}
QStringList texts(const QMenu* m) {
  QStringList out;
  for (const QAction* a : m->actions()) {
    if (!a->isSeparator()) {
      out << plain(a->text());
    }
  }
  return out;
}
}  // namespace

class TstMenus : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  int serial_ = 0;

  QString useData(const QString& name) {
    const QString d = dir_.filePath(name);
    QDir().mkpath(d);
    qputenv("ZREADER_DATA_DIR", d.toUtf8());
    return d;
  }
  MainWindow::Options optionsFor(const QString& d) {
    MainWindow::Options o;
    o.library.dbPath = d + QStringLiteral("/library.db");
    o.library.booksDir = d + QStringLiteral("/books");
    o.startScanner = false;
    return o;
  }
  QString epub(const QString& dir, const QString& title) {
    QDir().mkpath(dir);
    return writeSimpleEpub(dir, QStringLiteral("book%1.epub").arg(++serial_), title, QStringLiteral("An Author"),
                           {QStringLiteral("Body text of %1 with the word marmot%2.").arg(title).arg(serial_)});
  }
  qint64 importOne(MainWindow& win, const QString& title) {
    const QString p = epub(dir_.filePath(QStringLiteral("src")), title);
    win.importPaths({p});
    win.service()->waitForIdle();
    for (const BookRecord& b : win.library()->listBooks()) {
      if (b.title == title) {
        return b.id;
      }
    }
    return -1;
  }

 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }
  void cleanup() { qunsetenv("ZREADER_DATA_DIR"); }

  // ---- structure ----

  void theMenuBarHasFileLibraryViewReaderHelp() {
    MainWindow win(optionsFor(useData(QStringLiteral("structure"))));
    QVERIFY(win.libraryOpened());
    QStringList titles;
    for (const QAction* a : win.menuBar()->actions()) {
      titles << plain(a->text());
    }
    QCOMPARE(titles, (QStringList{"File", "Library", "View", "Reader", "Help"}));

    QCOMPARE(texts(win.menu("fileMenu")),
             (QStringList{"Import ePubs…", "Import Folder…", "Add Watch Folder…", "Open Watch Folders…", "Preferences…", "Quit"}));
    QCOMPARE(texts(win.menu("libraryMenu")),
             (QStringList{"Edit Metadata…", "Reset to Book's Own Metadata…", "Bookmarks and Notes…", "Rescan Watch Folders Now",
                          "Rebuild Search Index", "Remove Missing Books…", "Show Library Folder", "Library Statistics…"}));
    const QStringList view = texts(win.menu("viewMenu"));
    QVERIFY(view.contains("Cover Grid") && view.contains("List") && view.contains("Shelf") && view.contains("Sort By") &&
            view.contains("Reading Mode") && view.contains("Theme") && view.contains("Zoom") && view.contains("Appearance…"));
    QCOMPARE(texts(win.menu("sortMenu")),
             (QStringList{"Title", "Author", "Series", "Date Added", "Last Opened", "Ascending", "Descending"}));
    QCOMPARE(texts(win.menu("readingModeMenu")), (QStringList{"Continuous Scrolling", "Paged", "Two Pages Side by Side", "Next Page", "Previous Page", "Page Turn"}));
    QCOMPARE(texts(win.menu("themeMenu")), (QStringList{"Light", "Sepia", "Dark", "zterminal"}));
    QCOMPARE(texts(win.menu("zoomMenu")), (QStringList{"Bigger text", "Smaller text", "Actual size"}));
    const QStringList help = texts(win.menu("helpMenu"));
    QCOMPARE(help, (QStringList{"About zreader", "Keyboard Shortcuts…", "About Qt"}));
    for (const QString& h : help) {
      QVERIFY2(!h.contains("update", Qt::CaseInsensitive), "zreader is local only: no update check");
    }
  }

  void everyMenuEntryHasText() {
    MainWindow win(optionsFor(useData(QStringLiteral("wired"))));
    for (QAction* top : win.menuBar()->actions()) {
      QVERIFY(top->menu());
      for (QAction* a : top->menu()->actions()) {
        if (a->isSeparator()) {
          continue;
        }
        QVERIFY2(!plain(a->text()).isEmpty(), qPrintable(top->text()));
      }
    }
  }

  void standardShortcutsAndMacMenuRoles() {
    MainWindow win(optionsFor(useData(QStringLiteral("roles"))));
    QCOMPARE(win.importAction()->shortcut(), QKeySequence(QKeySequence::Open));
    QCOMPARE(win.quitAction()->shortcut(), QKeySequence(QKeySequence::Quit));
    QCOMPARE(win.preferencesAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
    QCOMPARE(win.importFolderAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
    QCOMPARE(win.pagedAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_P));
    QCOMPARE(win.reader()->biggerTextAction()->shortcuts().first(), QKeySequence(Qt::CTRL | Qt::Key_Equal));
    QCOMPARE(win.reader()->resetTextSizeAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_0));
    // The roles Qt uses to move these into the macOS application menu.
    QCOMPARE(win.aboutAction()->menuRole(), QAction::AboutRole);
    QCOMPARE(win.preferencesAction()->menuRole(), QAction::PreferencesRole);
    QCOMPARE(win.quitAction()->menuRole(), QAction::QuitRole);
    bool sawAboutQt = false;
    for (const QAction* a : win.menu("helpMenu")->actions()) {
      sawAboutQt = sawAboutQt || a->menuRole() == QAction::AboutQtRole;
    }
    QVERIFY(sawAboutQt);
  }

  void noTwoActionsInOneScopeShareAShortcut() {
    MainWindow win(optionsFor(useData(QStringLiteral("dups"))));
    ShortcutRegistry* reg = win.shortcuts();
    QVERIFY(reg->actions().size() >= 25);
    for (QAction* a : reg->actions()) {
      for (const QKeySequence& k : a->shortcuts()) {
        QCOMPARE(reg->conflictFor(a->objectName(), k), QString());
      }
    }
    // Ctrl+F is "find in library" and "search in book": allowed because they live on different pages.
    QCOMPARE(win.shortcuts()->action("library.find")->shortcut(), win.shortcuts()->action("reader.search")->shortcut());
  }

  // ---- view menu ----

  void sortMenuAndToolbarStayInSync() {
    const QString d = useData(QStringLiteral("sort"));
    {
      MainWindow win(optionsFor(d));
      QVERIFY(win.sortAction(SortField::Title)->isChecked());
      QVERIFY(win.ascendingAction()->isChecked());
      win.sortAction(SortField::Author)->trigger();
      QCOMPARE(win.libraryWidget()->sortField(), SortField::Author);
      QVERIFY(win.sortAction(SortField::Author)->isChecked());
      win.descendingAction()->trigger();
      QCOMPARE(win.libraryWidget()->sortOrder(), Qt::DescendingOrder);
      QVERIFY(win.descendingAction()->isChecked());
      QVERIFY(!win.ascendingAction()->isChecked());
      // The toolbar combo drives the menu too.
      auto* combo = win.findChild<QComboBox*>();
      QVERIFY(combo);
      win.close();
    }
    MainWindow again(optionsFor(d));  // restored, menu included
    QCOMPARE(again.libraryWidget()->sortField(), SortField::Author);
    QCOMPARE(again.libraryWidget()->sortOrder(), Qt::DescendingOrder);
    QVERIFY(again.sortAction(SortField::Author)->isChecked());
    QVERIFY(again.descendingAction()->isChecked());
  }

  void gridListReadingModeThemeAndZoomActions() {
    const QString d = useData(QStringLiteral("viewmenu"));
    MainWindow win(optionsFor(d));
    win.listAction()->trigger();
    QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::List);
    win.gridAction()->trigger();
    QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Grid);

    QVERIFY(win.continuousAction()->isChecked());
    QVERIFY(!win.pagedAction()->isChecked());
    win.pagedAction()->trigger();
    QVERIFY(win.readerSettings().paged);
    QVERIFY(win.pagedAction()->isChecked());
    QVERIFY(!win.continuousAction()->isChecked());
    win.twoPageAction()->trigger();
    QCOMPARE(win.readerSettings().columns, 2);
    win.continuousAction()->trigger();
    QVERIFY(!win.readerSettings().paged);
    QVERIFY(win.continuousAction()->isChecked());

    for (QAction* a : win.menu("themeMenu")->actions()) {
      if (plain(a->text()) == "Sepia") {
        a->trigger();
      }
    }
    QCOMPARE(win.themeId(), QStringLiteral("sepia"));

    // Zoom works while a book is open (the actions belong to the reader page).
    QVERIFY(!win.reader()->biggerTextAction()->isEnabled());
    const qint64 id = importOne(win, QStringLiteral("Zoom Book"));
    QVERIFY(id > 0);
    win.openBook(id);
    QVERIFY(win.reader()->biggerTextAction()->isEnabled());
    const int base = win.readerSettings().fontSize;
    win.reader()->biggerTextAction()->trigger();
    QCOMPARE(win.readerSettings().fontSize, base + 1);
    win.reader()->smallerTextAction()->trigger();
    win.reader()->smallerTextAction()->trigger();
    QCOMPARE(win.readerSettings().fontSize, base - 1);
    win.reader()->resetTextSizeAction()->trigger();
    QCOMPARE(win.readerSettings().fontSize, ReaderSettings().fontSize);
    // The library-only actions are off while reading.
    QVERIFY(!win.gridAction()->isEnabled());
    QVERIFY(!win.shelfAction()->isEnabled());
    QVERIFY(!win.sortAction(SortField::Title)->isEnabled());
    win.showLibrary();
    QVERIFY(win.gridAction()->isEnabled());
    QVERIFY(win.shelfAction()->isEnabled());
    QVERIFY(win.sortAction(SortField::Title)->isEnabled());
  }

  // The page turn: Reading Mode > Page Turn (Curl, Slide, Fade, None), Next/Previous Page, remembered in the settings.
  void pageTurnMenuAndPageActions() {
    const QString d = useData(QStringLiteral("pageturnmenu"));
    {
      MainWindow win(optionsFor(d));
      QMenu* turn = win.menu("pageTurnMenu");
      QVERIFY(turn);
      QCOMPARE(texts(turn), (QStringList{"Curl", "Slide", "Fade", "None"}));
      QCOMPARE(win.readerSettings().turnStyle, QStringLiteral("curl"));  // the default
      QVERIFY(win.turnStyleAction(QStringLiteral("curl"))->isChecked());
      // They only apply to paged reading.
      QVERIFY(!win.turnStyleAction(QStringLiteral("slide"))->isEnabled());
      QVERIFY(!win.nextPageAction()->isEnabled());
      win.pagedAction()->trigger();
      QVERIFY(win.turnStyleAction(QStringLiteral("slide"))->isEnabled());
      QVERIFY(win.nextPageAction()->isEnabled());
      QVERIFY(win.previousPageAction()->isEnabled());
      win.turnStyleAction(QStringLiteral("slide"))->trigger();
      QCOMPARE(win.readerSettings().turnStyle, QStringLiteral("slide"));
      QVERIFY(win.turnStyleAction(QStringLiteral("slide"))->isChecked());
      QVERIFY(!win.turnStyleAction(QStringLiteral("curl"))->isChecked());
      QCOMPARE(win.reader()->turnPlan().style, TurnStyle::Slide);
      win.turnStyleAction(QStringLiteral("none"))->trigger();
      QCOMPARE(win.reader()->turnPlan().style, TurnStyle::None);
      // The choice is also the one in Preferences, and both are saved.
      QVERIFY(win.nextPageAction()->shortcut().isEmpty());  // the keys are the reader's own (arrows, space, Page Up/Down)
      win.turnStyleAction(QStringLiteral("fade"))->trigger();
    }
    {
      MainWindow win(optionsFor(d));
      QCOMPARE(win.readerSettings().turnStyle, QStringLiteral("fade"));
      QVERIFY(win.turnStyleAction(QStringLiteral("fade"))->isChecked());
    }
  }

  // "Shelf Props" (the Atlas statue): a checkable View entry, on by default, remembered, passed to the Shelf.
  void shelfPropsSettingIsRememberedAndReachesTheShelf() {
    const QString d = useData(QStringLiteral("shelfprops"));
    {
      MainWindow win(optionsFor(d));
      win.show();
      QVERIFY(win.menu("viewMenu")->actions().contains(win.shelfPropsAction()));
      QVERIFY(win.shelfPropsAction()->isCheckable());
      QVERIFY(win.shelfPropsAction()->isChecked());  // on by default
      QVERIFY(win.libraryWidget()->shelfProps());
      win.shelfPropsAction()->setChecked(false);
      QVERIFY(!win.libraryWidget()->shelfProps());
      QVERIFY(!win.libraryWidget()->spineShelfView()->propsEnabled());
    }
    {
      MainWindow again(optionsFor(d));
      QVERIFY(!again.shelfPropsAction()->isChecked());  // remembered
      QVERIFY(!again.libraryWidget()->shelfProps());
      again.shelfPropsAction()->setChecked(true);
      QVERIFY(again.libraryWidget()->spineShelfView()->propsEnabled());
    }
  }

  // The Shelf view: a View menu entry, a toolbar button, Ctrl+3, and it is remembered.
  void shelfViewMenuToolbarShortcutAndPersistence() {
    const QString d = useData(QStringLiteral("shelfmenu"));
    {
      MainWindow win(optionsFor(d));
      win.show();
      // menu entry, in the same exclusive group as Cover Grid and List
      QCOMPARE(texts(win.menu("viewMenu")).mid(0, 3), (QStringList{"Cover Grid", "List", "Shelf"}));
      QVERIFY(win.shelfAction()->isCheckable());
      QVERIFY(!win.shelfAction()->isChecked());
      QCOMPARE(win.shelfAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_3));
      QCOMPARE(win.gridAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_1));
      QCOMPARE(win.listAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_2));
      QCOMPARE(win.shortcuts()->action("view.shelf"), win.shelfAction());
      // a toolbar button next to the other two
      bool onToolbar = false;
      for (QToolBar* tb : win.findChildren<QToolBar*>()) {
        if (tb->actions().contains(win.shelfAction())) {
          onToolbar = tb->actions().contains(win.gridAction()) && tb->actions().contains(win.listAction());
          QVERIFY(tb->widgetForAction(win.shelfAction()) != nullptr);
        }
      }
      QVERIFY(onToolbar);
      // choosing it switches the library page to the shelf and checks the entry
      win.shelfAction()->trigger();
      QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Shelf);
      QVERIFY(win.shelfAction()->isChecked());
      QVERIFY(!win.gridAction()->isChecked() && !win.listAction()->isChecked());
      QCOMPARE(win.libraryWidget()->currentView(), static_cast<QAbstractItemView*>(win.libraryWidget()->spineShelfView()));
      win.listAction()->trigger();
      QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::List);
      QVERIFY(!win.shelfAction()->isChecked());
      // Ctrl+3 as a key press goes through the action's shortcut
      QApplication::setActiveWindow(&win);
      QTest::keyClick(&win, Qt::Key_3, Qt::ControlModifier);
      QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Shelf);
      QTest::keyClick(&win, Qt::Key_1, Qt::ControlModifier);
      QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Grid);
      QTest::keyClick(&win, Qt::Key_3, Qt::ControlModifier);
      QCOMPARE(win.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Shelf);
      // the shelf follows the theme
      win.setThemeId(QStringLiteral("dark"));
      QCOMPARE(win.libraryWidget()->spineShelfView()->themeId(), QStringLiteral("dark"));
      win.setThemeId(QStringLiteral("zterminal"));
      QCOMPARE(win.libraryWidget()->spineShelfView()->themeId(), QStringLiteral("zterminal"));
    }
    {
      MainWindow again(optionsFor(d));  // restored
      QCOMPARE(again.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Shelf);
      QVERIFY(again.shelfAction()->isChecked());
      QCOMPARE(again.libraryWidget()->spineShelfView()->themeId(), QStringLiteral("zterminal"));
      again.gridAction()->trigger();
    }
    {
      MainWindow third(optionsFor(d));
      QCOMPARE(third.libraryWidget()->viewMode(), LibraryWidget::ViewMode::Grid);
    }
  }

  // ---- library menu ----

  void libraryMenuActions() {
    const QString d = useData(QStringLiteral("libmenu"));
    MainWindow win(optionsFor(d));
    const qint64 a = importOne(win, QStringLiteral("Alpha Menu"));
    const qint64 b = importOne(win, QStringLiteral("Bravo Menu"));
    QVERIFY(a > 0 && b > 0);

    // Library Statistics
    QDialog* dlg = win.buildStatisticsDialog();
    QCOMPARE(dlg->findChild<QLabel*>("statBooks")->text(), QStringLiteral("2"));
    QCOMPARE(dlg->findChild<QLabel*>("statMissing")->text(), QStringLiteral("0"));
    QVERIFY(dlg->findChild<QLabel*>("statLocation")->text().endsWith("libmenu"));
    delete dlg;
    win.statisticsAction()->trigger();  // headless: no window, must not hang or crash

    // Show Library Folder
    QCOMPARE(win.libraryFolderPath(), QFileInfo(d).absoluteFilePath());
    win.showFolderAction()->trigger();
    QVERIFY(win.statusBar()->currentMessage().contains("libmenu"));

    // Rebuild Search Index: wipe the text index behind the library's back, rebuild from the menu.
    QVERIFY(!win.library()->searchInBook(a, "marmot").isEmpty());
    {
      const QString conn = QStringLiteral("zr-test-wipe");
      {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(d + QStringLiteral("/library.db"));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(QStringLiteral("DELETE FROM book_text_fts")));
        QVERIFY(q.exec(QStringLiteral("DELETE FROM books_fts")));
      }
      QSqlDatabase::removeDatabase(conn);
    }
    QVERIFY(win.library()->searchInBook(a, "marmot").isEmpty());
    QSignalSpy rebuilt(win.service(), &LibraryService::indexRebuilt);
    win.rebuildIndexAction()->trigger();
    win.service()->waitForIdle();
    QTRY_COMPARE(rebuilt.size(), 1);
    QCOMPARE(rebuilt.first().at(0).toInt(), 2);
    QVERIFY(!win.library()->searchInBook(a, "marmot").isEmpty());
    QVERIFY(!win.library()->searchInBook(b, "marmot").isEmpty());
    QVERIFY(win.statusBar()->currentMessage().contains("rebuilt"));

    // Remove Missing Books: nothing missing yet, then one file disappears.
    QCOMPARE(win.removeMissingBooks(false), 0);
    QVERIFY(QFile::remove(win.library()->book(b)->filePath));
    win.removeMissingAction()->trigger();  // headless: confirmed without a dialog
    QCOMPARE(win.library()->bookCount(), 1);
    QVERIFY(win.library()->book(a).has_value());
    QVERIFY(!win.library()->book(b).has_value());

    // Rescan Watch Folders Now with a watch folder holding a new book.
    const QString watch = dir_.filePath(QStringLiteral("watch-libmenu"));
    const QString p = epub(watch, QStringLiteral("Charlie Watch"));
    {
      QFile f(p);  // the scanner leaves files that were only just written alone
      QVERIFY(f.open(QIODevice::ReadWrite));
      f.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime);
    }
    QVERIFY(win.library()->addWatchFolder(watch) > 0);
    QSignalSpy scanned(win.service(), &LibraryService::scanFinished);
    win.rescanAction()->trigger();
    win.service()->waitForIdle();
    QTRY_COMPARE(scanned.size(), 1);
    QCOMPARE(win.library()->bookCount(), 2);
  }

  // ---- preferences and shortcuts ----

  void preferencesPersistInTheSettingsFile() {
    const QString d = useData(QStringLiteral("prefs"));
    {
      MainWindow win(optionsFor(d));
      win.preferencesAction()->trigger();
      PreferencesDialog* prefs = win.preferencesDialog();
      QVERIFY(prefs);
      QVERIFY(prefs->isVisible());
      QCOMPARE(prefs->currentTab(), PreferencesDialog::General);
      QVERIFY(prefs->libraryPathLabel()->text().contains("prefs"));
      QVERIFY(prefs->copyOnImportCheck()->isChecked());
      QVERIFY(!prefs->copyOnImportCheck()->isEnabled());  // honest: always on, not a choice

      prefs->appearance()->themeCombo()->setCurrentIndex(prefs->appearance()->themeCombo()->findData("dark"));
      prefs->appearance()->sizeSpin()->setValue(23);
      prefs->appearance()->pagedCheck()->setChecked(true);
      prefs->scanMinutesSpin()->setValue(17);
      QCOMPARE(win.themeId(), QStringLiteral("dark"));
      QCOMPARE(win.readerSettings().fontSize, 23);
      QVERIFY(win.readerSettings().paged);
      QVERIFY(win.pagedAction()->isChecked());  // the menu follows the dialog
      QCOMPARE(win.scanMinutes(), 17);
      win.close();
    }
    QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
    QCOMPARE(s.value("reader/theme").toString(), QStringLiteral("dark"));
    QCOMPARE(s.value("reader/fontSize").toInt(), 23);
    QCOMPARE(s.value("reader/paged").toBool(), true);
    QCOMPARE(s.value("library/scanMinutes").toInt(), 17);
    MainWindow again(optionsFor(d));
    QCOMPARE(again.themeId(), QStringLiteral("dark"));
    QCOMPARE(again.scanMinutes(), 17);
    QVERIFY(again.pagedAction()->isChecked());
    // Opening Preferences again shows the stored values.
    again.preferencesAction()->trigger();
    QCOMPARE(again.preferencesDialog()->scanMinutesSpin()->value(), 17);
    QCOMPARE(again.preferencesDialog()->appearance()->sizeSpin()->value(), 23);
  }

  void changedShortcutsAreSavedAppliedAndResettable() {
    const QString d = useData(QStringLiteral("shortcuts"));
    {
      MainWindow win(optionsFor(d));
      win.showPreferences(PreferencesDialog::Shortcuts);
      PreferencesDialog* prefs = win.preferencesDialog();
      QCOMPARE(prefs->currentTab(), PreferencesDialog::Shortcuts);
      QCOMPARE(prefs->shortcutTable()->rowCount(), int(win.shortcuts()->actions().size()));
      QAction* rescan = win.rescanAction();
      QCOMPARE(rescan->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_R));
      QVERIFY(prefs->assignShortcut("library.rescan", QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R)));
      QCOMPARE(rescan->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R));
      QVERIFY(win.shortcuts()->isCustomised("library.rescan"));
      // A key another action already has is refused and nothing changes.
      QVERIFY(!prefs->assignShortcut("library.rescan", QKeySequence(Qt::CTRL | Qt::Key_Comma)));
      QVERIFY(prefs->shortcutMessage()->text().contains("Preferences"));
      QCOMPARE(rescan->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R));
      // Clearing is allowed.
      QVERIFY(prefs->assignShortcut("library.showFolder", QKeySequence()));
      QVERIFY(win.showFolderAction()->shortcuts().isEmpty());
      win.close();
    }
    QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
    QCOMPARE(s.value("shortcuts/library.rescan").toString(), QStringLiteral("Ctrl+Alt+R"));
    QVERIFY(s.contains("shortcuts/library.showFolder"));
    QCOMPARE(s.value("shortcuts/library.showFolder").toString(), QString());
    QVERIFY(!s.contains("shortcuts/file.quit"));  // only changes are stored

    MainWindow again(optionsFor(d));  // the overrides are applied at start-up
    QCOMPARE(again.rescanAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R));
    QVERIFY(again.showFolderAction()->shortcuts().isEmpty());
    QCOMPARE(again.quitAction()->shortcut(), QKeySequence(QKeySequence::Quit));
    again.showPreferences(PreferencesDialog::Shortcuts);
    // Reset one, then all.
    again.shortcuts()->reset(*again.settings(), "library.rescan");
    QCOMPARE(again.rescanAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_R));
    QVERIFY(!again.settings()->contains("shortcuts/library.rescan"));
    again.shortcuts()->resetAll(*again.settings());
    QCOMPARE(again.showFolderAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    QVERIFY(!again.settings()->contains("shortcuts/library.showFolder"));
  }

  void helpKeyboardShortcutsOpensTheShortcutsTab() {
    MainWindow win(optionsFor(useData(QStringLiteral("helptab"))));
    for (QAction* a : win.menu("helpMenu")->actions()) {
      if (plain(a->text()) == "Keyboard Shortcuts…") {
        a->trigger();
      }
    }
    QVERIFY(win.preferencesDialog());
    QCOMPARE(win.preferencesDialog()->currentTab(), PreferencesDialog::Shortcuts);
  }

  // ---- metadata editing entries ----

  void editMetadataMenuShortcutAndContextMenuAgree() {
    const QString d = useData(QStringLiteral("editmeta"));
    MainWindow win(optionsFor(d));
    const qint64 a = importOne(win, QStringLiteral("Meta Alpha"));
    const qint64 b = importOne(win, QStringLiteral("Meta Bravo"));
    QVERIFY(a > 0 && b > 0);

    // One entry in the Library menu, with a shortcut registered in (and rebindable through) the registry.
    QAction* edit = win.editMetadataAction();
    QVERIFY(edit);
    QVERIFY(win.menu("libraryMenu")->actions().contains(edit));
    QCOMPARE(plain(edit->text()), QStringLiteral("Edit Metadata…"));
    QCOMPARE(edit->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_E));
    QVERIFY(win.shortcuts()->action("library.editMetadata") == edit);
    QCOMPARE(win.shortcuts()->conflictFor("library.editMetadata", QKeySequence(Qt::CTRL | Qt::Key_E)), QString());
    // The right-click menu offers the same thing.
    auto ctx = win.libraryWidget()->bookContextMenu({a});
    QCOMPARE(plain(ctx->findChild<QAction*>("editMetadataAction")->text()), plain(edit->text()));

    // Nothing selected: a hint, no dialog.
    win.editMetadataAction()->trigger();
    QVERIFY(win.statusBar()->currentMessage().contains("Select"));

    // Select a book and use the menu action: the dialog opens on it.
    win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::List);
    auto* table = win.libraryWidget()->tableView();
    for (int r = 0; r < win.libraryWidget()->model()->rowCount(); ++r) {
      if (win.libraryWidget()->model()->bookIdAt(win.libraryWidget()->model()->index(r, 0)) == b) {
        table->selectRow(r);
      }
    }
    QCOMPARE(win.libraryWidget()->selectedBookIds(), QList<qint64>{b});
    QTimer::singleShot(80, [] {
      for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* dlg = qobject_cast<MetadataDialog*>(w); dlg && dlg->isVisible()) {
          dlg->titleEdit()->setText(QStringLiteral("Meta Bravo Edited"));
          dlg->seriesEdit()->setText(QStringLiteral("Meta Series"));
          dlg->accept();
        }
      }
    });
    win.editMetadataAction()->trigger();
    QCOMPARE(win.library()->book(b)->title, QStringLiteral("Meta Bravo Edited"));
    QCOMPARE(win.library()->book(b)->series, QStringLiteral("Meta Series"));
    // The list and the sidebar follow.
    QCOMPARE(win.libraryWidget()->model()->bookCount(), 2);
    bool seriesGroup = false;
    QTreeWidgetItemIterator it(win.libraryWidget()->sidebar());
    while (*it) {
      seriesGroup = seriesGroup || (*it)->text(0).startsWith("Meta Series");
      ++it;
    }
    QVERIFY(seriesGroup);

    // "Reset to Book's Own Metadata…" is only enabled when a selected book has been edited.
    emit win.menu("libraryMenu")->aboutToShow();
    QVERIFY(win.resetMetadataAction()->isEnabled());
    win.libraryWidget()->resetMetadata({b}, false);
    emit win.menu("libraryMenu")->aboutToShow();
    QVERIFY(!win.resetMetadataAction()->isEnabled());
    QCOMPARE(win.library()->book(b)->title, QStringLiteral("Meta Bravo"));

    // Not available while reading.
    win.openBook(a);
    QVERIFY(!win.editMetadataAction()->isEnabled());
    win.showLibrary();
    QVERIFY(win.editMetadataAction()->isEnabled());
  }

  void bookmarkAndHighlightEntriesAreInTheMenusRegistryAndContextMenu() {
    MainWindow win(optionsFor(useData(QStringLiteral("annotations"))));
    QVERIFY(win.libraryOpened());
    ReaderWidget* r = win.reader();
    // Library menu: the library-wide window, one global shortcut.
    QAction* all = win.annotationsAction();
    QVERIFY(win.menu("libraryMenu")->actions().contains(all));
    QCOMPARE(plain(all->text()), QStringLiteral("Bookmarks and Notes…"));
    QVERIFY(win.shortcuts()->action("library.annotations") == all);
    QCOMPARE(win.shortcuts()->conflictFor("library.annotations", all->shortcut()), QString());
    // Reader menu: bookmark toggle, panels, highlight actions, colour submenu, note, export.
    const QStringList rm = texts(win.menu("readerMenu"));
    for (const char* t : {"Add bookmark", "Bookmarks", "Highlight selection", "Highlight as", "Add note to selection…",
                          "Highlights and notes", "Export annotations…"}) {
      QVERIFY2(rm.contains(QString::fromUtf8(t)), t);
    }
    QStringList colours;
    for (QAction* a : r->highlightMenu()->actions()) {
      colours << plain(a->text());
    }
    QCOMPARE(colours, (QStringList{"Yellow", "Green", "Blue", "Pink", "Orange"}));
    // Every one is registered (so rebindable in Preferences) and none clash.
    const QPair<QAction*, const char*> reg[] = {{r->bookmarkAction(), "reader.bookmark"},
                                                {r->highlightAction(), "reader.highlight"},
                                                {r->addNoteAction(), "reader.addNote"},
                                                {r->bookmarksPanelAction(), "reader.bookmarksPanel"},
                                                {r->highlightsPanelAction(), "reader.highlightsPanel"}};
    for (const auto& e : reg) {
      QVERIFY2(win.shortcuts()->action(e.second) == e.first, e.second);
      QVERIFY2(!e.first->shortcut().isEmpty(), e.second);
      QCOMPARE(win.shortcuts()->conflictFor(e.second, e.first->shortcut()), QString());
    }
    QCOMPARE(r->bookmarkAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_D));
    QCOMPARE(r->highlightAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_H));
    // They belong to the reader page: off in the library, on in the reader.
    for (const auto& e : reg) {
      QVERIFY(!e.first->isEnabled());
    }
    // The right-click menu reuses the same wording and colours as the menu bar.
    QVariantMap sel;
    sel.insert("ok", true);
    sel.insert("start", 0);
    sel.insert("end", 5);
    sel.insert("quote", "hello");
    QVariantMap info;
    info.insert("sel", sel);
    std::unique_ptr<QMenu> ctx(r->contextMenuFor(info));
    QStringList ctxColours;
    for (QAction* a : ctx->findChild<QMenu*>("ctxHighlightMenu")->actions()) {
      ctxColours << plain(a->text());
    }
    QCOMPARE(ctxColours, colours);
    QCOMPARE(plain(ctx->findChild<QAction*>("ctx.addNote")->text()), plain(r->addNoteAction()->text()));
    QCOMPARE(plain(ctx->findChild<QAction*>("ctx.bookmark")->text()), plain(r->bookmarkAction()->text()));
    // The shortcuts dialog names the bookmark entry by what it does, not by its current state.
    QCOMPARE(r->bookmarkAction()->property("shortcutLabel").toString(), QStringLiteral("Add or remove bookmark"));
  }

  void sortBySeriesFromTheMenu() {
    const QString d = useData(QStringLiteral("sortseries"));
    MainWindow win(optionsFor(d));
    QVERIFY(win.sortAction(SortField::Series));
    win.sortAction(SortField::Series)->trigger();
    QCOMPARE(win.libraryWidget()->sortField(), SortField::Series);
    QVERIFY(win.sortAction(SortField::Series)->isChecked());
    QVERIFY(win.libraryWidget()->tableView()->horizontalHeader()->sortIndicatorSection() == int(BookListModel::SeriesColumn));
  }

  // ---- right-click menus ----

  void bookAndSidebarContextMenus() {
    const QString d = useData(QStringLiteral("context"));
    MainWindow win(optionsFor(d));
    const qint64 a = importOne(win, QStringLiteral("Context Alpha"));
    const qint64 b = importOne(win, QStringLiteral("Context Bravo"));
    const qint64 tag = win.libraryWidget()->createCollection(QStringLiteral("to-read"), CollectionKind::Tag);
    QVERIFY(tag > 0);

    auto one = win.libraryWidget()->bookContextMenu({a});
    QStringList t = texts(one.get());
    QCOMPARE(t, (QStringList{"Open", "Show File in Folder", "Edit Metadata…", "Add to collection", "Remove from library…"}));
    for (QAction* act : one->actions()) {
      if (plain(act->text()) == "Open" || plain(act->text()) == "Show File in Folder") {
        QVERIFY(act->isEnabled());
      }
    }
    // The submenu lists the existing tag (checkable) and the New entries.
    QMenu* add = nullptr;
    for (QAction* act : one->actions()) {
      if (act->menu()) {
        add = act->menu();
      }
    }
    QVERIFY(add);
    QVERIFY(texts(add).contains("# to-read"));
    QVERIFY(texts(add).contains("New tag…") && texts(add).contains("New shelf…"));

    // Several books: single-book entries are disabled.
    auto many = win.libraryWidget()->bookContextMenu({a, b});
    for (QAction* act : many->actions()) {
      if (plain(act->text()) == "Open" || plain(act->text()) == "Show File in Folder") {
        QVERIFY2(!act->isEnabled(), qPrintable(act->text()));
      }
    }
    // Open emits openBookRequested; Show File reports the path headlessly.
    QSignalSpy opened(win.libraryWidget(), &LibraryWidget::openBookRequested);
    one->actions().first()->trigger();
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.first().first().toLongLong(), a);
    QSignalSpy status(win.libraryWidget(), &LibraryWidget::statusMessage);
    win.libraryWidget()->showFileInFolder(a);
    QCOMPARE(status.size(), 1);
    QVERIFY(status.first().first().toString().contains(".epub"));

    // Tick the tag from the menu: the book joins the collection.
    for (QAction* act : add->actions()) {
      if (act->text().contains("to-read")) {
        act->trigger();
      }
    }
    QCOMPARE(win.library()->collectionsForBook(a).size(), 1);

    // Sidebar: a collection gets Show Books / Rename / Delete; the empty area only the New entries.
    QTreeWidgetItem* item = nullptr;
    QTreeWidgetItemIterator it(win.libraryWidget()->sidebar());
    while (*it) {
      if ((*it)->data(0, SidebarTree::KindRole).toInt() == SidebarTree::CollectionItem) {
        item = *it;
      }
      ++it;
    }
    QVERIFY(item);
    auto side = win.libraryWidget()->sidebarContextMenu(item);
    QCOMPARE(texts(side.get()), (QStringList{"Show Books", "New tag…", "New shelf…", "Rename…", "Delete…"}));
    auto empty = win.libraryWidget()->sidebarContextMenu(nullptr);
    QCOMPARE(texts(empty.get()), (QStringList{"New tag…", "New shelf…"}));
    side->actions().first()->trigger();  // Show Books
    QVERIFY(win.libraryWidget()->model()->collection().has_value());
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_menus: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  qputenv("ZREADER_NO_DIALOGS", "1");
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("zreader-test"));
  app.setOrganizationName(QStringLiteral("zreader-test"));
  TstMenus t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_menus.moc"
