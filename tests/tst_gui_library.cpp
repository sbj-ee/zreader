#include "BookListModel.hpp"
#include "EpubFixture.hpp"
#include "LibraryService.hpp"
#include "LibraryWidget.hpp"
#include "WatchFoldersDialog.hpp"

#include <QApplication>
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
};

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? QByteArray("offscreen") : qgetenv("QT_QPA_PLATFORM"));
  QApplication app(argc, argv);
  TstGuiLibrary t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_gui_library.moc"
