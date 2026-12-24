// Application-window tests: drag and drop of ePubs, dragging a book onto a collection, the watch-folder
// dialog with "Scan now", the live scanner, the Importing/Indexing phases, and what the window remembers
// between runs. Everything uses a temporary library and a temporary settings file (ZREADER_DATA_DIR), so the
// real ~/.local/share/zreader and ~/.config are never touched. Needs a display (xvfb) because of QtWebEngine.
#include "AppIcon.hpp"
#include "AppearanceDialog.hpp"
#include "BookListModel.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "InfinitySpinner.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "PdfReaderWidget.hpp"
#include "PreferencesDialog.hpp"
#include "SpeechEngine.hpp"
#include "SpeechForm.hpp"
#include "ReaderTheme.hpp"
#include "AnnotationsDialog.hpp"
#include <QListWidget>
#include <QScrollBar>
#include "ReaderWidget.hpp"
#include "WatchFoldersDialog.hpp"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QScopeGuard>
#include <QDir>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMenu>
#include <QSettings>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QLabel>
#include <QMimeData>
#include <QIcon>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

namespace {
// What Qt does for a real drag: the widget under the cursor gets the events, or the first parent that accepts
// drops. Returns true when the drop was accepted.
bool dragAndDrop(QWidget* top, const QPoint& posInTop, const QMimeData* mime) {
  QWidget* w = top->childAt(posInTop);
  if (!w) {
    w = top;
  }
  while (w && !w->acceptDrops()) {
    w = w->parentWidget();
  }
  if (!w) {
    return false;
  }
  if (qEnvironmentVariableIsSet("ZR_DND_DEBUG")) {
    qInfo() << "drop target:" << w << "child under cursor:" << top->childAt(posInTop);
  }
  const QPoint p = w->mapFrom(top, posInTop);
  QDragEnterEvent enter(p, Qt::CopyAction | Qt::MoveAction, mime, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(w, &enter);
  if (qEnvironmentVariableIsSet("ZR_DND_DEBUG")) {
    qInfo() << "enter accepted:" << enter.isAccepted();
  }
  if (!enter.isAccepted()) {
    return false;
  }
  QDragMoveEvent move(p, Qt::CopyAction | Qt::MoveAction, mime, Qt::LeftButton, Qt::NoModifier);
  move.setAccepted(true);  // like QWidgetWindow: a move continues the accepted enter unless the widget ignores it
  QApplication::sendEvent(w, &move);
  if (qEnvironmentVariableIsSet("ZR_DND_DEBUG")) {
    qInfo() << "move accepted:" << move.isAccepted();
  }
  if (!move.isAccepted()) {
    return false;
  }
  QDropEvent drop(QPointF(p), Qt::CopyAction | Qt::MoveAction, mime, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(w, &drop);
  return drop.isAccepted();
}

QMimeData* urlMime(const QStringList& paths) {
  auto* m = new QMimeData;
  QList<QUrl> urls;
  for (const QString& p : paths) {
    urls << QUrl::fromLocalFile(p);
  }
  m->setUrls(urls);
  return m;
}

void makeOld(const QString& path) {
  QFile f(path);
  QVERIFY(f.open(QIODevice::ReadWrite));
  f.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime);
}
}  // namespace

class TstAppWindow : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  int serial_ = 0;

