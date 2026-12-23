#include "BookListModel.hpp"
#include "EpubFixture.hpp"
#include "LibraryService.hpp"
#include "LibraryWidget.hpp"
#include "MetadataDialog.hpp"
#include "ReturnActivates.hpp"
#include "WatchFoldersDialog.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTableView>
#include <QTimer>
#include <QListView>
#include <QMimeData>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

class TstGuiLibrary : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  QString src_;
  std::unique_ptr<Library> lib_;
  QList<qint64> ids_;  // alpha, bravo, charlie

  Library::Options options() const {
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("data/library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("data/books"));
    return o;
  }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    src_ = dir_.filePath(QStringLiteral("src"));
    QVERIFY(QDir().mkpath(src_));
    lib_ = std::make_unique<Library>(options());
    QVERIFY(lib_->open());
    int n = 0;
    for (const char* t : {"Alpha Waves", "Bravo Circuits", "Charlie Filters"}) {
      const QString p = writeSimpleEpub(src_, QStringLiteral("b%1.epub").arg(n), QString::fromLatin1(t),
                                        n == 0 ? QStringLiteral("Zed Author") : QStringLiteral("Amy Author"),
                                        {QStringLiteral("Body of %1 with the word quokka%2.").arg(QString::fromLatin1(t)).arg(n)},
                                        n == 1);
      const ImportResult r = lib_->importBook(p);
      QVERIFY(r.ok());
      ids_ << r.bookId;
      ++n;
    }
    lib_->setClock([] { return qint64(1'700'000'000'000); });
  }

  void modelListsAndSorts() {
    BookListModel m(lib_.get());
    m.reload();
    QCOMPARE(m.rowCount(), 3);
    QCOMPARE(m.columnCount(), int(BookListModel::ColumnCount));
    QCOMPARE(m.data(m.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Alpha Waves"));
    m.setSort(SortField::Title, Qt::DescendingOrder);
    QCOMPARE(m.data(m.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Charlie Filters"));
    m.sort(BookListModel::AuthorColumn, Qt::AscendingOrder);  // Amy, Amy, Zed
    QCOMPARE(m.data(m.index(2, BookListModel::AuthorColumn), Qt::DisplayRole).toString(), QStringLiteral("Zed Author"));
    QCOMPARE(m.bookIdAt(m.index(2, 0)), ids_.at(0));
    QVERIFY(m.indexOfBook(ids_.at(1)).isValid());
    QVERIFY(!m.headerData(BookListModel::ProgressColumn, Qt::Horizontal, Qt::DisplayRole).toString().isEmpty());
  }

  void modelSearchUsesFts() {
    BookListModel m(lib_.get());
    m.setSearch(QStringLiteral("circu"));  // prefix match
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.data(m.index(0, 0), BookListModel::TitleRole).toString(), QStringLiteral("Bravo Circuits"));
    m.setSearch(QStringLiteral("author"));
    QCOMPARE(m.rowCount(), 3);
    m.setSearch(QStringLiteral("nothingmatches"));
    QCOMPARE(m.rowCount(), 0);
  }

  void modelCoversAndProgress() {
    QVERIFY(qGuiApp);
    BookListModel m(lib_.get());
    m.reload();
    // Every book has a cover: its own or a generated tile.
    for (int r = 0; r < m.rowCount(); ++r) {
      const QPixmap pm = m.data(m.index(r, 0), BookListModel::CoverRole).value<QPixmap>();
      QVERIFY2(!pm.isNull(), "cover thumbnail");
      QVERIFY(pm.width() <= BookListModel::kThumbWidth && pm.height() <= BookListModel::kThumbHeight);
    }
    ReadingState st;
    st.bookId = ids_.at(0);
    st.spineHref = QStringLiteral("ch1.xhtml");
    st.charOffset = 10;
    st.progress = 0.42;
    QVERIFY(lib_->saveReadingState(st));
    m.reload();
    const QModelIndex i = m.indexOfBook(ids_.at(0));
    QCOMPARE(m.data(i, BookListModel::ProgressRole).toDouble(), 0.42);
    QCOMPARE(m.data(m.index(i.row(), BookListModel::ProgressColumn), Qt::DisplayRole).toString(), QStringLiteral("42%"));
    QVERIFY(!m.data(m.index(i.row(), BookListModel::LastOpenedColumn), Qt::DisplayRole).toString().isEmpty());
    // Sorting by progress (client side).
    m.sort(BookListModel::ProgressColumn, Qt::DescendingOrder);
    QCOMPARE(m.bookIdAt(m.index(0, 0)), ids_.at(0));
    // Continue-reading mode lists only started books.
    m.setContinueReadingMode(true);
    QCOMPARE(m.rowCount(), 1);
    m.setContinueReadingMode(false);
  }

  void modelDragMimeData() {
    BookListModel m(lib_.get());
    m.reload();
    QModelIndexList idx = {m.index(0, 0), m.index(1, 0)};
    std::unique_ptr<QMimeData> mime(m.mimeData(idx));
    QVERIFY(mime->hasFormat(QString::fromLatin1(BookListModel::kMimeType)));
    const QString text = QString::fromUtf8(mime->data(QString::fromLatin1(BookListModel::kMimeType)));
    QCOMPARE(text.split(QLatin1Char(',')).size(), 2);
    QVERIFY(m.flags(m.index(0, 0)).testFlag(Qt::ItemIsDragEnabled));
  }

  void libraryWidgetCollectionsAndRemove() {
    LibraryWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QCOMPARE(w.model()->bookCount(), 3);
    QVERIFY(w.shelfVisible());  // one started book

    const qint64 tag = w.createCollection(QStringLiteral("Reference"), CollectionKind::Tag);
    QVERIFY(tag > 0);
    QCOMPARE(w.createCollection(QStringLiteral("Reference"), CollectionKind::Tag), qint64(-1));  // duplicate
    QVERIFY(w.addBooksToCollection({ids_.at(1), ids_.at(2)}, tag));
    w.showCollection(tag);
    QCOMPARE(w.model()->bookCount(), 2);
    QVERIFY(!w.shelfVisible());  // only on All Books
    // The sidebar shows the collection with its count.
    bool found = false;
    QTreeWidgetItemIterator it(w.sidebar());
    while (*it) {
      found = found || (*it)->text(0).contains(QLatin1String("Reference"));
      ++it;
    }
    QVERIFY(found);

    // Rename and delete through the library, then the view falls back to All Books.
    QVERIFY(lib_->renameCollection(tag, QStringLiteral("Refs")));
    w.reload();
    QVERIFY(lib_->deleteCollection(tag));
    w.reload();
    QCOMPARE(w.model()->bookCount(), 3);

    // Remove from library (no prompt in tests).
    QSignalSpy edited(&w, &LibraryWidget::libraryEdited);
    QVERIFY(w.removeFromLibrary({ids_.at(2)}, false));
    QCOMPARE(edited.count(), 1);
    QCOMPARE(w.model()->bookCount(), 2);
    QVERIFY(!lib_->book(ids_.at(2)).has_value());
  }

  void libraryWidgetOpenSignalAndViewModes() {
    LibraryWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QSignalSpy open(&w, &LibraryWidget::openBookRequested);
    emit w.gridView()->activated(w.model()->index(1, 0));
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.at(0).at(0).toLongLong(), w.model()->bookIdAt(w.model()->index(1, 0)));
    w.setViewMode(LibraryWidget::ViewMode::List);
    QVERIFY(w.tableView()->isVisible());
    QVERIFY(!w.gridView()->isVisible());
    emit w.tableView()->activated(w.model()->index(0, 0));
    QCOMPARE(open.count(), 2);
    w.setViewMode(LibraryWidget::ViewMode::Grid);
    QVERIFY(w.gridView()->isVisible());
    w.setSearchText(QStringLiteral("nomatchatall"));
    QCOMPARE(w.model()->bookCount(), 0);
    w.setSearchText(QString());
    QCOMPARE(w.model()->bookCount(), 2);
  }

  // Regression: a real double-click (not a synthetic activated()) must open the book in the cover grid and in the
  // list. The grid's default DoubleClicked edit trigger used to start an inline title editor instead, which swallows
  // activated(), so on macOS double-clicking a cover did nothing.
  // Qt on macOS does not emit activated() for Return, so every list that opens things with it uses returnActivates().
  void returnActivatesTheCurrentItemOnce() {
    QListWidget list;
    returnActivates(&list);
    list.addItems({QStringLiteral("one"), QStringLiteral("two")});
    list.item(1)->setFlags(list.item(1)->flags() | Qt::ItemIsEditable);
    list.setEditTriggers(QAbstractItemView::NoEditTriggers);
    list.show();
    list.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&list));
    list.setFocus();
    QSignalSpy activated(&list, &QListWidget::itemActivated);
    list.setCurrentItem(nullptr);
    QTest::keyClick(&list, Qt::Key_Return);
    QCOMPARE(activated.count(), 0);  // nothing selected
    list.setCurrentRow(1);
    QTest::keyClick(&list, Qt::Key_Return);
    QCOMPARE(activated.count(), 1);
    QTest::keyClick(&list, Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(activated.count(), 2);

    // The Return that finishes an inline edit commits it and opens nothing.
    list.editItem(list.item(1));
    auto* editor = list.findChild<QLineEdit*>();
    QVERIFY(editor);
    QTRY_VERIFY(editor->hasFocus());
    editor->setText(QStringLiteral("renamed"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(list.item(1)->text(), QStringLiteral("renamed"));
    QCOMPARE(activated.count(), 2);
  }

  void doubleClickOpensBookInGridAndList() {
    LibraryWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QSignalSpy open(&w, &LibraryWidget::openBookRequested);

    w.setViewMode(LibraryWidget::ViewMode::Grid);
    QListView* grid = w.gridView();
    QVERIFY(grid->isVisible());
    QCoreApplication::processEvents();
    const QModelIndex gi = w.model()->index(1, 0);
    grid->scrollTo(gi);
    const QRect gr = grid->visualRect(gi);
    QVERIFY(gr.isValid() && !gr.isEmpty());
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, gr.center());
    QTest::mouseDClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, gr.center());
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.at(0).at(0).toLongLong(), w.model()->bookIdAt(gi));
    QVERIFY(grid->findChildren<QLineEdit*>().isEmpty());

    w.setViewMode(LibraryWidget::ViewMode::List);
    QTableView* table = w.tableView();
    QVERIFY(table->isVisible());
    QCoreApplication::processEvents();
    const QModelIndex ti = w.model()->index(0, BookListModel::TitleColumn);
    const QRect tr = table->visualRect(ti);
    QVERIFY(tr.isValid() && !tr.isEmpty());
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, tr.center());
    QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, tr.center());
    QCOMPARE(open.count(), 2);
    QVERIFY(table->findChildren<QLineEdit*>().isEmpty());

    // Return/Enter on the current book opens it too (on macOS EditKeyPressed would start an editor instead).
    table->setCurrentIndex(ti);
    table->setFocus();
    QTest::keyClick(table, Qt::Key_Return);
    QCOMPARE(open.count(), 3);
    QVERIFY(table->findChildren<QLineEdit*>().isEmpty());

    w.setViewMode(LibraryWidget::ViewMode::Grid);
    grid->setCurrentIndex(gi);
    grid->setFocus();
    QTest::keyClick(grid, Qt::Key_Return);
    QCOMPARE(open.count(), 4);
    QVERIFY(grid->findChildren<QLineEdit*>().isEmpty());

    // The trigger sets themselves are platform independent: nothing that edits on double-click, Return or typing.
    QCOMPARE(grid->editTriggers(), QAbstractItemView::NoEditTriggers);
    const auto bad = QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed;
    QVERIFY(!(table->editTriggers() & bad));
  }

  void serviceImportsOnWorkerThread() {
    LibraryService svc(options());
    QSignalSpy busy(&svc, &LibraryService::busyChanged);
    QSignalSpy done(&svc, &LibraryService::importFinished);
    QSignalSpy changed(&svc, &LibraryService::libraryChanged);
    const QString p1 = writeSimpleEpub(src_, QStringLiteral("w1.epub"), QStringLiteral("Delta Worker"), QStringLiteral("D"),
                                       {QStringLiteral("Worker book one.")});
    const QString p2 = writeSimpleEpub(src_, QStringLiteral("w2.epub"), QStringLiteral("Echo Worker"), QStringLiteral("E"),
                                       {QStringLiteral("Worker book two.")});
    const QString bad = src_ + QStringLiteral("/bad.epub");
    QFile f(bad);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("not a zip");
    f.close();
    svc.importFiles({p1, p2, p1, bad});
    QVERIFY(svc.isBusy());
    QVERIFY(svc.waitForIdle(30000));
    QVERIFY(!svc.isBusy());
    QCOMPARE(busy.count(), 2);
    QCOMPARE(busy.at(0).at(0).toBool(), true);
    QCOMPARE(busy.at(1).at(0).toBool(), false);
    QCOMPARE(done.count(), 1);
    const auto s = done.at(0).at(0).value<ImportSummary>();
    QCOMPARE(s.imported, 2);
    QCOMPARE(s.duplicates, 1);
    QCOMPARE(s.failed, 1);
    QCOMPARE(s.newBookIds.size(), 2);
    // bookIds: every file now in the library, in input order (the repeated p1 is the same book).
    QCOMPARE(s.bookIds, (QList<qint64>{s.newBookIds.at(0), s.newBookIds.at(1), s.newBookIds.at(0)}));
    QVERIFY(s.errors.first().contains(QLatin1String("bad.epub")));
    QCOMPARE(changed.count(), 1);
    // The UI-thread connection sees the new books (WAL).
    QVERIFY(lib_->book(s.newBookIds.first()).has_value());
  }

  void serviceScansWatchFolders() {
    const QString watch = dir_.filePath(QStringLiteral("watch"));
    QVERIFY(QDir().mkpath(watch));
    writeSimpleEpub(watch, QStringLiteral("n1.epub"), QStringLiteral("Foxtrot Watched"), QStringLiteral("F"),
                    {QStringLiteral("Watched book.")});
    // Make it old enough for the scanner's "still copying" guard.
    QFile::setPermissions(watch + QStringLiteral("/n1.epub"), QFile::ReadOwner | QFile::WriteOwner);
    QFile file(watch + QStringLiteral("/n1.epub"));
    QVERIFY(file.open(QIODevice::ReadWrite));
    file.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime);
    file.close();
    QVERIFY(lib_->addWatchFolder(watch) > 0);
    LibraryService svc(options());
    QSignalSpy scanned(&svc, &LibraryService::scanFinished);
    QSignalSpy busy(&svc, &LibraryService::busyChanged);
    svc.scanNow();
    QVERIFY(svc.waitForIdle(30000));
    QCOMPARE(scanned.count(), 1);
    const auto r = scanned.at(0).at(0).value<ScanReport>();
    QCOMPARE(r.imported, 1);
    QCOMPARE(busy.count(), 2);
    // The watched folder is untouched.
    QCOMPARE(QDir(watch).entryList(QDir::Files).size(), 1);
  }

  void watchFoldersDialog() {
    LibraryService svc(options());
    WatchFoldersDialog dlg(lib_.get(), &svc);
    const int before = dlg.table()->rowCount();
    const QString extra = dir_.filePath(QStringLiteral("extra-watch"));
    QVERIFY(QDir().mkpath(extra));
    QSignalSpy changed(&dlg, &WatchFoldersDialog::foldersChanged);
    QVERIFY(dlg.addFolder(extra, true, false));
    QCOMPARE(dlg.table()->rowCount(), before + 1);
    // Find the row and toggle the options.
    int row = -1;
    for (int r = 0; r < dlg.table()->rowCount(); ++r) {
      if (dlg.table()->item(r, WatchFoldersDialog::PathColumn)->text() == extra) {
        row = r;
      }
    }
    QVERIFY(row >= 0);
    dlg.table()->item(row, WatchFoldersDialog::RequireMountColumn)->setCheckState(Qt::Checked);
    dlg.table()->item(row, WatchFoldersDialog::RecursiveColumn)->setCheckState(Qt::Unchecked);
    dlg.table()->item(row, WatchFoldersDialog::EnabledColumn)->setCheckState(Qt::Unchecked);
    bool ok = false;
    for (const WatchFolder& f : lib_->watchFolders()) {
      if (f.path == extra) {
        ok = f.requireMount && !f.recursive && !f.enabled;
      }
    }
    QVERIFY2(ok, "toggles are stored");
    QVERIFY(changed.count() >= 3);
    dlg.table()->selectRow(row);
    dlg.table()->setCurrentCell(row, WatchFoldersDialog::PathColumn);
    QTest::mouseClick(dlg.findChildren<QPushButton*>().at(1), Qt::LeftButton);  // Remove
    QCOMPARE(dlg.table()->rowCount(), before);
  }

  // ---- metadata editing ----
 private:
  struct EditFx {
    QString dir;
    std::unique_ptr<Library> lib;
    QList<qint64> ids;  // Delta (Dan Dull, series Dawn #2), Echo (Dan Dull, series Dawn #1), Foxtrot (Eve Even, none)
  };
  int editSeq_ = 0;
  EditFx makeEditFx() {
    EditFx f;
    f.dir = dir_.filePath(QStringLiteral("edit-%1").arg(++editSeq_));
    const QString srcDir = f.dir + QStringLiteral("/src");
    QDir().mkpath(srcDir);
    Library::Options o;
    o.dbPath = f.dir + QStringLiteral("/library.db");
    o.booksDir = f.dir + QStringLiteral("/books");
    f.lib = std::make_unique<Library>(o);
    if (!f.lib->open()) {
      qFatal("cannot open the edit library");
    }
    struct Row { const char* title; const char* author; const char* series; const char* index; };
    const Row rows[] = {{"Delta Dawn", "Dan Dull", "Dawn", "2"}, {"Echo Dawn", "Dan Dull", "Dawn", "1"}, {"Foxtrot Night", "Eve Even", "", ""}};
    for (const Row& r : rows) {
      QString meta;
      if (*r.series) {
        meta = QStringLiteral("<meta name=\"calibre:series\" content=\"%1\"/><meta name=\"calibre:series_index\" content=\"%2\"/>")
                   .arg(QString::fromLatin1(r.series), QString::fromLatin1(r.index));
      }
      const QString p = writeSimpleEpub(srcDir, QStringLiteral("e%1.epub").arg(f.ids.size()), QString::fromLatin1(r.title),
                                        QString::fromLatin1(r.author), {QStringLiteral("Body of %1.").arg(QString::fromLatin1(r.title))},
                                        false, meta);
      const ImportResult res = f.lib->importBook(p);
      if (!res.ok()) {
        qFatal("cannot import");
      }
      f.ids << res.bookId;
    }
    return f;
  }
  static int rowOf(const BookListModel& m, qint64 id) {
    for (int r = 0; r < m.rowCount(); ++r) {
      if (m.bookIdAt(m.index(r, 0)) == id) {
        return r;
      }
    }
    return -1;
  }
  static void closeDialogSoon(const std::function<void(MetadataDialog*)>& act) {
    QTimer::singleShot(50, [act] {
      for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* d = qobject_cast<MetadataDialog*>(w); d && d->isVisible()) {
          act(d);
          return;
        }
      }
      qWarning("no metadata dialog was shown");
    });
  }

 private slots:
  void modelEditsTitleAuthorSeriesInline() {
    EditFx f = makeEditFx();
    BookListModel m(f.lib.get());
    m.reload();
    QCOMPARE(m.columnCount(), int(BookListModel::ColumnCount));
    QVERIFY(BookListModel::SeriesColumn < BookListModel::ColumnCount);
    const int row = rowOf(m, f.ids[0]);
    QVERIFY(row >= 0);
    // Not editable until asked to (the grid, the Continue Reading shelf).
    QVERIFY(!(m.flags(m.index(row, BookListModel::TitleColumn)) & Qt::ItemIsEditable));
    m.setEditable(true);
    QVERIFY(m.flags(m.index(row, BookListModel::TitleColumn)) & Qt::ItemIsEditable);
    QVERIFY(m.flags(m.index(row, BookListModel::AuthorColumn)) & Qt::ItemIsEditable);
    QVERIFY(m.flags(m.index(row, BookListModel::SeriesColumn)) & Qt::ItemIsEditable);
    QVERIFY(!(m.flags(m.index(row, BookListModel::ProgressColumn)) & Qt::ItemIsEditable));
    QVERIFY(!(m.flags(m.index(row, BookListModel::AddedColumn)) & Qt::ItemIsEditable));
    // The series cell reads "Dawn #2" but edits as "Dawn".
    QCOMPARE(m.data(m.index(row, BookListModel::SeriesColumn), Qt::DisplayRole).toString(), QStringLiteral("Dawn #2"));
    QCOMPARE(m.data(m.index(row, BookListModel::SeriesColumn), Qt::EditRole).toString(), QStringLiteral("Dawn"));
    QCOMPARE(m.data(m.index(row, BookListModel::TitleColumn), Qt::EditRole).toString(), QStringLiteral("Delta Dawn"));

    QSignalSpy edited(&m, &BookListModel::bookEdited);
    QVERIFY(m.setData(m.index(row, BookListModel::TitleColumn), QStringLiteral("Delta Dusk")));
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.first().first().toLongLong(), f.ids[0]);
    QCOMPARE(f.lib->book(f.ids[0])->title, QStringLiteral("Delta Dusk"));
    QVERIFY(f.lib->book(f.ids[0])->edited);
    QVERIFY(m.data(m.index(row, BookListModel::TitleColumn), Qt::ToolTipRole).toString().contains(QStringLiteral("edited")));
    QVERIFY(m.data(m.index(row, 0), BookListModel::EditedRole).toBool());
    QVERIFY(m.setData(m.index(row, BookListModel::AuthorColumn), QStringLiteral("Dina Dune")));
    QCOMPARE(f.lib->book(f.ids[0])->author, QStringLiteral("Dina Dune"));
    QVERIFY(m.setData(m.index(row, BookListModel::SeriesColumn), QStringLiteral("Dusk")));
    QCOMPARE(f.lib->book(f.ids[0])->series, QStringLiteral("Dusk"));
    QCOMPARE(f.lib->book(f.ids[0])->seriesIndex.value_or(-1), 2.0);  // the number stays
    // A blank title is refused; a blank series clears it.
    QVERIFY(!m.setData(m.index(row, BookListModel::TitleColumn), QStringLiteral("   ")));
    QCOMPARE(f.lib->book(f.ids[0])->title, QStringLiteral("Delta Dusk"));
    QVERIFY(m.setData(m.index(row, BookListModel::SeriesColumn), QString()));
    QVERIFY(f.lib->book(f.ids[0])->series.isEmpty());
    // Unchanged text is not an edit.
    edited.clear();
    QVERIFY(m.setData(m.index(row, BookListModel::TitleColumn), QStringLiteral("Delta Dusk")));
    QCOMPARE(edited.size(), 0);
    // Fields other than title/author/series are not writable.
    QVERIFY(!m.setData(m.index(row, BookListModel::ProgressColumn), QStringLiteral("50")));
  }

  void modelFiltersByAuthorAndSeriesAndSortsBySeries() {
    EditFx f = makeEditFx();
    BookListModel m(f.lib.get());
    m.reload();
    QCOMPARE(m.rowCount(), 3);
    m.setSeriesFilter(QStringLiteral("Dawn"));
    QCOMPARE(m.rowCount(), 2);
    m.setAuthorFilter(QStringLiteral("Eve Even"));  // replaces the series filter
    QCOMPARE(m.rowCount(), 1);
    QCOMPARE(m.data(m.index(0, BookListModel::TitleColumn), Qt::DisplayRole).toString(), QStringLiteral("Foxtrot Night"));
    QVERIFY(m.seriesFilter().isEmpty());
    m.setAuthorFilter(QString());
    QCOMPARE(m.rowCount(), 3);
    m.setCollection(std::nullopt);
    m.sort(BookListModel::SeriesColumn, Qt::AscendingOrder);
    QCOMPARE(m.sortField(), SortField::Series);
    QCOMPARE(m.data(m.index(0, BookListModel::TitleColumn), Qt::DisplayRole).toString(), QStringLiteral("Echo Dawn"));  // #1
    QCOMPARE(m.data(m.index(1, BookListModel::TitleColumn), Qt::DisplayRole).toString(), QStringLiteral("Delta Dawn"));  // #2
    QCOMPARE(m.data(m.index(2, BookListModel::TitleColumn), Qt::DisplayRole).toString(), QStringLiteral("Foxtrot Night"));
    // A search by the series name finds its books.
    m.setSearch(QStringLiteral("Dawn"));
    QCOMPARE(m.rowCount(), 2);
  }

  void metadataDialogEditsOneBook() {
    EditFx f = makeEditFx();
    const qint64 id = f.ids[2];
    const qint64 shelf = f.lib->createCollection(QStringLiteral("Winter"), CollectionKind::Shelf);
    QVERIFY(f.lib->setBookTags(id, {QStringLiteral("old-tag")}));
    MetadataDialog dlg(f.lib.get(), {id});
    QVERIFY(!dlg.isBulk());
    QCOMPARE(dlg.titleEdit()->text(), QStringLiteral("Foxtrot Night"));
    QCOMPARE(dlg.authorEdit()->text(), QStringLiteral("Eve Even"));
    QVERIFY(dlg.seriesEdit()->text().isEmpty());
    QCOMPARE(dlg.seriesIndexSpin()->value(), 0.0);
    QCOMPARE(dlg.tagsEdit()->text(), QStringLiteral("old-tag"));
    QCOMPARE(dlg.shelfList()->count(), 1);
    QCOMPARE(dlg.shelfList()->item(0)->checkState(), Qt::Unchecked);
    QVERIFY(dlg.editedNote()->text().contains(QStringLiteral("matches")));
    QVERIFY(!dlg.coverLabel()->pixmap(Qt::ReturnByValue).isNull());  // the generated tile

    dlg.titleEdit()->setText(QStringLiteral("Foxtrot Dawn"));
    QVERIFY(dlg.findChildren<QLabel*>().at(0)->font().bold());  // the Title label is marked as edited
    dlg.authorEdit()->setText(QStringLiteral("Eve Even; Fay Fine"));
    dlg.seriesEdit()->setText(QStringLiteral("Night Cycle"));
    dlg.seriesIndexSpin()->setValue(3.5);
    dlg.languageEdit()->setText(QStringLiteral("fr"));
    dlg.descriptionEdit()->setPlainText(QStringLiteral("Hand-written blurb."));
    dlg.tagsEdit()->setText(QStringLiteral(" fresh,  to-read , fresh"));
    dlg.shelfList()->item(0)->setCheckState(Qt::Checked);
    QVERIFY(dlg.editedNote()->text().contains(QStringLiteral("bold")));
    // The cover: choose a file.
    const QString png = dir_.filePath(QStringLiteral("cover.png"));
    QVERIFY(QImage(200, 300, QImage::Format_RGB32).save(png));
    QVERIFY(dlg.chooseCoverFile(png));
    QVERIFY(!dlg.chooseCoverFile(dir_.filePath(QStringLiteral("missing.png"))));
    QByteArray before = f.lib->cover(id);
    dlg.accept();
    QCOMPARE(dlg.result(), int(QDialog::Accepted));

    const auto b = *f.lib->book(id);
    QCOMPARE(b.title, QStringLiteral("Foxtrot Dawn"));
    QCOMPARE(b.author, QStringLiteral("Eve Even, Fay Fine"));
    QCOMPARE(b.series, QStringLiteral("Night Cycle"));
    QCOMPARE(b.seriesIndex.value_or(-1), 3.5);
    QCOMPARE(b.language, QStringLiteral("fr"));
    QCOMPARE(b.description, QStringLiteral("Hand-written blurb."));
    QVERIFY(b.coverCustom);
    QVERIFY(f.lib->cover(id) != before);
    QStringList names;
    for (const Collection& c : f.lib->collectionsForBook(id)) {
      names << c.name;
    }
    names.sort();
    QCOMPARE(names, (QStringList{"Winter", "fresh", "to-read"}));  // old-tag removed, no duplicate "fresh"
    Q_UNUSED(shelf)

    // Re-open: the edited fields are marked, the book's own value is in the tooltip; reset brings it back.
    MetadataDialog again(f.lib.get(), {id});
    QCOMPARE(again.titleEdit()->text(), QStringLiteral("Foxtrot Dawn"));
    const auto labels = again.findChildren<QLabel*>();
    QVERIFY(labels.at(0)->font().bold());
    QVERIFY(labels.at(0)->toolTip().contains(QStringLiteral("Foxtrot Night")));
    QVERIFY(again.useBookCoverButton()->isEnabled());
    again.resetToBooksOwnMetadata();
    QCOMPARE(again.titleEdit()->text(), QStringLiteral("Foxtrot Night"));
    QCOMPARE(again.authorEdit()->text(), QStringLiteral("Eve Even"));
    QVERIFY(again.seriesEdit()->text().isEmpty());
    QVERIFY(!labels.at(0)->font().bold());
    // Nothing is written before OK.
    QCOMPARE(f.lib->book(id)->title, QStringLiteral("Foxtrot Dawn"));
    again.accept();
    QCOMPARE(f.lib->book(id)->title, QStringLiteral("Foxtrot Night"));
    QVERIFY(!f.lib->book(id)->edited);
    QVERIFY(!f.lib->book(id)->coverCustom);
    QCOMPARE(f.lib->cover(id), before.isEmpty() ? QByteArray() : f.lib->originalCover(id));
    QCOMPARE(f.lib->collectionsForBook(id).size(), 3);  // tags and shelves are not reset
  }

  void metadataDialogCancelWritesNothing() {
    EditFx f = makeEditFx();
    MetadataDialog dlg(f.lib.get(), {f.ids[0]});
    dlg.titleEdit()->setText(QStringLiteral("Should Not Stick"));
    dlg.reject();
    QCOMPARE(f.lib->book(f.ids[0])->title, QStringLiteral("Delta Dawn"));
    QVERIFY(!f.lib->book(f.ids[0])->edited);
  }

  void metadataDialogUseBooksOwnCoverOnly() {
    EditFx f = makeEditFx();
    const qint64 id = f.ids[0];
    const QByteArray own = f.lib->cover(id);
    QVERIFY(f.lib->setCover(id, QByteArray()) == false);
    QImage img(120, 180, QImage::Format_RGB32);
    img.fill(Qt::red);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    QVERIFY(f.lib->setCover(id, png));
    QVERIFY(f.lib->cover(id) != own);
    MetadataDialog dlg(f.lib.get(), {id});
    QVERIFY(dlg.useBookCoverButton()->isEnabled());
    dlg.useBooksOwnCover();
    dlg.accept();
    QCOMPARE(f.lib->cover(id), own);
    QVERIFY(!f.lib->book(id)->edited);
  }

  void metadataDialogBulkEdit() {
    EditFx f = makeEditFx();
    MetadataDialog dlg(f.lib.get(), {f.ids[0], f.ids[2]});
    QVERIFY(dlg.isBulk());
    QVERIFY(!dlg.bulkAuthorEdit()->isEnabled());  // untouched fields stay off
    dlg.setAuthorCheck()->setChecked(true);
    QVERIFY(dlg.bulkAuthorEdit()->isEnabled());
    dlg.bulkAuthorEdit()->setText(QStringLiteral("Group Author"));
    dlg.addTagsEdit()->setText(QStringLiteral("batch, reviewed"));
    dlg.accept();
    QCOMPARE(dlg.changedCount(), 2);
    for (qint64 id : {f.ids[0], f.ids[2]}) {
      QCOMPARE(f.lib->book(id)->author, QStringLiteral("Group Author"));
      QCOMPARE(f.lib->collectionsForBook(id).size(), 2);
    }
    QCOMPARE(f.lib->book(f.ids[0])->series, QStringLiteral("Dawn"));  // series box was not ticked
    QCOMPARE(f.lib->book(f.ids[1])->author, QStringLiteral("Dan Dull"));  // not selected
    MetadataDialog second(f.lib.get(), {f.ids[0], f.ids[2]});
    second.setSeriesCheck()->setChecked(true);
    second.bulkSeriesEdit()->setText(QStringLiteral("Anthology"));
    second.removeTagsEdit()->setText(QStringLiteral("batch"));
    second.accept();
    QCOMPARE(f.lib->book(f.ids[2])->series, QStringLiteral("Anthology"));
    QCOMPARE(f.lib->collectionsForBook(f.ids[2]).size(), 1);
  }

  void libraryWidgetEditsGroupsAndContextMenu() {
    EditFx f = makeEditFx();
    LibraryWidget w(f.lib.get());
    w.resize(900, 600);
    w.show();
    // Sidebar groups for authors and series.
    auto groupNames = [&](int headerKind) {
      QStringList out;
      for (int i = 0; i < w.sidebar()->topLevelItemCount(); ++i) {
        auto* top = w.sidebar()->topLevelItem(i);
        if (top->data(0, SidebarTree::KindRole).toInt() == headerKind) {
          for (int c = 0; c < top->childCount(); ++c) {
            out << top->child(c)->text(0);
          }
        }
      }
      return out;
    };
    QCOMPARE(groupNames(SidebarTree::AuthorsHeader), (QStringList{"Dan Dull  (2)", "Eve Even  (1)"}));
    QCOMPARE(groupNames(SidebarTree::SeriesHeader), (QStringList{"Dawn  (2)"}));
    w.showAuthor(QStringLiteral("Eve Even"));
    QCOMPARE(w.model()->rowCount(), 1);
    w.showSeries(QStringLiteral("Dawn"));
    QCOMPARE(w.model()->rowCount(), 2);
    w.showAllBooks();
    QCOMPARE(w.model()->rowCount(), 3);

    // The context menu.
    auto menu = w.bookContextMenu({f.ids[0]});
    QAction* edit = menu->findChild<QAction*>(QStringLiteral("editMetadataAction"));
    QVERIFY(edit);
    QCOMPARE(edit->text(), QStringLiteral("Edit Metadata…"));
    QVERIFY(!menu->findChild<QAction*>(QStringLiteral("resetMetadataAction")));  // nothing to reset yet
    auto multi = w.bookContextMenu({f.ids[0], f.ids[1]});
    QVERIFY(multi->findChild<QAction*>(QStringLiteral("editMetadataAction"))->text().contains(QStringLiteral("2 Books")));

    // Triggering it opens the dialog; accept after editing.
    closeDialogSoon([](MetadataDialog* d) {
      d->titleEdit()->setText(QStringLiteral("Delta Renamed"));
      d->authorEdit()->setText(QStringLiteral("Eve Even"));
      d->accept();
    });
    edit->trigger();
    QCOMPARE(f.lib->book(f.ids[0])->title, QStringLiteral("Delta Renamed"));
    QVERIFY(w.model()->rowCount() == 3);
    QCOMPARE(groupNames(SidebarTree::AuthorsHeader), (QStringList{"Dan Dull  (1)", "Eve Even  (2)"}));  // regrouped
    auto menu2 = w.bookContextMenu({f.ids[0]});
    QVERIFY(menu2->findChild<QAction*>(QStringLiteral("resetMetadataAction")));
    QVERIFY(w.resetMetadata({f.ids[0]}, false));
    QCOMPARE(f.lib->book(f.ids[0])->title, QStringLiteral("Delta Dawn"));
    QCOMPARE(groupNames(SidebarTree::AuthorsHeader), (QStringList{"Dan Dull  (2)", "Eve Even  (1)"}));
    QVERIFY(!w.resetMetadata({f.ids[0]}, false));  // nothing to reset any more

    // Bulk edit through the widget.
    closeDialogSoon([](MetadataDialog* d) {
      d->setSeriesCheck()->setChecked(true);
      d->bulkSeriesEdit()->setText(QStringLiteral("Everything"));
      d->accept();
    });
    QVERIFY(w.editMetadata({f.ids[0], f.ids[1], f.ids[2]}));
    QCOMPARE(groupNames(SidebarTree::SeriesHeader), (QStringList{"Everything  (3)"}));
    // Cancel changes nothing.
    closeDialogSoon([](MetadataDialog* d) { d->reject(); });
    QVERIFY(!w.editMetadata({f.ids[0]}));
  }

  void listViewInlineEditAndSelectionStaysUsable() {
    EditFx f = makeEditFx();
    LibraryWidget w(f.lib.get());
    w.resize(1000, 600);
    w.show();
    w.setViewMode(LibraryWidget::ViewMode::List);
    // F2 (a shortcut, not the EditKeyPressed trigger, which is Return on macOS) edits the current title cell.
    QCOMPARE(w.tableView()->editTriggers(), QAbstractItemView::SelectedClicked);
    w.tableView()->setCurrentIndex(w.model()->index(0, BookListModel::TitleColumn));
    w.activateWindow();
    w.tableView()->setFocus();
    QVERIFY(QTest::qWaitForWindowActive(&w));
    QTest::keyClick(w.tableView(), Qt::Key_F2);
    QVERIFY(w.tableView()->indexWidget(w.tableView()->currentIndex()) != nullptr);
    QTest::keyClick(w.tableView()->indexWidget(w.tableView()->currentIndex()), Qt::Key_Escape);
    QVERIFY(w.editCell(f.ids[2], BookListModel::TitleColumn));
    auto* editor = qobject_cast<QLineEdit*>(w.tableView()->indexWidget(w.tableView()->currentIndex()));
    QVERIFY(editor);
    QCOMPARE(editor->text(), QStringLiteral("Foxtrot Night"));
    editor->setText(QStringLiteral("Foxtrot Inline"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(f.lib->book(f.ids[2])->title, QStringLiteral("Foxtrot Inline"));
    QVERIFY(f.lib->book(f.ids[2])->edited);
    // The view reloads afterwards (sorted by title: Delta, Echo, Foxtrot).
    QTRY_COMPARE(w.model()->data(w.model()->index(2, BookListModel::TitleColumn), Qt::DisplayRole).toString(),
                 QStringLiteral("Foxtrot Inline"));
    QTest::qWait(30);  // the view reloads once the editor has closed
    // Series cell too.
    QVERIFY(w.editCell(f.ids[2], BookListModel::SeriesColumn));
    editor = qobject_cast<QLineEdit*>(w.tableView()->indexWidget(w.tableView()->currentIndex()));
    QVERIFY(editor);
    editor->setText(QStringLiteral("Inline Series"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(f.lib->book(f.ids[2])->series, QStringLiteral("Inline Series"));
    // Columns that are not editable do not open an editor.
    QTest::ignoreMessage(QtWarningMsg, "edit: editing failed");
    QVERIFY(!w.editCell(f.ids[2], BookListModel::ProgressColumn));
    // Sorting by the Series header works.
    w.setSort(SortField::Series, Qt::AscendingOrder);
    QCOMPARE(w.tableView()->horizontalHeader()->sortIndicatorSection(), int(BookListModel::SeriesColumn));
  }

};

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? QByteArray("offscreen") : qgetenv("QT_QPA_PLATFORM"));
  QApplication app(argc, argv);
  TstGuiLibrary t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_gui_library.moc"
