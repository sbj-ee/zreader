#include "EpubFixture.hpp"
#include "Library.hpp"
#include "WatchScanner.hpp"

#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

namespace {

QString sha256File(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return {};
  }
  QCryptographicHash h(QCryptographicHash::Sha256);
  h.addData(&f);
  return QString::fromLatin1(h.result().toHex());
}

// path -> "size:mtime:hash" for every entry under a directory (files and dirs).
QMap<QString, QString> snapshot(const QString& dir) {
  QMap<QString, QString> m;
  QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    const QString p = it.next();
    const QFileInfo fi(p);
    m[p] = fi.isDir() ? QStringLiteral("dir")
                      : QStringLiteral("%1:%2:%3").arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch()).arg(sha256File(p));
  }
  return m;
}

void setMtime(const QString& path, const QDateTime& when) {
  QFile f(path);
  QVERIFY(f.open(QIODevice::ReadWrite));
  QVERIFY(f.setFileTime(when, QFileDevice::FileModificationTime));
}

}  // namespace

class TstWatch : public QObject {
  Q_OBJECT

  QTemporaryDir root_;
  int seq_ = 0;
  qint64 clock_ = 0;  // ms; advanced by tests
  const QDateTime old_ = QDateTime::fromSecsSinceEpoch(1'600'000'000);

  QString newDir(const QString& name) {
    const QString p = root_.filePath(QStringLiteral("%1-%2").arg(name).arg(++seq_));
    QDir().mkpath(p);
    return p;
  }

  struct Env {
    QString libDir;
    QString watch;  // the "NAS" folder
    std::unique_ptr<Library> lib;
    qint64 folderId = 0;
  };

  Env make(bool recursive = true, bool requireMount = false) {
    Env e;
    e.libDir = newDir(QStringLiteral("lib"));
    e.watch = newDir(QStringLiteral("nas"));
    Library::Options o{e.libDir + QStringLiteral("/library.db"), e.libDir + QStringLiteral("/books")};
    e.lib = std::make_unique<Library>(o);
    clock_ = QDateTime::currentMSecsSinceEpoch();
    e.lib->setClock([this] { return clock_; });
    QString err;
    if (!e.lib->open(&err)) {
      qFatal("open: %s", qPrintable(err));
    }
    e.folderId = e.lib->addWatchFolder(e.watch, recursive, requireMount);
    return e;
  }

  // An epub with unique text (so a different hash), backdated so it counts as "settled".
  QString put(const QString& dir, const QString& name, const QString& title, bool backdate = true) {
    QDir().mkpath(dir);
    const QString p = writeSimpleEpub(dir, name, title, QStringLiteral("Auth Or"),
                                      {QStringLiteral("Unique body for %1 / %2").arg(title, name)});
    if (backdate) {
      setMtime(p, old_);
    }
    return p;
  }

  WatchScanner::Options noAge() {
    WatchScanner::Options o;
    o.minAgeSecs = 0;
    return o;
  }

 private slots:
  void initTestCase() { QVERIFY(root_.isValid()); }

  void emptyFolderUpdatesLastScan() {
    Env e = make();
    WatchScanner s(e.lib.get(), noAge());
    QCOMPARE(e.lib->watchFolder(e.folderId)->lastScan, qint64(0));
    const ScanReport r = s.scanAll();
    QCOMPARE(r.foldersScanned, 1);
    QCOMPARE(r.filesSeen, 0);
    QCOMPARE(r.imported, 0);
    QVERIFY(e.lib->watchFolder(e.folderId)->lastScan > 0);
  }

  void importsNewEpubsAndIgnoresOtherFiles() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    put(e.watch, QStringLiteral("b.EPUB"), QStringLiteral("Bravo"));  // case-insensitive extension
    QFile txt(e.watch + QStringLiteral("/readme.txt"));
    QVERIFY(txt.open(QIODevice::WriteOnly));
    txt.write("not a book");
    txt.close();
    put(e.watch, QStringLiteral(".hidden.epub"), QStringLiteral("Hidden"));
    put(e.watch + QStringLiteral("/.cache"), QStringLiteral("c.epub"), QStringLiteral("InHiddenDir"));
    put(e.watch + QStringLiteral("/sub/deeper"), QStringLiteral("d.epub"), QStringLiteral("Delta"));

    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r = s.scanAll();
    QCOMPARE(r.filesSeen, 3);  // a, b, sub/deeper/d
    QCOMPARE(r.imported, 3);
    QCOMPARE(r.failed, 0);
    QCOMPARE(r.newBookIds.size(), 3);
    QCOMPARE(e.lib->bookCount(), 3);
    for (const qint64 id : r.newBookIds) {
      QCOMPARE(e.lib->book(id)->sourceId.value_or(-1), e.folderId);
    }
    QCOMPARE(e.lib->listBooks({}).size(), 3);
  }