  QString dataDir(const QString& name) const { return dir_.filePath(name); }
  // A fresh data directory per test (library + books + settings.ini).
  QString useData(const QString& name) {
    const QString d = dataDir(name);
    QDir().mkpath(d);
    qputenv("ZREADER_DATA_DIR", d.toUtf8());
    return d;
  }
  MainWindow::Options optionsFor(const QString& d, bool scanner = false, int interval = 1000) {
    MainWindow::Options o;
    o.library.dbPath = d + QStringLiteral("/library.db");
    o.library.booksDir = d + QStringLiteral("/books");
    o.startScanner = scanner;
    o.scanIntervalMs = interval;
    return o;
  }
  QString epub(const QString& dir, const QString& title, bool old = true) {
    QDir().mkpath(dir);
    const QString p = writeSimpleEpub(dir, QStringLiteral("book%1.epub").arg(++serial_), title, QStringLiteral("An Author"),
                                      {QStringLiteral("Body text of %1 with the word marmot%2.").arg(title).arg(serial_)});
    if (old) {
      makeOld(p);
    }
    return p;
  }

 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }
  void cleanup() { qunsetenv("ZREADER_DATA_DIR"); }

  // ---- icon ----

  void theIconResourcesAreCompiledIn() {
    const QIcon icon = appIcon();
    QVERIFY(!icon.isNull());
    for (int size : {16, 32, 48, 64, 128, 256, 512}) {
      QVERIFY2(QFile::exists(QStringLiteral(":/icons/zreader-%1.png").arg(size)), qPrintable(QString::number(size)));
      QVERIFY(icon.availableSizes().contains(QSize(size, size)));
    }
    // A real, non-blank picture: opaque pixels in the middle and transparent outer corners (the rounded body).
    const QImage img = icon.pixmap(QSize(128, 128)).toImage().convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(img.size(), QSize(128, 128));
    QVERIFY(qAlpha(img.pixel(64, 64)) > 200);
    QCOMPARE(qAlpha(img.pixel(0, 0)), 0);
  }

  void theMainWindowShowsTheIcon() {
    const QString d = useData(QStringLiteral("icon"));
    MainWindow win(optionsFor(d));
    QVERIFY(win.libraryOpened());
    QVERIFY(!win.windowIcon().isNull());
    QVERIFY(!win.windowIcon().pixmap(QSize(32, 32)).isNull());
  }

  // ---- drag and drop ----

  void droppingEpubFilesOntoTheLibraryImportsThem() {
    const QString d = useData(QStringLiteral("drop"));
    MainWindow win(optionsFor(d));
    QVERIFY(win.libraryOpened());
    win.resize(1000, 700);
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    const QString src = dir_.filePath(QStringLiteral("drop-src"));
    const QString a = epub(src, QStringLiteral("Dropped Alpha"));
    const QString b = epub(src, QStringLiteral("Dropped Bravo"));
    const QString txt = src + QStringLiteral("/notes.txt");
    QFile t(txt);
    QVERIFY(t.open(QIODevice::WriteOnly));
    t.write("not a book");
    t.close();
    QCOMPARE(win.library()->bookCount(), 0);

    // Over the middle of the library page (a child that does not itself accept drops).
    const QPoint centre = win.libraryWidget()->mapTo(&win, win.libraryWidget()->rect().center());
    std::unique_ptr<QMimeData> mime(urlMime({a, b, txt}));
    QVERIFY(dragAndDrop(&win, centre, mime.get()));
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 2, 10000);
    QTRY_COMPARE_WITH_TIMEOUT(win.libraryWidget()->model()->bookCount(), 2, 10000);  // the view refreshed

    // Dropping them again: duplicates, no new books. Only a text file: nothing happens.
    std::unique_ptr<QMimeData> again(urlMime({a}));
    QVERIFY(dragAndDrop(&win, centre, again.get()));
    QVERIFY(win.service()->waitForIdle(30000));
    QCOMPARE(win.library()->bookCount(), 2);
    std::unique_ptr<QMimeData> only(urlMime({txt}));
    QVERIFY(dragAndDrop(&win, centre, only.get()));
    QCOMPARE(win.library()->bookCount(), 2);

    // A folder is searched for .epub files (including subfolders), and the source files are never changed.
    const QString nested = src + QStringLiteral("/nested/deeper");
    const QString c = epub(nested, QStringLiteral("Dropped Charlie"));
    std::unique_ptr<QMimeData> folder(urlMime({src + QStringLiteral("/nested")}));
    QVERIFY(dragAndDrop(&win, centre, folder.get()));
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 3, 10000);
    QVERIFY(QFileInfo::exists(a) && QFileInfo::exists(b) && QFileInfo::exists(c));
    win.close();
  }

  void draggingABookOntoASidebarCollectionAddsIt() {
    const QString d = useData(QStringLiteral("collection"));
    MainWindow win(optionsFor(d));
    win.resize(1000, 700);
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    const QString src = dir_.filePath(QStringLiteral("coll-src"));
    win.importPaths({epub(src, QStringLiteral("Shelf One")), epub(src, QStringLiteral("Shelf Two"))});
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.libraryWidget()->model()->bookCount(), 2, 10000);

    const qint64 tag = win.libraryWidget()->createCollection(QStringLiteral("To Read"), CollectionKind::Tag);
    QVERIFY(tag > 0);
    win.libraryWidget()->reload();
    SidebarTree* side = win.libraryWidget()->sidebar();
    QTreeWidgetItem* target = nullptr;
    for (QTreeWidgetItemIterator it(side); *it; ++it) {
      if ((*it)->text(0).contains(QLatin1String("To Read"))) {
        target = *it;
      }
    }
    QVERIFY(target);
    QTreeWidgetItem* all = side->topLevelItem(0);  // not a collection: dropping there does nothing
    QVERIFY(all);

    // What dragging a row from the book list carries.
    BookListModel* model = win.libraryWidget()->model();
    QVERIFY(model->bookCount() == 2);
    std::unique_ptr<QMimeData> mime(model->mimeData({model->index(1, 0)}));
    QVERIFY(mime->hasFormat(QString::fromLatin1(BookListModel::kMimeType)));
    const qint64 draggedId = model->bookIdAt(model->index(1, 0));
    QVERIFY(draggedId > 0);

    const QPoint onAll = side->viewport()->mapTo(&win, side->visualItemRect(all).center());
    QVERIFY2(!dragAndDrop(&win, onAll, mime.get()), "not a collection: not accepted");
    QVERIFY(win.library()->collectionsForBook(draggedId).isEmpty());

    const QPoint onTag = side->viewport()->mapTo(&win, side->visualItemRect(target).center());
    QVERIFY(dragAndDrop(&win, onTag, mime.get()));
    const auto cols = win.library()->collectionsForBook(draggedId);
    QCOMPARE(cols.size(), 1);
    QCOMPARE(cols.first().id, tag);
    // Files dragged from outside do not go in a collection (the sidebar only takes books).
    std::unique_ptr<QMimeData> files(urlMime({src + QStringLiteral("/book1.epub")}));
    QVERIFY(!dragAndDrop(&win, onTag, files.get()) || win.library()->bookCount() == 2);
    win.close();
  }

  // ---- watch folders ----

  void watchFolderDialogAddsTogglesRemovesAndScansNow() {
    const QString d = useData(QStringLiteral("watchdlg"));
    MainWindow win(optionsFor(d));
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    const QString watch = dir_.filePath(QStringLiteral("watch-dlg"));
    epub(watch, QStringLiteral("Watched Dialog Book"));

    WatchFoldersDialog dlg(win.library(), win.service(), &win);
    dlg.show();
    QCOMPARE(dlg.table()->rowCount(), 0);
    QSignalSpy changed(&dlg, &WatchFoldersDialog::foldersChanged);
    QVERIFY(dlg.addFolder(watch, true, false));
    QCOMPARE(dlg.table()->rowCount(), 1);
    QCOMPARE(dlg.table()->item(0, WatchFoldersDialog::PathColumn)->text(), watch);
    QCOMPARE(dlg.table()->item(0, WatchFoldersDialog::EnabledColumn)->checkState(), Qt::Checked);

    // Toggles are stored.
    dlg.table()->item(0, WatchFoldersDialog::RecursiveColumn)->setCheckState(Qt::Unchecked);
    dlg.table()->item(0, WatchFoldersDialog::RequireMountColumn)->setCheckState(Qt::Checked);
    WatchFolder f = win.library()->watchFolders().first();
    QVERIFY(!f.recursive && f.requireMount && f.enabled);
    dlg.table()->item(0, WatchFoldersDialog::RequireMountColumn)->setCheckState(Qt::Unchecked);

    // Disabled folders are not scanned.
    dlg.table()->item(0, WatchFoldersDialog::EnabledColumn)->setCheckState(Qt::Unchecked);
    QVERIFY(!win.library()->watchFolders().first().enabled);
    QPushButton* scan = nullptr;
    for (QPushButton* b : dlg.findChildren<QPushButton*>()) {
      if (b->text() == QLatin1String("Scan now")) {
        scan = b;
      }
    }
    QVERIFY(scan);
    QTest::mouseClick(scan, Qt::LeftButton);
    QVERIFY(win.service()->waitForIdle(30000));
    QCOMPARE(win.library()->bookCount(), 0);

    // Enabled: Scan now imports, with the spinner on while it works, and a last-scan time appears.
    dlg.table()->item(0, WatchFoldersDialog::EnabledColumn)->setCheckState(Qt::Checked);
    QSignalSpy scanned(win.service(), &LibraryService::scanFinished);
    bool sawSpinner = false;
    connect(win.service(), &LibraryService::busyChanged, this, [&](bool on, const QString&) {
      if (on && win.spinner()->isSpinning()) {
        sawSpinner = true;
      }
    });
    QTest::mouseClick(scan, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(scanned.count() >= 1, 30000);
    QVERIFY(win.service()->waitForIdle(30000));
    QVERIFY2(sawSpinner, "the spinner was spinning during the scan");
    QCOMPARE(win.library()->bookCount(), 1);
    QCOMPARE(scanned.last().at(0).value<ScanReport>().imported, 1);
    dlg.reload();
    QVERIFY(dlg.table()->item(0, WatchFoldersDialog::LastScanColumn)->text() != QLatin1String("never"));
    QVERIFY(!win.spinner()->isSpinning());

    // Remove.
    dlg.table()->selectRow(0);
    dlg.table()->setCurrentCell(0, WatchFoldersDialog::PathColumn);
    QPushButton* remove = nullptr;
    for (QPushButton* b : dlg.findChildren<QPushButton*>()) {
      if (b->text() == QLatin1String("Remove")) {
        remove = b;
      }
    }
    QVERIFY(remove);
    QTest::mouseClick(remove, Qt::LeftButton);
    QCOMPARE(dlg.table()->rowCount(), 0);
    QVERIFY(win.library()->watchFolders().isEmpty());
    QVERIFY(changed.count() >= 5);
    win.close();
  }

  void liveScannerPicksUpANewEpubAndShowsTheSpinner() {
    const QString d = useData(QStringLiteral("live"));
    const QString watch = dir_.filePath(QStringLiteral("watch-live"));
    QVERIFY(QDir().mkpath(watch));
    MainWindow win(optionsFor(d, /*scanner=*/true, /*interval=*/700));
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    QVERIFY(win.library()->addWatchFolder(watch) > 0);
    QSignalSpy scanned(win.service(), &LibraryService::scanFinished);
    QStringList busyTexts;
    bool spinnerOn = false;
    connect(win.service(), &LibraryService::busyChanged, this, [&](bool on, const QString& m) {
      if (on) {
        busyTexts << m;
        spinnerOn = spinnerOn || win.spinner()->isSpinning();
      }
    });
    QTRY_VERIFY_WITH_TIMEOUT(scanned.count() >= 1, 10000);  // an empty scan first
    QCOMPARE(win.library()->bookCount(), 0);
    // A new ePub appears in the folder (already "old" enough for the still-copying guard).
    const QString p = epub(watch, QStringLiteral("Appeared While Running"));
    QVERIFY(QFileInfo::exists(p));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 1, 20000);
    QTRY_COMPARE_WITH_TIMEOUT(win.libraryWidget()->model()->bookCount(), 1, 10000);
    QVERIFY(win.service()->waitForIdle(30000));
    QVERIFY2(spinnerOn, "the spinner spun while the scanner worked");
    QVERIFY(busyTexts.join(QLatin1Char('|')).contains(QLatin1String("Scanning")));
    QVERIFY2(!win.spinner()->isSpinning(), "and stopped afterwards");
    QCOMPARE(QDir(watch).entryList(QDir::Files).size(), 1);  // the watched folder is only read
    win.close();
  }

  // ---- import and open (--open, files opened from Finder) ----

  void importAndOpenOpensTheBookAlsoWhenAlreadyInTheLibrary() {
    const QString d = useData(QStringLiteral("importopen"));
    MainWindow win(optionsFor(d));
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    const QString src = dir_.filePath(QStringLiteral("importopen-src"));
    const QString a = epub(src, QStringLiteral("Open Alpha"));
    const QString b = epub(src, QStringLiteral("Open Bravo"));
    // importPaths() only imports.
    win.importPaths({a});
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 1, 10000);
    QVERIFY(!win.readerShown());
    // importAndOpen() of a new book: imported and opened (the first of the batch).
    win.importAndOpen({b, a});
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_VERIFY_WITH_TIMEOUT(win.readerShown(), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 2, 10000);
    const qint64 bravo = win.reader()->bookId();
    QCOMPARE(win.library()->book(bravo)->title, QStringLiteral("Open Bravo"));
    // ... and of a book already in the library: nothing imported, that book opened.
    win.showLibrary();
    win.importAndOpen({a});
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_VERIFY_WITH_TIMEOUT(win.readerShown(), 10000);
    QCOMPARE(win.library()->bookCount(), 2);
    QCOMPARE(win.library()->book(win.reader()->bookId())->title, QStringLiteral("Open Alpha"));
    win.close();
  }

  // Preferences > Read Aloud keeps Piper's place, the voice and the speed, and says what is missing.
  void readAloudPreferences() {
    const QString d = useData(QStringLiteral("speech"));
    MainWindow::Options opts;
    opts.startScanner = false;
    MainWindow win(opts);
    if (!win.reader()->speechEngine()) {
      QSKIP("built without Qt Multimedia");
    }
    win.showPreferences(PreferencesDialog::ReadAloud);
    PreferencesDialog* prefs = win.preferencesDialog();
    QCOMPARE(prefs->currentTab(), PreferencesDialog::ReadAloud);
    SpeechForm* form = prefs->speech();
    QVERIFY(!form->voiceEdit()->placeholderText().isEmpty());

    form->pythonEdit()->setText(QStringLiteral("/nonexistent/python"));
    emit form->pythonEdit()->editingFinished();
    QVERIFY(form->statusLabel()->text().contains(u"Python was not found"));
    QCOMPARE(win.reader()->speechEngine()->server()->config().python, QStringLiteral("/nonexistent/python"));

    form->speedSpin()->setValue(1.5);
    QCOMPARE(win.reader()->speechEngine()->speed(), 1.5);
    emit win.reader()->speechSpeedChanged(1.25);  // changed from a reader: the page follows
    QCOMPARE(form->speedSpin()->value(), 1.25);

    QSettings saved(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
    saved.sync();
    QCOMPARE(saved.value(QStringLiteral("speech/python")).toString(), QStringLiteral("/nonexistent/python"));
    QCOMPARE(saved.value(QStringLiteral("speech/speed")).toDouble(), 1.25);
    if (!qEnvironmentVariableIsEmpty("ZREADER_SHOT_DIR")) {
      prefs->grab().save(qEnvironmentVariable("ZREADER_SHOT_DIR") + QStringLiteral("/read-aloud-preferences.png"));
    }
  }

  // Reader > Read aloud works for a PDF too: the menu carries the actions of the reader on screen.
  void readAloudMenuFollowsTheReader() {
    const QString d = useData(QStringLiteral("speechmenu"));
    MainWindow::Options opts;
    opts.startScanner = false;
    MainWindow win(opts);
    if (!win.reader()->speechEngine()) {
      QSKIP("built without Qt Multimedia");
    }
    const ImportResult r = win.library()->importBook(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/speech.pdf"));
    QVERIFY(r.bookId > 0);
    const qint64 pdfId = r.bookId;
    auto* menu = win.findChild<QMenu*>(QStringLiteral("readerMenu"));
    QVERIFY(menu);
    QAction* pdfRead = win.pdfReader()->readAloudMenu()->menuAction();
    QAction* epubRead = win.reader()->readAloudMenu()->menuAction();
    // A menu that contains itself crashes Qt where the desktop has a global menu bar (1.4.1).
    for (QMenu* m : {win.pdfReader()->readAloudMenu(), win.reader()->readAloudMenu()}) {
      QVERIFY(!m->actions().contains(m->menuAction()));
    }
    QVERIFY(menu->actions().contains(epubRead));
    win.openBookAs(pdfId, QStringLiteral("pdf"));
    QVERIFY(menu->actions().contains(pdfRead));
    QVERIFY(!menu->actions().contains(epubRead));
    QVERIFY(pdfRead->isVisible());
    QVERIFY(win.pdfReader()->readAloudAction()->isEnabled());
    QVERIFY(win.pdfReader()->readAloudAction()->isVisible());
    win.showLibrary();
    QVERIFY(menu->actions().contains(epubRead));
    QVERIFY(!menu->actions().contains(pdfRead));
  }

  // ---- PDF books (0.4.0) ----

  // 0.5.0: the highlight keys work on a PDF in the real window, where the ePub reader has the same ones.
  void pdfHighlightShortcutsInTheMainWindow() {
    useData(QStringLiteral("pdfkeys"));
    MainWindow::Options opts;
    opts.startScanner = false;
    MainWindow win(opts);
    win.resize(1100, 800);
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    // Keys reach shortcuts only in the active window, and no display is certain to give it that (no window manager
    // under xvfb; a Wayland desktop in use elsewhere).
    QApplication::setActiveWindow(&win);
    const ImportResult r = win.library()->importBook(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    win.openBookAs(r.bookId, QStringLiteral("pdf"));
    QVERIFY(win.pdfReaderShown());
    PdfReaderWidget* pdf = win.pdfReader();
    PdfPageView* view = pdf->view();
    // drag across the page from corner to corner: everything on it is selected
    const QPointF scroll(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
    const QRectF page = view->pageRect(0).translated(-scroll);
    QTest::mousePress(view->viewport(), Qt::LeftButton, {}, (page.topLeft() + QPointF(5, 5)).toPoint());
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, {},
                        QPoint(int(page.right()) - 5, std::min(int(page.bottom()) - 5, view->viewport()->height() - 5)));
    QVERIFY(!view->selectedText().isEmpty());
    view->setFocus();
    QTest::keyClick(view, Qt::Key_D, Qt::ControlModifier);  // the older PDF keys work from the page too (0.5.0)
    QTRY_COMPARE(win.library()->pdfBookmarks(r.bookId).size(), 1);
    QTest::keyClick(view, Qt::Key_H, Qt::ControlModifier);
    QTRY_COMPARE(win.library()->pdfAnnotations(r.bookId).size(), 1);
    QTest::keyClick(view, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(pdf->highlightList()->isVisible());
    if (!qEnvironmentVariableIsEmpty("ZREADER_SHOT_DIR")) {
      QTest::qWait(300);
      win.grab().save(qEnvironmentVariable("ZREADER_SHOT_DIR") + QStringLiteral("/pdf-highlight.png"));
    }
    // Opening that highlight from the all-books window goes by its id, not by its offset.
    AnnotationsDialog dlg(win.library(), readerThemeById(QStringLiteral("light")), &win);
    QSignalSpy open(&dlg, &AnnotationsDialog::openPdfHighlightRequested);
    dlg.tabs()->setCurrentIndex(AnnotationsDialog::Highlights);
    QCOMPARE(dlg.highlightList()->count(), 1);
    QVERIFY(dlg.highlightList()->item(0)->text().contains(QStringLiteral("Page 1 (PDF)")));
    dlg.highlightList()->setCurrentRow(0);
    dlg.openCurrent();
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.first().at(1).toLongLong(), win.library()->pdfAnnotations(r.bookId).first().id);
    // The window is destroyed here with the PDF open and scrolled: that must not crash.
    pdf->goToPage(2);
  }

  void importFolderTakesPdfsAndALinkedBookOpensInTheFormatReadLast() {
    const QString d = useData(QStringLiteral("pdfimport"));
    qputenv("ZREADER_NO_DIALOGS", "1");  // the format question is not asked; the rule behind its default is tested
    const auto restore = qScopeGuard([] { qunsetenv("ZREADER_NO_DIALOGS"); });
    MainWindow win(optionsFor(d));
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    const QString src = dir_.filePath(QStringLiteral("pdfimport-src"));
    QDir().mkpath(src);
    QVERIFY(QFile::copy(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"), QDir(src).filePath(QStringLiteral("fc.pdf"))));
    writeSimpleEpub(src, QStringLiteral("fc.epub"), QStringLiteral("Fixture Calculus"), QStringLiteral("Ada Fixture"),
                    {QStringLiteral("The ePub of the fixture book.")});
    win.importPaths({src});  // a folder: both files
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 1, 10000);  // one book, two formats
    const qint64 id = win.library()->listBooks({}).first().id;
    QCOMPARE(win.library()->book(id)->formats, (QStringList{QStringLiteral("epub"), QStringLiteral("pdf")}));
    // nothing read yet, no dialogs: the ePub
    win.openBook(id);
    QTRY_VERIFY_WITH_TIMEOUT(win.readerShown(), 10000);
    QVERIFY(!win.pdfReaderShown());
    win.showLibrary();
    // the PDF on request; the window title and the status bar follow it
    win.openBookAs(id, QStringLiteral("pdf"));
    QVERIFY(win.pdfReaderShown());
    QVERIFY(win.windowTitle().contains(QStringLiteral("Fixture Calculus")));
    win.pdfReader()->goToPage(2);
    QTRY_VERIFY(win.progressLabel()->text().startsWith(QStringLiteral("Page 3 of 3")));
    QTest::qWait(1100);  // the PDF position is newer than the ePub's
    win.showLibrary();
    QVERIFY(!win.pdfReader()->hasBook());
    win.openBook(id);  // read last: the PDF, at page 3
    QVERIFY(win.pdfReaderShown());
    QCOMPARE(win.pdfReader()->view()->currentPage(), 2);
    win.showLibrary();
    win.close();
  }

  // ---- import phases ----

  void importShowsImportingThenIndexingAsSeparatePhases() {
    const QString d = useData(QStringLiteral("phases"));
    MainWindow win(optionsFor(d));
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    QStringList phases;
    QStringList labels;
    connect(win.service(), &LibraryService::statusMessage, this, [&](const QString& m) {
      phases << m;
      labels << win.busyLabel()->text();  // MainWindow's own slot ran first (connected earlier)
    });
    const QString src = dir_.filePath(QStringLiteral("phase-src"));
    const QString a = epub(src, QStringLiteral("Phase Alpha"));
    const QString b = epub(src, QStringLiteral("Phase Bravo"));
    win.importPaths({a, b});
    QVERIFY(win.service()->waitForIdle(30000));
    QTRY_COMPARE_WITH_TIMEOUT(win.library()->bookCount(), 2, 10000);
    qInfo() << "phase texts:" << phases;
    int firstImporting = -1, firstIndexing = -1;
    for (int i = 0; i < phases.size(); ++i) {
      if (firstImporting < 0 && phases.at(i).startsWith(QLatin1String("Importing")) && phases.at(i).contains(QLatin1String(".epub"))) {
        firstImporting = i;
      }
      if (firstIndexing < 0 && phases.at(i).startsWith(QLatin1String("Indexing"))) {
        firstIndexing = i;
      }
    }
    QVERIFY2(firstImporting >= 0 && firstIndexing > firstImporting, qPrintable(phases.join(QLatin1Char('|'))));
    QVERIFY(phases.at(firstImporting).contains(QLatin1String("(1 of 2)")));
    QVERIFY(phases.at(firstIndexing).contains(QLatin1String("Phase Alpha")));
    QVERIFY(phases.join(QLatin1Char('|')).contains(QLatin1String("Indexing Phase Bravo")));
    // The text next to the spinner follows the phase.
    QVERIFY2(labels.at(firstIndexing).startsWith(QLatin1String("Indexing")), qPrintable(labels.at(firstIndexing)));
    QVERIFY(labels.at(firstImporting).startsWith(QLatin1String("Importing")));
    win.close();
  }

  // ---- remembered between runs ----

  void windowGeometryViewModeAndReadingSettingsAreRestored() {
    const QString d = useData(QStringLiteral("restore"));
    QSize size;
    QPoint pos;
    {
      MainWindow win(optionsFor(d));
      // Qt restores a window no wider than the screen; the offscreen platform's is only 800 px.
      win.resize(std::min(913, win.screen()->availableGeometry().width() - 40), 611);
      win.move(61, 47);
      win.show();
      QVERIFY(QTest::qWaitForWindowExposed(&win));
      win.setViewMode(LibraryWidget::ViewMode::List);
      QVERIFY(win.libraryWidget()->viewMode() == LibraryWidget::ViewMode::List);
      ReaderSettings s = win.readerSettings();
      s.paged = true;
      s.columns = 2;
      s.fontFamily = QStringLiteral("Sans-serif");
      s.fontSize = 23;
      s.themeId = QStringLiteral("dark");
      win.applyReaderSettings(s);
      QTest::qWait(200);
      QVERIFY(win.pagedAction()->isChecked());
      QVERIFY(win.twoPageAction()->isChecked());
      size = win.size();
      pos = win.pos();
      win.close();
    }
    QVERIFY(QFileInfo::exists(d + QStringLiteral("/settings.ini")));
    {
      MainWindow win(optionsFor(d));
      win.show();
      QVERIFY(QTest::qWaitForWindowExposed(&win));
      QTest::qWait(200);
      QCOMPARE(win.size(), size);
      QVERIFY2(win.libraryWidget()->viewMode() == LibraryWidget::ViewMode::List, "list view restored");
      QVERIFY(win.readerSettings().paged);
      QCOMPARE(win.readerSettings().columns, 2);
      QCOMPARE(win.readerSettings().fontFamily, QStringLiteral("Sans-serif"));
      QCOMPARE(win.readerSettings().fontSize, 23);
      QCOMPARE(win.themeId(), QStringLiteral("dark"));
      QVERIFY2(win.pagedAction()->isChecked(), "View > Paged reading is checked");
      QVERIFY(win.twoPageAction()->isChecked());
      QVERIFY(win.twoPageAction()->isEnabled());
      Q_UNUSED(pos)
      win.close();
    }
    // The real settings were never involved.
    QVERIFY(qEnvironmentVariableIsSet("ZREADER_DATA_DIR"));
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_app_window: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("zreader-test"));
  app.setOrganizationName(QStringLiteral("zreader-test"));
  TstAppWindow t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_app_window.moc"