  void nonRecursiveFolderSkipsSubfolders() {
    Env e = make(/*recursive=*/false);
    put(e.watch, QStringLiteral("top.epub"), QStringLiteral("Top"));
    put(e.watch + QStringLiteral("/sub"), QStringLiteral("low.epub"), QStringLiteral("Low"));
    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r = s.scanAll();
    QCOMPARE(r.filesSeen, 1);
    QCOMPARE(r.imported, 1);
  }

  void unchangedFilesAreNotReadAgain() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    put(e.watch, QStringLiteral("b.epub"), QStringLiteral("Bravo"));
    WatchScanner s(e.lib.get(), noAge());
    QCOMPARE(s.scanAll().imported, 2);
    const ScanReport again = s.scanAll();
    QCOMPARE(again.filesSeen, 2);
    QCOMPARE(again.unchanged, 2);
    QCOMPARE(again.imported, 0);
    QCOMPARE(again.duplicates, 0);
    QCOMPARE(e.lib->bookCount(), 2);
    const auto rec = e.lib->watchFile(e.folderId, QFileInfo(e.watch + QStringLiteral("/a.epub")).absoluteFilePath());
    QVERIFY(rec);
    QCOMPARE(rec->status, QStringLiteral("imported"));
    QVERIFY(rec->bookId.has_value());
  }

  void changedFileIsImportedAgain() {
    Env e = make();
    const QString p = put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    WatchScanner s(e.lib.get(), noAge());
    QCOMPARE(s.scanAll().imported, 1);
    // Replace with different content (new size/mtime/hash): imported as another book.
    QFile::remove(p);
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha, second edition with a longer title"));
    const ScanReport r = s.scanAll();
    QCOMPARE(r.imported, 1);
    QCOMPARE(e.lib->bookCount(), 2);
  }

  void duplicateContentIsRecordedNotReimported() {
    Env e = make();
    const QString a = put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    QVERIFY(QFile::copy(a, e.watch + QStringLiteral("/copy-of-a.epub")));
    setMtime(e.watch + QStringLiteral("/copy-of-a.epub"), old_);
    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r = s.scanAll();
    QCOMPARE(r.imported, 1);
    QCOMPARE(r.duplicates, 1);
    QCOMPARE(e.lib->bookCount(), 1);
    const ScanReport again = s.scanAll();
    QCOMPARE(again.unchanged, 2);
  }

  void failedFilesAreNotRetriedUntilTheyChange() {
    Env e = make();
    const QString bad = e.watch + QStringLiteral("/broken.epub");
    {
      QFile f(bad);
      QVERIFY(f.open(QIODevice::WriteOnly));
      f.write("not a zip");
    }
    setMtime(bad, old_);
    WatchScanner s(e.lib.get(), noAge());
    ScanReport r = s.scanAll();
    QCOMPARE(r.failed, 1);
    QCOMPARE(r.errors.size(), 1);
    QVERIFY(r.errors[0].contains(QStringLiteral("broken.epub")));
    QCOMPARE(e.lib->watchFile(e.folderId, QFileInfo(bad).absoluteFilePath())->status, QStringLiteral("failed"));
    r = s.scanAll();
    QCOMPARE(r.failed, 0);
    QCOMPARE(r.unchanged, 1);
    // The file is replaced by a real ePub: retried because mtime/size changed.
    QFile::remove(bad);
    const QString good = put(e.watch, QStringLiteral("broken.epub"), QStringLiteral("Fixed"));
    Q_UNUSED(good);
    r = s.scanAll();
    QCOMPARE(r.imported, 1);
    QCOMPARE(r.failed, 0);
    QCOMPARE(e.lib->watchFile(e.folderId, QFileInfo(bad).absoluteFilePath())->status, QStringLiteral("imported"));
  }

  void removedBookIsNotResurrectedByTheNextScan() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r = s.scanAll();
    QVERIFY(e.lib->removeBook(r.newBookIds.first()));
    QCOMPARE(s.scanAll().imported, 0);
    QCOMPARE(e.lib->bookCount(), 0);
  }

  void requireMountSkipsUnavailableFolder() {
    Env e = make(true, /*requireMount=*/true);
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    bool mounted = false;
    WatchScanner::Options o = noAge();
    o.mountCheck = [&](const QString& p) {
      Q_UNUSED(p);
      return mounted;
    };
    WatchScanner s(e.lib.get(), o);
    ScanReport r = s.scanAll();
    QCOMPARE(r.foldersSkipped, 1);
    QCOMPARE(r.foldersScanned, 0);
    QCOMPARE(r.imported, 0);
    QCOMPARE(r.skippedFolders.size(), 1);
    QVERIFY(r.skippedFolders[0].contains(QStringLiteral("not mounted")));
    QCOMPARE(e.lib->watchFolder(e.folderId)->lastScan, qint64(0));  // not marked as scanned
    QCOMPARE(e.lib->bookCount(), 0);
    mounted = true;
    r = s.scanAll();
    QCOMPARE(r.foldersScanned, 1);
    QCOMPARE(r.imported, 1);
  }

  void folderWithoutRequireMountIgnoresMountCheck() {
    Env e = make(true, /*requireMount=*/false);
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    WatchScanner::Options o = noAge();
    o.mountCheck = [](const QString&) { return false; };
    WatchScanner s(e.lib.get(), o);
    QCOMPARE(s.scanAll().imported, 1);
  }

  void disabledAndMissingFolders() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    const qint64 gone = e.lib->addWatchFolder(root_.filePath(QStringLiteral("does-not-exist")));
    QVERIFY(e.lib->setWatchFolderEnabled(e.folderId, false));
    WatchScanner s(e.lib.get(), noAge());
    ScanReport r = s.scanAll();
    QCOMPARE(r.foldersScanned, 0);   // disabled: not touched
    QCOMPARE(r.foldersSkipped, 1);   // missing: reported
    QVERIFY(r.skippedFolders[0].contains(QStringLiteral("not found")));
    QCOMPARE(e.lib->bookCount(), 0);
    QVERIFY(e.lib->setWatchFolderEnabled(e.folderId, true));
    QVERIFY(e.lib->removeWatchFolder(gone));
    r = s.scanAll();
    QCOMPARE(r.imported, 1);
    QCOMPARE(r.foldersSkipped, 0);
  }

  void multipleFoldersAreAggregated() {
    Env e = make();
    const QString second = newDir(QStringLiteral("nas2"));
    e.lib->addWatchFolder(second);
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    put(second, QStringLiteral("b.epub"), QStringLiteral("Bravo"));
    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r = s.scanAll();
    QCOMPARE(r.foldersScanned, 2);
    QCOMPARE(r.imported, 2);
  }

  void recentlyModifiedFilesAreDeferred() {
    Env e = make();
    put(e.watch, QStringLiteral("fresh.epub"), QStringLiteral("Fresh"), /*backdate=*/false);
    clock_ = QDateTime::currentMSecsSinceEpoch();
    WatchScanner::Options o;
    o.minAgeSecs = 3600;
    WatchScanner patient(e.lib.get(), o);
    ScanReport r = patient.scanAll();
    QCOMPARE(r.filesSeen, 1);
    QCOMPARE(r.deferred, 1);
    QCOMPARE(r.imported, 0);
    QVERIFY(!e.lib->watchFile(e.folderId, QFileInfo(e.watch + QStringLiteral("/fresh.epub")).absoluteFilePath()));
    // An hour (and a bit) later it is settled.
    clock_ += 3601LL * 1000;
    r = patient.scanAll();
    QCOMPARE(r.deferred, 0);
    QCOMPARE(r.imported, 1);
  }

  void neverWritesToTheWatchedFolder() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    put(e.watch + QStringLiteral("/sub"), QStringLiteral("b.epub"), QStringLiteral("Bravo"));
    {
      QFile bad(e.watch + QStringLiteral("/bad.epub"));
      QVERIFY(bad.open(QIODevice::WriteOnly));
      bad.write("junk");
    }
    // Make the whole tree read-only to prove the scanner does not need to write.
    QDirIterator it(e.watch, QDir::AllEntries | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    QStringList dirs{e.watch};
    while (it.hasNext()) {
      const QString p = it.next();
      if (QFileInfo(p).isDir()) {
        dirs << p;
      } else {
        QFile::setPermissions(p, QFileDevice::ReadOwner);
      }
    }
    for (const QString& d : std::as_const(dirs)) {
      QFile::setPermissions(d, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    }
    const auto before = snapshot(e.watch);
    WatchScanner s(e.lib.get(), noAge());
    const ScanReport r1 = s.scanAll();
    const ScanReport r2 = s.scanAll();
    const auto after = snapshot(e.watch);
    for (const QString& d : std::as_const(dirs)) {
      QFile::setPermissions(d, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    QCOMPARE(r1.imported, 2);
    QCOMPARE(r1.failed, 1);
    QCOMPARE(r2.unchanged, 3);
    QCOMPARE(after, before);  // same entries, sizes, mtimes and content hashes
  }

  void periodicScanEmitsSignals() {
    Env e = make();
    put(e.watch, QStringLiteral("a.epub"), QStringLiteral("Alpha"));
    WatchScanner s(e.lib.get(), noAge());
    QSignalSpy finished(&s, &WatchScanner::scanFinished);
    QSignalSpy imported(&s, &WatchScanner::bookImported);
    QVERIFY(!s.isActive());
    s.start(20);
    QVERIFY(s.isActive());
    QVERIFY(finished.wait(3000));
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 2, 3000);
    s.stop();
    QVERIFY(!s.isActive());
    QCOMPARE(imported.count(), 1);  // only the first scan imported anything
    const auto first = finished.at(0).at(0).value<ScanReport>();
    QCOMPARE(first.imported, 1);
    QCOMPARE(e.lib->bookCount(), 1);
  }

  void isMountedHeuristics() {
    QVERIFY(!WatchScanner::isMounted(root_.filePath(QStringLiteral("nope"))));
    QVERIFY(!WatchScanner::isMounted(QStringLiteral("/")));  // the root filesystem is never "a mount" here
    const QString file = root_.filePath(QStringLiteral("afile"));
    QFile f(file);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    QVERIFY(!WatchScanner::isMounted(file));
    if (QFileInfo(QStringLiteral("/dev/shm")).isDir()) {
      QVERIFY(WatchScanner::isMounted(QStringLiteral("/dev/shm")));  // tmpfs mount
    }
  }
};

Q_DECLARE_METATYPE(zreader::ScanReport)

int main(int argc, char** argv) {
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QGuiApplication app(argc, argv);
  qRegisterMetaType<zreader::ScanReport>();
  TstWatch t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_watch.moc"
