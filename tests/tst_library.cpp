#include "CoverImage.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "Library.hpp"
#include "Schema.hpp"

#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QSqlDatabase>
#include <QSqlQuery>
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

QStringList titles(const QList<BookRecord>& books) {
  QStringList t;
  for (const auto& b : books) {
    t << b.title;
  }
  return t;
}

ListOptions searchOpt(const QString& q) {
  ListOptions o;
  o.search = q;
  return o;
}
ListOptions collOpt(qint64 id) {
  ListOptions o;
  o.collectionId = id;
  return o;
}
ListOptions visibleOpt() {
  ListOptions o;
  o.includeMissing = false;
  return o;
}

QStringList managedFiles(const QString& booksDir) {
  QStringList names;
  QDirIterator it(booksDir, QDir::Files | QDir::Hidden);
  while (it.hasNext()) {
    it.next();
    names << it.fileName();
  }
  names.sort();
  return names;
}

}  // namespace

class TstLibrary : public QObject {
  Q_OBJECT

  QTemporaryDir root_;
  int seq_ = 0;
  qint64 clock_ = 1'000'000;

  QString newDir(const QString& name) {
    const QString p = root_.filePath(QStringLiteral("%1-%2").arg(name).arg(++seq_));
    QDir().mkpath(p);
    return p;
  }

  struct Env {
    QString dir;       // root of this library's data
    QString srcDir;    // where fixture epubs are written
    std::unique_ptr<Library> lib;
  };

  Env makeLibrary() {
    Env e;
    e.dir = newDir(QStringLiteral("lib"));
    e.srcDir = newDir(QStringLiteral("src"));
    Library::Options o;
    o.dbPath = e.dir + QStringLiteral("/library.db");
    o.booksDir = e.dir + QStringLiteral("/books");
    e.lib = std::make_unique<Library>(o);
    e.lib->setClock([this] { return clock_ += 1000; });
    QString err;
    if (!e.lib->open(&err)) {
      qFatal("cannot open library: %s", qPrintable(err));
    }
    return e;
  }

  qint64 addSimple(Env& e, const QString& title, const QString& author,
                   const QStringList& paras = {QStringLiteral("Some body text.")},
                   const QString& fileName = QString()) {
    const QString fn = fileName.isEmpty() ? QStringLiteral("book-%1.epub").arg(++seq_) : fileName;
    const QString path = writeSimpleEpub(e.srcDir, fn, title, author, paras);
    const ImportResult r = e.lib->importBook(path);
    if (!r.ok()) {
      qWarning() << "import failed:" << r.error;
    }
    return r.ok() ? r.bookId : -1;
  }

 private slots:
  void initTestCase() { QVERIFY(root_.isValid()); }

  // ---------- open / schema ----------
  void openCreatesFoldersAndSchema() {
    Env e = makeLibrary();
    QVERIFY(e.lib->isOpen());
    QVERIFY(QFileInfo(e.dir + QStringLiteral("/library.db")).isFile());
    QVERIFY(QFileInfo(e.dir + QStringLiteral("/books")).isDir());
    QCOMPARE(e.lib->schemaVersion(), latestSchemaVersion());
    QCOMPARE(e.lib->bookCount(), 0);
  }

  void defaultPathsHonourDataDirEnv() {
    qputenv("ZREADER_DATA_DIR", "/tmp/zr-env-test/");
    QCOMPARE(Library::defaultDataDir(), QStringLiteral("/tmp/zr-env-test"));
    QCOMPARE(Library::defaultDbPath(), QStringLiteral("/tmp/zr-env-test/library.db"));
    QCOMPARE(Library::defaultBooksDir(), QStringLiteral("/tmp/zr-env-test/books"));
    qunsetenv("ZREADER_DATA_DIR");
    QVERIFY(Library::defaultBooksDir().endsWith(QStringLiteral("/zreader/books")));
  }

  void openRefusesNewerDatabase() {
    const QString dir = newDir(QStringLiteral("newer"));
    {
      Library::Options o{dir + QStringLiteral("/library.db"), dir + QStringLiteral("/books")};
      Library lib(o);
      QVERIFY(lib.open());
    }
    {
      const QString cn = QStringLiteral("tst-bump");
      {
        QSqlDatabase d = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), cn);
        d.setDatabaseName(dir + QStringLiteral("/library.db"));
        QVERIFY(d.open());
        QSqlQuery q(d);
        QVERIFY(q.exec(QStringLiteral("UPDATE schema_version SET version = 999")));
        d.close();
      }
      QSqlDatabase::removeDatabase(cn);
    }
    Library::Options o{dir + QStringLiteral("/library.db"), dir + QStringLiteral("/books")};
    Library lib(o);
    QString err;
    QVERIFY(!lib.open(&err));
    QVERIFY(err.contains(QStringLiteral("newer")));
  }

  // ---------- helpers ----------
  void sortKeys() {
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("The Great Gatsby")), QStringLiteral("great gatsby"));
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("A Tale of Two Cities")), QStringLiteral("tale of two cities"));
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("An Introduction")), QStringLiteral("introduction"));
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("The")), QStringLiteral("the"));
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("\u201CQuoted\u201D Title")), QStringLiteral("quoted\u201D title"));
    QCOMPARE(Library::sortKeyForTitle(QStringLiteral("\u00C9clair")), QStringLiteral("eclair"));
    QCOMPARE(Library::sortKeyForAuthor(QStringLiteral("Ada Lovelace")), QStringLiteral("lovelace ada"));
    QCOMPARE(Library::sortKeyForAuthor(QStringLiteral("Grace Brewster Hopper")), QStringLiteral("hopper grace brewster"));
    QCOMPARE(Library::sortKeyForAuthor(QStringLiteral("Hopper, Grace")), QStringLiteral("hopper, grace"));
    QCOMPARE(Library::sortKeyForAuthor(QStringLiteral("Plato")), QStringLiteral("plato"));
    QCOMPARE(Library::sortKeyForAuthor(QString()), QString());
  }
  void titleFromFileName() {
    QCOMPARE(Library::titleFromFileName(QStringLiteral("/nas/scanned_manual__v2.epub")), QStringLiteral("scanned manual v2"));
    QCOMPARE(Library::titleFromFileName(QStringLiteral("My.Book.Name.epub")), QStringLiteral("My.Book.Name"));
    QCOMPARE(Library::titleFromFileName(QStringLiteral("/x/.epub")), QStringLiteral("Untitled"));
  }
  void ftsQueryBuilding() {
    QCOMPARE(Library::ftsQueryFromText(QStringLiteral("hello world")), QStringLiteral("\"hello\"* \"world\"*"));
    QCOMPARE(Library::ftsQueryFromText(QStringLiteral("  a\"b* (c) -d ")), QStringLiteral("\"a\"* \"b\"* \"c\"* \"d\"*"));
    QCOMPARE(Library::ftsQueryFromText(QStringLiteral("!!! ???")), QString());
    QCOMPARE(Library::ftsQueryFromText(QString()), QString());
    QCOMPARE(Library::ftsQueryFromText(QStringLiteral("caf\u00E9 \u4E2D\u6587")), QStringLiteral("\"caf\u00E9\"* \"\u4E2D\u6587\"*"));
  }

  // ---------- import ----------
  void importCopiesAndFillsMetadata() {
    Env e = makeLibrary();
    const QString src = writeEpub3Full(e.srcDir);
    const QString srcHash = sha256File(src);
    const QDateTime srcMtime = QFileInfo(src).lastModified();
    const ImportResult r = e.lib->importBook(src);
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.status, ImportResult::Status::Imported);
    const auto b = e.lib->book(r.bookId);
    QVERIFY(b);
    QCOMPARE(b->title, QStringLiteral("The Test Book: A Tale of Caf\u00E9s"));
    QCOMPARE(b->sortTitle, QStringLiteral("test book: a tale of cafes"));
    QCOMPARE(b->author, QStringLiteral("Ada Lovelace, Charles Babbage"));
    QCOMPARE(b->sortAuthor, QStringLiteral("lovelace ada"));
    QCOMPARE(b->language, QStringLiteral("en-GB"));
    QCOMPARE(b->publisher, QStringLiteral("Analytical Press"));
    QCOMPARE(b->description, QStringLiteral("Notes & sketches"));
    QCOMPARE(b->identifier, QStringLiteral("urn:uuid:11111111-2222-3333-4444-555555555555"));
    QCOMPARE(b->contentHash, srcHash);
    QCOMPARE(b->size, QFileInfo(src).size());
    QVERIFY(!b->uuid.isEmpty());
    QVERIFY(!b->coverGenerated);
    QVERIFY(!b->sourceId);
    QVERIFY(!b->lastOpenedAt);
    QVERIFY(!b->missing);
    QVERIFY(b->addedAt > 0);
    // The managed copy lives in the books dir and is byte-identical.
    QVERIFY(b->filePath.startsWith(e.dir + QStringLiteral("/books/")));
    QVERIFY(b->filePath.endsWith(QStringLiteral(".epub")));
    QCOMPARE(sha256File(b->filePath), srcHash);
    QCOMPARE(managedFiles(e.dir + QStringLiteral("/books")).size(), 1);  // no .part leftovers
    // The source was not touched.
    QCOMPARE(sha256File(src), srcHash);
    QCOMPARE(QFileInfo(src).lastModified(), srcMtime);
    // The stored cover is the book's own (60x90 PNG scaled/kept).
    const QImage cover = QImage::fromData(e.lib->cover(r.bookId));
    QCOMPARE(cover.size(), QSize(60, 90));
  }

  void importPdf2EpubStyleUsesFilenameAndGeneratedCover() {
    Env e = makeLibrary();
    const ImportResult r = e.lib->importBook(writePdf2EpubStyle(e.srcDir, QStringLiteral("scanned_manual_v2.epub")));
    QVERIFY2(r.ok(), qPrintable(r.error));
    const auto b = e.lib->book(r.bookId);
    QVERIFY(b);
    QCOMPARE(b->title, QStringLiteral("scanned manual v2"));  // filename fallback
    QCOMPARE(b->author, QString());
    QCOMPARE(b->sortAuthor, QString());
    QCOMPARE(b->language, QStringLiteral("en"));
    QVERIFY(b->coverGenerated);
    const QImage cover = QImage::fromData(e.lib->cover(r.bookId));
    QCOMPARE(cover.size(), QSize(kCoverMaxWidth, kCoverMaxHeight));
    // ...and it is searchable by that fallback title and indexed for in-book search.
    QCOMPARE(e.lib->listBooks(searchOpt(QStringLiteral("manual"))).size(), 1);
    QVERIFY(!e.lib->searchInBook(r.bookId, QStringLiteral("ragged")).isEmpty());
  }

  void importEpub2() {
    Env e = makeLibrary();
    const ImportResult r = e.lib->importBook(writeEpub2Ncx(e.srcDir));
    QVERIFY2(r.ok(), qPrintable(r.error));
    const auto b = e.lib->book(r.bookId);
    QCOMPARE(b->title, QStringLiteral("Old Style Book"));
    QCOMPARE(b->sortAuthor, QStringLiteral("hopper grace"));
    QVERIFY(!b->coverGenerated);
  }

  void importDedupesByContentHash() {
    Env e = makeLibrary();
    const QString a = writeEpub3Full(e.srcDir, QStringLiteral("a.epub"));
    const ImportResult first = e.lib->importBook(a);
    QVERIFY(first.ok());
    // Same file again, and a byte-identical copy under another name.
    const ImportResult again = e.lib->importBook(a);
    QCOMPARE(again.status, ImportResult::Status::Duplicate);
    QCOMPARE(again.bookId, first.bookId);
    const QString b = e.srcDir + QStringLiteral("/renamed copy.epub");
    QVERIFY(QFile::copy(a, b));
    const ImportResult copy = e.lib->importBook(b);
    QCOMPARE(copy.status, ImportResult::Status::Duplicate);
    QCOMPARE(copy.bookId, first.bookId);
    QCOMPARE(e.lib->bookCount(), 1);
    QCOMPARE(managedFiles(e.dir + QStringLiteral("/books")).size(), 1);  // temp copies cleaned up
  }

  // The progress callback reports "Importing <file>" and then "Indexing <title>" as separate phases, in order,
  // and not at all for a duplicate (nothing is indexed) or a bad file.
  void importReportsImportingThenIndexing() {
    Env e = makeLibrary();
    const QString a = writeSimpleEpub(e.srcDir, QStringLiteral("phase.epub"), QStringLiteral("Phase Title"), QStringLiteral("Au"),
                                      {QStringLiteral("Some body text.")});
    QList<QPair<Library::ImportPhase, QString>> seen;
    e.lib->setImportProgress([&](Library::ImportPhase p, const QString& t) { seen.append({p, t}); });
    QVERIFY(e.lib->importBook(a).ok());
    QCOMPARE(seen.size(), 2);
    QCOMPARE(seen.at(0).first, Library::ImportPhase::Importing);
    QCOMPARE(seen.at(0).second, QStringLiteral("phase.epub"));
    QCOMPARE(seen.at(1).first, Library::ImportPhase::Indexing);
    QCOMPARE(seen.at(1).second, QStringLiteral("Phase Title"));
    seen.clear();
    QCOMPARE(e.lib->importBook(a).status, ImportResult::Status::Duplicate);
    for (const auto& p : seen) {
      QVERIFY2(p.first != Library::ImportPhase::Indexing, "a duplicate is not indexed");
    }
  }

  void importRejectsBadFiles() {
    Env e = makeLibrary();
    const QString txt = e.srcDir + QStringLiteral("/notes.epub");
    QFile f(txt);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("plain text pretending to be an ePub");
    f.close();
    ImportResult r = e.lib->importBook(txt);
    QCOMPARE(r.status, ImportResult::Status::Failed);
    QVERIFY(!r.error.isEmpty());

    ZipBuilder z;
    z.add(QStringLiteral("a.txt"), "x");
    const QString zp = e.srcDir + QStringLiteral("/plainzip.epub");
    QVERIFY(z.write(zp));
    QCOMPARE(e.lib->importBook(zp).status, ImportResult::Status::Failed);

    QCOMPARE(e.lib->importBook(e.srcDir + QStringLiteral("/missing.epub")).status, ImportResult::Status::Failed);
    QFile empty(e.srcDir + QStringLiteral("/empty.epub"));
    QVERIFY(empty.open(QIODevice::WriteOnly));
    empty.close();
    QCOMPARE(e.lib->importBook(empty.fileName()).status, ImportResult::Status::Failed);
    QCOMPARE(e.lib->importBook(e.srcDir).status, ImportResult::Status::Failed);  // a directory

    QCOMPARE(e.lib->bookCount(), 0);
    QVERIFY(managedFiles(e.dir + QStringLiteral("/books")).isEmpty());
  }

  void importFromReadOnlySource() {
    Env e = makeLibrary();
    const QString src = writeEpub3Full(e.srcDir, QStringLiteral("ro.epub"));
    QVERIFY(QFile::setPermissions(src, QFileDevice::ReadOwner));
    QVERIFY(QFile::setPermissions(e.srcDir, QFileDevice::ReadOwner | QFileDevice::ExeOwner));  // dir not writable
    const ImportResult r = e.lib->importBook(src);
    QFile::setPermissions(e.srcDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QVERIFY2(r.ok(), qPrintable(r.error));
  }

  void importRecordsSourceFolderId() {
    Env e = makeLibrary();
    const qint64 wf = e.lib->addWatchFolder(e.srcDir);
    QVERIFY(wf > 0);
    const ImportResult r = e.lib->importBook(writeEpub3Full(e.srcDir), wf);
    QVERIFY(r.ok());
    QCOMPARE(e.lib->book(r.bookId)->sourceId.value_or(-1), wf);
    // Removing the folder keeps the book but forgets where it came from.
    QVERIFY(e.lib->removeWatchFolder(wf));
    QVERIFY(e.lib->book(r.bookId));
    QVERIFY(!e.lib->book(r.bookId)->sourceId);
  }

  // ---------- listing / sorting ----------
  void sortByTitleIgnoresCaseAccentsAndArticles() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("The Zebra Book"), QStringLiteral("Zed Zeta"));
    addSimple(e, QStringLiteral("apple pie"), QStringLiteral("Amy Adams"));
    addSimple(e, QStringLiteral("Mango"), QStringLiteral("Mo Mills"));
    addSimple(e, QStringLiteral("\u00C9clair"), QStringLiteral("Bea Bell"));
    QCOMPARE(titles(e.lib->listBooks({})),
             (QStringList{QStringLiteral("apple pie"), QStringLiteral("\u00C9clair"), QStringLiteral("Mango"),
                          QStringLiteral("The Zebra Book")}));
    ListOptions desc;
    desc.order = Qt::DescendingOrder;
    QCOMPARE(titles(e.lib->listBooks(desc)).first(), QStringLiteral("The Zebra Book"));
    QCOMPARE(titles(e.lib->listBooks(desc)).last(), QStringLiteral("apple pie"));
  }

  void sortByAuthorPutsUnknownLast() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("T1"), QStringLiteral("Zed Zeta"));
    addSimple(e, QStringLiteral("T2"), QString());
    addSimple(e, QStringLiteral("T3"), QStringLiteral("Amy Adams"));
    addSimple(e, QStringLiteral("T4"), QStringLiteral("Bo Baker"));
    ListOptions o;
    o.sort = SortField::Author;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("T3"), QStringLiteral("T4"), QStringLiteral("T1"), QStringLiteral("T2")}));
    o.order = Qt::DescendingOrder;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("T1"), QStringLiteral("T4"), QStringLiteral("T3"), QStringLiteral("T2")}));
  }

  void sortByDateAdded() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("First"), QString());
    addSimple(e, QStringLiteral("Second"), QString());
    addSimple(e, QStringLiteral("Third"), QString());
    ListOptions o;
    o.sort = SortField::DateAdded;
    o.order = Qt::DescendingOrder;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("Third"), QStringLiteral("Second"), QStringLiteral("First")}));
    o.order = Qt::AscendingOrder;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("First"), QStringLiteral("Second"), QStringLiteral("Third")}));
  }

  void sortByLastOpenedAndPaging() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("A"), QString());
    const qint64 b = addSimple(e, QStringLiteral("B"), QString());
    addSimple(e, QStringLiteral("C"), QString());
    QVERIFY(e.lib->markOpened(a));
    QVERIFY(e.lib->markOpened(b));  // B opened after A; C never
    ListOptions o;
    o.sort = SortField::LastOpened;
    o.order = Qt::DescendingOrder;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("C")}));
    o.limit = 2;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("B"), QStringLiteral("A")}));
    o.offset = 2;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("C")}));
    QVERIFY(e.lib->book(a)->lastOpenedAt.has_value());
  }

  // ---------- library search ----------
  void searchTitleAndAuthorWithPrefixAndAccents() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("Mango Chutney"), QStringLiteral("Priya Patel"));
    addSimple(e, QStringLiteral("\u00C9clair Atelier"), QStringLiteral("Jean Dupont"));
    addSimple(e, QStringLiteral("Quantum Fields"), QStringLiteral("Mangold Weber"));
    auto find = [&](const QString& q) { return titles(e.lib->listBooks(searchOpt(q))); };
    QCOMPARE(find(QStringLiteral("chutney")), QStringList{QStringLiteral("Mango Chutney")});
    QCOMPARE(find(QStringLiteral("CHUTNEY")), QStringList{QStringLiteral("Mango Chutney")});
    QCOMPARE(find(QStringLiteral("patel")), QStringList{QStringLiteral("Mango Chutney")});  // author
    QCOMPARE(find(QStringLiteral("mang")), (QStringList{QStringLiteral("Mango Chutney"), QStringLiteral("Quantum Fields")}));  // prefix, title + author
    QCOMPARE(find(QStringLiteral("eclair")), QStringList{QStringLiteral("\u00C9clair Atelier")});  // accent-insensitive
    QCOMPARE(find(QStringLiteral("\u00E9clair")), QStringList{QStringLiteral("\u00C9clair Atelier")});
    QCOMPARE(find(QStringLiteral("mango patel")), QStringList{QStringLiteral("Mango Chutney")});  // AND across columns
    QCOMPARE(find(QStringLiteral("mango weber")), QStringList{QStringLiteral("Quantum Fields")});  // prefix "mango" matches author "Mangold"
    QCOMPARE(find(QStringLiteral("chutney weber")).size(), 0);
    QVERIFY(find(QStringLiteral("zzzz")).isEmpty());
  }

  void searchSurvivesHostileInput() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("Plain Title"), QStringLiteral("Some One"));
    for (const QString& q : {QStringLiteral("\"unbalanced"), QStringLiteral("a OR b AND NOT"), QStringLiteral("title*("),
                            QStringLiteral("col:umn"), QStringLiteral("NEAR(a b)"), QStringLiteral("^title"),
                            QStringLiteral("'; DROP TABLE books; --"), QStringLiteral("!!!")}) {
      e.lib->listBooks(searchOpt(q));  // must not crash or corrupt
    }
    QCOMPARE(e.lib->bookCount(), 1);
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("title*(")))), QStringList{QStringLiteral("Plain Title")});
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("!!!"))).isEmpty());
  }

  void searchCombinesWithSortAndRelevance() {
    Env e = makeLibrary();
    addSimple(e, QStringLiteral("Zulu Garden"), QStringLiteral("Anna Bell"));
    addSimple(e, QStringLiteral("Alpha Garden"), QStringLiteral("Carl Dunn"));
    addSimple(e, QStringLiteral("Garden"), QStringLiteral("Garden Garden"));
    addSimple(e, QStringLiteral("Unrelated"), QStringLiteral("X Y"));
    ListOptions o;
    o.search = QStringLiteral("garden");
    o.sort = SortField::Title;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("Alpha Garden"), QStringLiteral("Garden"), QStringLiteral("Zulu Garden")}));
    o.sort = SortField::Author;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("Zulu Garden"), QStringLiteral("Alpha Garden"), QStringLiteral("Garden")}));
    o.sort = SortField::Relevance;  // the book with "garden" in both fields repeated ranks first
    QCOMPARE(titles(e.lib->listBooks(o)).first(), QStringLiteral("Garden"));
    QCOMPARE(e.lib->listBooks(o).size(), 3);
  }

  // ---------- tags / shelves ----------
  void collectionsLifecycle() {
    Env e = makeLibrary();
    const qint64 b1 = addSimple(e, QStringLiteral("One"), QString());
    const qint64 b2 = addSimple(e, QStringLiteral("Two"), QString());
    const qint64 b3 = addSimple(e, QStringLiteral("Three"), QString());
    const qint64 sci = e.lib->createCollection(QStringLiteral("Science"), CollectionKind::Tag);
    const qint64 fav = e.lib->createCollection(QStringLiteral("Favourites"), CollectionKind::Shelf);
    QVERIFY(sci > 0 && fav > 0);
    QCOMPARE(e.lib->createCollection(QStringLiteral("science"), CollectionKind::Tag), -1);   // duplicate (case-insensitive)
    QVERIFY(e.lib->createCollection(QStringLiteral("Science"), CollectionKind::Shelf) > 0);  // same name, other kind
    QCOMPARE(e.lib->createCollection(QStringLiteral("   "), CollectionKind::Tag), -1);

    QVERIFY(e.lib->addToCollection(b1, sci));
    QVERIFY(e.lib->addToCollection(b2, sci));
    QVERIFY(e.lib->addToCollection(b2, sci));  // idempotent
    QVERIFY(e.lib->addToCollection(b2, fav));
    ListOptions o;
    o.collectionId = sci;
    QCOMPARE(titles(e.lib->listBooks(o)), (QStringList{QStringLiteral("One"), QStringLiteral("Two")}));
    o.collectionId = fav;
    QCOMPARE(titles(e.lib->listBooks(o)), QStringList{QStringLiteral("Two")});
    o.collectionId = sci;
    o.search = QStringLiteral("two");  // collection + search together
    QCOMPARE(titles(e.lib->listBooks(o)), QStringList{QStringLiteral("Two")});

    const auto all = e.lib->collections();
    QCOMPARE(all.size(), 3);
    int sciCount = -1;
    for (const auto& c : all) {
      if (c.id == sci) {
        sciCount = c.bookCount;
        QCOMPARE(c.kind, CollectionKind::Tag);
      }
    }
    QCOMPARE(sciCount, 2);
    QCOMPARE(e.lib->collectionsForBook(b2).size(), 2);
    QCOMPARE(e.lib->collectionsForBook(b3).size(), 0);

    QVERIFY(e.lib->removeFromCollection(b1, sci));
    QCOMPARE(e.lib->listBooks(collOpt(sci)).size(), 1);
    QVERIFY(e.lib->renameCollection(sci, QStringLiteral("Physics")));
    QVERIFY(!e.lib->renameCollection(sci, QStringLiteral("  ")));
    QVERIFY(!e.lib->renameCollection(99999, QStringLiteral("Nope")));
    QVERIFY(e.lib->deleteCollection(sci));
    QVERIFY(!e.lib->deleteCollection(sci));
    QCOMPARE(e.lib->collectionsForBook(b2).size(), 1);  // membership went with the collection
    QCOMPARE(e.lib->bookCount(), 3);                    // books untouched
  }

  // ---------- reading state / continue reading ----------
  void readingStateRoundTrip() {
    Env e = makeLibrary();
    const qint64 id = addSimple(e, QStringLiteral("Readable"), QString());
    QVERIFY(!e.lib->readingState(id));
    ReadingState s;
    s.bookId = id;
    s.spineHref = QStringLiteral("OEBPS/text/ch2.xhtml");
    s.charOffset = 1234;
    s.progress = 0.42;
    QVERIFY(e.lib->saveReadingState(s));
    auto got = e.lib->readingState(id);
    QVERIFY(got);
    QCOMPARE(got->spineHref, s.spineHref);
    QCOMPARE(got->charOffset, qint64(1234));
    QCOMPARE(got->progress, 0.42);
    QVERIFY(!got->finished);
    QVERIFY(got->updatedAt > 0);
    QVERIFY(e.lib->book(id)->lastOpenedAt.has_value());
    const qint64 firstStamp = got->updatedAt;

    s.charOffset = 99;  // update in place
    s.progress = 7.0;   // clamped
    s.finished = true;
    QVERIFY(e.lib->saveReadingState(s));
    got = e.lib->readingState(id);
    QCOMPARE(got->charOffset, qint64(99));
    QCOMPARE(got->progress, 1.0);
    QVERIFY(got->finished);
    QVERIFY(got->updatedAt > firstStamp);
  }

  void continueReadingShelf() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("A"), QString());
    const qint64 b = addSimple(e, QStringLiteral("B"), QString());
    const qint64 c = addSimple(e, QStringLiteral("C"), QString());
    const qint64 d = addSimple(e, QStringLiteral("D never opened"), QString());
    Q_UNUSED(d);
    auto save = [&](qint64 id, bool finished = false) {
      ReadingState s;
      s.bookId = id;
      s.spineHref = QStringLiteral("x.xhtml");
      s.finished = finished;
      QVERIFY(e.lib->saveReadingState(s));
    };
    save(a);
    save(b);
    save(c, /*finished=*/true);
    save(a);  // A most recent
    QCOMPARE(titles(e.lib->continueReading()), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    QCOMPARE(titles(e.lib->continueReading(1)), QStringList{QStringLiteral("A")});
    // A missing file drops off the shelf.
    QVERIFY(QFile::remove(e.lib->book(a)->filePath));
    QCOMPARE(e.lib->refreshMissing(), 1);
    QCOMPARE(titles(e.lib->continueReading()), QStringList{QStringLiteral("B")});
  }

  // ---------- bookmarks ----------
  void bookmarksCrud() {
    Env e = makeLibrary();
    const qint64 id = addSimple(e, QStringLiteral("Marked"), QString());
    Bookmark bm;
    bm.bookId = id;
    bm.spineHref = QStringLiteral("ch1.xhtml");
    bm.charOffset = 500;
    bm.snippet = QStringLiteral("the quick brown fox");
    bm.label = QStringLiteral("Fox");
    const qint64 b1 = e.lib->addBookmark(bm);
    bm.charOffset = 900;
    bm.label.clear();
    const qint64 b2 = e.lib->addBookmark(bm);
    QVERIFY(b1 > 0 && b2 > b1);
    auto list = e.lib->bookmarks(id);
    QCOMPARE(list.size(), 2);
    QCOMPARE(list[0].id, b1);
    QCOMPARE(list[0].charOffset, qint64(500));
    QCOMPARE(list[0].snippet, QStringLiteral("the quick brown fox"));
    QCOMPARE(list[0].label, QStringLiteral("Fox"));
    QVERIFY(list[0].createdAt > 0);
    QVERIFY(e.lib->removeBookmark(b1));
    QVERIFY(!e.lib->removeBookmark(b1));
    QCOMPARE(e.lib->bookmarks(id).size(), 1);
    Bookmark orphan;
    orphan.bookId = 424242;  // foreign key must reject
    orphan.spineHref = QStringLiteral("x");
    QCOMPARE(e.lib->addBookmark(orphan), qint64(-1));
  }

  // ---------- in-book search ----------
  void inBookSearchFindsHitsWithSnippets() {
    Env e = makeLibrary();
    const ImportResult r = e.lib->importBook(writeEpub3Full(e.srcDir));
    QVERIFY(r.ok());
    auto hits = e.lib->searchInBook(r.bookId, QStringLiteral("marmalade"));
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits[0].spineHref, QStringLiteral("OEBPS/text/ch1.xhtml"));
    QCOMPARE(hits[0].spineIndex, 0);
    QCOMPARE(hits[0].bookId, r.bookId);
    QVERIFY2(hits[0].snippet.contains(QString(kHitStart) + QStringLiteral("marmalade") + QString(kHitEnd)),
             qPrintable(hits[0].snippet));

    hits = e.lib->searchInBook(r.bookId, QStringLiteral("zepp"));  // prefix
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits[0].spineHref, QStringLiteral("OEBPS/text/chapter two.xhtml"));
    QCOMPARE(hits[0].spineIndex, 1);

    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("quick fox")).size(), 1);   // AND within a chunk
    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("quick zeppelin")).size(), 0);
    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("nevershown")).size(), 0);  // script content not indexed
    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("!!!")).size(), 0);
    QCOMPARE(e.lib->searchInBook(r.bookId, QString()).size(), 0);

    // Hits come back in reading order across chapters.
    hits = e.lib->searchInBook(r.bookId, QStringLiteral("the"));
    QVERIFY(hits.size() >= 3);
    for (int i = 1; i < hits.size(); ++i) {
      QVERIFY(hits[i - 1].spineIndex < hits[i].spineIndex ||
              (hits[i - 1].spineIndex == hits[i].spineIndex && hits[i - 1].charOffset <= hits[i].charOffset));
    }
  }

  void inBookSearchOffsetsPointIntoChapterText() {
    Env e = makeLibrary();
    QStringList paras;
    for (int i = 0; i < 30; ++i) {
      QString p = QStringLiteral("Paragraph %1 ").arg(i);
      p += QString(260, QLatin1Char('x'));
      if (i % 5 == 0) {
        p += QStringLiteral(" needle%1 ").arg(i);
      }
      p += QStringLiteral(" tail");
      paras << p;
    }
    const QString path = writeSimpleEpub(e.srcDir, QStringLiteral("long.epub"), QStringLiteral("Long"), QString(), paras);
    const ImportResult r = e.lib->importBook(path);
    QVERIFY(r.ok());
    const auto hits = e.lib->searchInBook(r.bookId, QStringLiteral("needle"));
    QCOMPARE(hits.size(), 6);  // paragraphs 0,5,10,15,20,25
    auto epub = EpubBook::open(e.lib->book(r.bookId)->filePath);
    QVERIFY(epub);
    const QString text = epub->chapterText(0);
    qint64 last = -1;
    for (int i = 0; i < hits.size(); ++i) {
      QVERIFY(hits[i].charOffset > last);
      last = hits[i].charOffset;
      // The chunk that starts at charOffset is the paragraph containing the hit.
      QVERIFY(text.mid(static_cast<qsizetype>(hits[i].charOffset), 16).startsWith(QStringLiteral("Paragraph %1 ").arg(i * 5)));
    }
    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("needle"), 2).size(), 2);  // limit
    QCOMPARE(e.lib->searchInBook(r.bookId, QStringLiteral("needle10")).size(), 1);
  }

  void inBookSearchIsScopedPerBook() {
    Env e = makeLibrary();
    QList<qint64> ids;
    for (int i = 0; i < 14; ++i) {  // ids 1..14, so "b1" must not match "b10".."b14"
      ids << addSimple(e, QStringLiteral("Book %1").arg(i), QString(),
                       {QStringLiteral("The shared word appears in book number %1.").arg(i)});
    }
    for (const qint64 id : {ids.first(), ids[9], ids.last()}) {
      const auto hits = e.lib->searchInBook(id, QStringLiteral("shared"));
      QCOMPARE(hits.size(), 1);
      QCOMPARE(hits[0].bookId, id);
    }
    QCOMPARE(e.lib->searchInBook(ids.first(), QStringLiteral("number 13")).size(), 0);
    QCOMPARE(e.lib->searchInBook(9999, QStringLiteral("shared")).size(), 0);
  }

  // ---------- removal / persistence ----------
  void removeBookCleansEverything() {
    Env e = makeLibrary();
    const qint64 id = addSimple(e, QStringLiteral("Doomed Volume"), QStringLiteral("Some Author"),
                                {QStringLiteral("unique doomedword here")});
    const qint64 keep = addSimple(e, QStringLiteral("Survivor"), QString(), {QStringLiteral("unique doomedword too")});
    const qint64 coll = e.lib->createCollection(QStringLiteral("C"), CollectionKind::Tag);
    e.lib->addToCollection(id, coll);
    ReadingState s;
    s.bookId = id;
    s.spineHref = QStringLiteral("ch1.xhtml");
    e.lib->saveReadingState(s);
    Bookmark bm;
    bm.bookId = id;
    bm.spineHref = QStringLiteral("ch1.xhtml");
    e.lib->addBookmark(bm);
    const QString file = e.lib->book(id)->filePath;
    QVERIFY(QFile::exists(file));

    QVERIFY(e.lib->removeBook(id));
    QVERIFY(!QFile::exists(file));
    QVERIFY(!e.lib->book(id));
    QVERIFY(!e.lib->readingState(id));
    QVERIFY(e.lib->bookmarks(id).isEmpty());
    QCOMPARE(e.lib->collections().first().bookCount, 0);
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("doomed"))).isEmpty());
    QVERIFY(e.lib->searchInBook(id, QStringLiteral("doomedword")).isEmpty());
    QCOMPARE(e.lib->searchInBook(keep, QStringLiteral("doomedword")).size(), 1);  // other book intact
    QVERIFY(!e.lib->removeBook(id));
    // Removing keeps the file when asked to.
    const qint64 other = addSimple(e, QStringLiteral("Keep file"), QString());
    const QString f2 = e.lib->book(other)->filePath;
    QVERIFY(e.lib->removeBook(other, /*deleteFile=*/false));
    QVERIFY(QFile::exists(f2));
    // And the same ePub can be imported again afterwards.
    QVERIFY(e.lib->bookByHash(sha256File(f2)) == std::nullopt);
  }

  void missingFlag() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("A"), QString());
    addSimple(e, QStringLiteral("B"), QString());
    QCOMPARE(e.lib->refreshMissing(), 0);
    QVERIFY(QFile::remove(e.lib->book(a)->filePath));
    QCOMPARE(e.lib->refreshMissing(), 1);
    QVERIFY(e.lib->book(a)->missing);
    QCOMPARE(titles(e.lib->listBooks(visibleOpt())), QStringList{QStringLiteral("B")});
    QCOMPARE(e.lib->listBooks({}).size(), 2);
  }

  // ---------- library menu operations ----------
  void removeMissingBooksDropsOnlyTheMissingOnes() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Gone"), QString());
    const qint64 b = addSimple(e, QStringLiteral("Kept"), QString());
    const qint64 coll = e.lib->createCollection(QStringLiteral("Tag"), CollectionKind::Tag);
    e.lib->addToCollection(a, coll);
    Bookmark bm;
    bm.bookId = a;
    bm.spineHref = QStringLiteral("ch1.xhtml");
    QVERIFY(e.lib->addBookmark(bm) > 0);
    QCOMPARE(e.lib->removeMissingBooks(), 0);
    QVERIFY(QFile::remove(e.lib->book(a)->filePath));
    QCOMPARE(e.lib->removeMissingBooks(), 1);
    QVERIFY(!e.lib->book(a).has_value());
    QVERIFY(e.lib->book(b).has_value());
    QVERIFY(e.lib->bookmarks(a).isEmpty());
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Gone"))).isEmpty());
    QCOMPARE(e.lib->collections().size(), 1);  // the tag itself stays
  }

  // ---------- word counts (shelf view) ----------
  void importStoresTheWordCount() {
    Env e = makeLibrary();
    QStringList paras;
    for (int i = 0; i < 10; ++i) {
      paras << QStringLiteral("one two three four five six seven eight nine ten");  // 100 words
    }
    const qint64 id = addSimple(e, QStringLiteral("Counted"), QStringLiteral("A"), paras);
    QVERIFY(id > 0);
    const qint64 words = e.lib->book(id)->wordCount;
    QVERIFY2(words >= 100 && words <= 112, qPrintable(QString::number(words)));  // + the title heading
    QCOMPARE(e.lib->booksWithoutWordCount(), 0);
    QCOMPARE(e.lib->listBooks().first().wordCount, words);
  }

  void backfillMeasuresBooksWithoutAWordCount() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Alpha"), QStringLiteral("A"), {QStringLiteral("alpha beta gamma delta")});
    const qint64 b = addSimple(e, QStringLiteral("Bravo"), QStringLiteral("B"), {QStringLiteral("one two three four five six")});
    const qint64 c = addSimple(e, QStringLiteral("Charlie"), QStringLiteral("C"), {QStringLiteral("x y z")});
    const qint64 measuredA = e.lib->book(a)->wordCount;
    const qint64 measuredB = e.lib->book(b)->wordCount;
    QVERIFY(measuredA > 0 && measuredB > measuredA);
    // as if imported before schema 4
    for (qint64 id : {a, b, c}) {
      QVERIFY(e.lib->setWordCount(id, 0));
    }
    QCOMPARE(e.lib->booksWithoutWordCount(), 3);
    QCOMPARE(e.lib->book(a)->wordCount, qint64(0));
    // the third book's file disappears: it is skipped, not fatal
    QVERIFY(QFile::remove(e.lib->book(c)->filePath));
    QList<QPair<int, int>> seen;
    const int done = e.lib->backfillWordCounts(-1, [&](int d, int total) {
      seen.append({d, total});
      return true;
    });
    QCOMPARE(done, 2);
    QCOMPARE(e.lib->book(a)->wordCount, measuredA);  // the same answer the importer gave
    QCOMPARE(e.lib->book(b)->wordCount, measuredB);
    QCOMPARE(e.lib->book(c)->wordCount, qint64(0));
    QCOMPARE(e.lib->booksWithoutWordCount(), 1);
    QVERIFY(!seen.isEmpty());
    QCOMPARE(seen.first().second, 3);
    QCOMPARE(e.lib->backfillWordCounts(), 0);  // nothing left that can be measured
    // a limit, and stopping early
    QVERIFY(e.lib->setWordCount(a, 0));
    QVERIFY(e.lib->setWordCount(b, 0));
    QCOMPARE(e.lib->backfillWordCounts(1), 1);
    QCOMPARE(e.lib->backfillWordCounts(-1, [](int, int) { return false; }), 0);
    QCOMPARE(e.lib->backfillWordCounts(), 1);
    QCOMPARE(e.lib->booksWithoutWordCount(), 1);  // only the book with no file
    QVERIFY(e.lib->setWordCount(a, -5));          // never negative
    QCOMPARE(e.lib->book(a)->wordCount, qint64(0));
  }

  void rebuildSearchIndexRestoresBothIndexes() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Zebra Tales"), QStringLiteral("Ann Author"), {QStringLiteral("The marmot burrows deep.")});
    const qint64 b = addSimple(e, QStringLiteral("Quartz Notes"), QStringLiteral("Bob Writer"), {QStringLiteral("A marmot whistles.")});
    const QString dbPath = e.dir + QStringLiteral("/library.db");
    {
      const QString conn = QStringLiteral("zr-wipe-%1").arg(seq_);
      {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(dbPath);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(QStringLiteral("DELETE FROM books_fts")));
        QVERIFY(q.exec(QStringLiteral("DELETE FROM book_text_fts")));
      }
      QSqlDatabase::removeDatabase(conn);
    }
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Zebra"))).isEmpty());
    QVERIFY(e.lib->searchInBook(a, QStringLiteral("marmot")).isEmpty());
    QList<int> seen;
    const int n = e.lib->rebuildSearchIndex([&](int done, int total, const QString&) {
      QCOMPARE(total, 2);
      seen << done;
    });
    QCOMPARE(n, 2);
    QCOMPARE(seen, (QList<int>{0, 1, 2}));
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Zebra")))), QStringList{QStringLiteral("Zebra Tales")});
    QVERIFY(!e.lib->searchInBook(a, QStringLiteral("marmot")).isEmpty());
    QVERIFY(!e.lib->searchInBook(b, QStringLiteral("marmot")).isEmpty());
    // Rebuilding twice does not duplicate hits.
    const int hits = int(e.lib->searchInBook(a, QStringLiteral("marmot")).size());
    QCOMPARE(e.lib->rebuildSearchIndex(), 2);
    QCOMPARE(int(e.lib->searchInBook(a, QStringLiteral("marmot")).size()), hits);
    // A book whose file is gone keeps its text index and still has a title entry.
    QVERIFY(QFile::remove(e.lib->book(b)->filePath));
    QCOMPARE(e.lib->rebuildSearchIndex(), 2);
    QVERIFY(!e.lib->searchInBook(b, QStringLiteral("marmot")).isEmpty());
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Quartz")))), QStringList{QStringLiteral("Quartz Notes")});
  }

  // ---------- metadata editing ----------
  qint64 addWithMeta(Env& e, const QString& title, const QString& author, const QString& extra, bool cover = false,
                     const QStringList& paras = {QStringLiteral("Some body text with a marmot.")}) {
    const QString path = writeSimpleEpub(e.srcDir, QStringLiteral("book-%1.epub").arg(++seq_), title, author, paras, cover, extra);
    const ImportResult r = e.lib->importBook(path);
    return r.ok() ? r.bookId : -1;
  }

  void seriesIsReadFromCalibreAndEpub3Metadata() {
    Env e = makeLibrary();
    const qint64 a = addWithMeta(e, QStringLiteral("Calibre Book"), QStringLiteral("Ann"),
                                 QStringLiteral("<meta name=\"calibre:series\" content=\"The Saga\"/>"
                                                "<meta name=\"calibre:series_index\" content=\"2.5\"/>"));
    QVERIFY(a > 0);
    QCOMPARE(e.lib->book(a)->series, QStringLiteral("The Saga"));
    QCOMPARE(e.lib->book(a)->seriesIndex.value_or(-1), 2.5);
    const qint64 b = addWithMeta(e, QStringLiteral("Epub3 Book"), QStringLiteral("Bob"),
                                 QStringLiteral("<meta property=\"belongs-to-collection\" id=\"c1\">Epic Cycle</meta>"
                                                "<meta refines=\"#c1\" property=\"collection-type\">series</meta>"
                                                "<meta refines=\"#c1\" property=\"group-position\">3</meta>"));
    QCOMPARE(e.lib->book(b)->series, QStringLiteral("Epic Cycle"));
    QCOMPARE(e.lib->book(b)->seriesIndex.value_or(-1), 3.0);
    const qint64 c = addSimple(e, QStringLiteral("Plain"), QStringLiteral("Cy"));
    QVERIFY(e.lib->book(c)->series.isEmpty());
    QVERIFY(!e.lib->book(c)->seriesIndex);
    QVERIFY(!e.lib->book(a)->edited);  // what the book says is not an edit
  }

  void editingMetadataUpdatesSortSearchAndLeavesTheEpubAlone() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Apple Story"), QStringLiteral("Zed Zimmer"));
    const qint64 b = addSimple(e, QStringLiteral("Banana Story"), QStringLiteral("Amy Adams"));
    const QString file = e.lib->book(a)->filePath;
    const QString hashBefore = sha256File(file);
    const QByteArray bytesBefore = [&] { QFile f(file); f.open(QIODevice::ReadOnly); return f.readAll(); }();

    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.title = QStringLiteral("Zucchini Chronicles");
    m.author = QStringLiteral("Bea Brown; Carl Cole");
    m.series = QStringLiteral("Veg Saga");
    m.seriesIndex = 4.0;
    m.language = QStringLiteral("de");
    m.description = QStringLiteral("An edited description.");
    QVERIFY(e.lib->updateMetadata(a, m));

    const auto r = *e.lib->book(a);
    QCOMPARE(r.title, QStringLiteral("Zucchini Chronicles"));
    QCOMPARE(r.author, QStringLiteral("Bea Brown, Carl Cole"));  // ';' separated authors are stored like imported ones
    QCOMPARE(r.series, QStringLiteral("Veg Saga"));
    QCOMPARE(r.seriesIndex.value_or(-1), 4.0);
    QCOMPARE(r.language, QStringLiteral("de"));
    QCOMPARE(r.description, QStringLiteral("An edited description."));
    QVERIFY(r.edited);

    // The file in the library is byte for byte what was imported.
    QCOMPARE(sha256File(file), hashBefore);
    {
      QFile f(file);
      QVERIFY(f.open(QIODevice::ReadOnly));
      QCOMPARE(f.readAll(), bytesBefore);
    }
    QCOMPARE(r.contentHash, e.lib->book(a)->contentHash);

    // Searching picks the edit up (title, author, series) and forgets the old values.
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Zucchini")))), QStringList{QStringLiteral("Zucchini Chronicles")});
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Carl")))), QStringList{QStringLiteral("Zucchini Chronicles")});
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Veg")))), QStringList{QStringLiteral("Zucchini Chronicles")});
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Apple"))).isEmpty());
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Zimmer"))).isEmpty());
    // The book's text is still searchable.
    QVERIFY(!e.lib->searchInBook(a, QStringLiteral("body")).isEmpty());

    // Sorting by title / author follows the edit (the author sorts by the first author's surname).
    ListOptions byTitle;
    byTitle.sort = SortField::Title;
    QCOMPARE(titles(e.lib->listBooks(byTitle)), (QStringList{"Banana Story", "Zucchini Chronicles"}));
    ListOptions byAuthor;
    byAuthor.sort = SortField::Author;
    QCOMPARE(titles(e.lib->listBooks(byAuthor)), (QStringList{"Banana Story", "Zucchini Chronicles"}));  // Adams < Brown
    byAuthor.order = Qt::DescendingOrder;
    QCOMPARE(titles(e.lib->listBooks(byAuthor)), (QStringList{"Zucchini Chronicles", "Banana Story"}));

    // The book's own values are kept alongside.
    const auto own = e.lib->originalMetadata(a);
    QVERIFY(own);
    QCOMPARE(own->title, QStringLiteral("Apple Story"));
    QCOMPARE(own->author, QStringLiteral("Zed Zimmer"));
    QVERIFY(own->series.isEmpty());

    // Reset puts everything back, in the index, sort order and record.
    QVERIFY(e.lib->resetMetadata(a));
    const auto back = *e.lib->book(a);
    QCOMPARE(back.title, QStringLiteral("Apple Story"));
    QCOMPARE(back.author, QStringLiteral("Zed Zimmer"));
    QVERIFY(back.series.isEmpty() && !back.seriesIndex);
    QVERIFY(!back.edited);
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Apple")))), QStringList{QStringLiteral("Apple Story")});
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Zucchini"))).isEmpty());
    QCOMPARE(titles(e.lib->listBooks(byTitle)), (QStringList{"Apple Story", "Banana Story"}));
    QCOMPARE(sha256File(file), hashBefore);

    // Editing a value back to the book's own value is not an edit.
    BookMetadata same = Library::metadataOf(*e.lib->book(b));
    same.title = QStringLiteral("Other");
    QVERIFY(e.lib->updateMetadata(b, same));
    QVERIFY(e.lib->book(b)->edited);
    same.title = QStringLiteral("Banana Story");
    QVERIFY(e.lib->updateMetadata(b, same));
    QVERIFY(!e.lib->book(b)->edited);
  }

  void aBlankTitleFallsBackToTheBooksOwn() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Keep Me"), QStringLiteral("Ann"));
    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.title = QStringLiteral("   ");
    QVERIFY(e.lib->updateMetadata(a, m));
    QCOMPARE(e.lib->book(a)->title, QStringLiteral("Keep Me"));
  }

  void editsSurviveRebuildOfTheSearchIndexAndReopen() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Before Title"), QStringLiteral("Ann Author"));
    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.title = QStringLiteral("After Title");
    m.series = QStringLiteral("Long Series");
    QVERIFY(e.lib->updateMetadata(a, m));
    QCOMPARE(e.lib->rebuildSearchIndex(), 1);
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("After")))), QStringList{QStringLiteral("After Title")});
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Long")))), QStringList{QStringLiteral("After Title")});
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Before"))).isEmpty());
    // Re-import of the same file is a duplicate of the edited book, not a second copy.
    QCOMPARE(e.lib->importBook(e.lib->book(a)->filePath).status, ImportResult::Status::Duplicate);
    Library::Options o;
    o.dbPath = e.dir + QStringLiteral("/library.db");
    o.booksDir = e.dir + QStringLiteral("/books");
    e.lib.reset();
    Library again(o);
    QString err;
    QVERIFY(again.open(&err));
    QCOMPARE(again.book(a)->title, QStringLiteral("After Title"));
    QVERIFY(again.book(a)->edited);
    QCOMPARE(again.originalMetadata(a)->title, QStringLiteral("Before Title"));
  }

  void authorsAndSeriesGroupAndFilter() {
    Env e = makeLibrary();
    const qint64 a = addWithMeta(e, QStringLiteral("S One"), QStringLiteral("Ann Author"),
                                 QStringLiteral("<meta name=\"calibre:series\" content=\"Alpha\"/><meta name=\"calibre:series_index\" content=\"2\"/>"));
    const qint64 b = addWithMeta(e, QStringLiteral("S Two"), QStringLiteral("Ann Author"),
                                 QStringLiteral("<meta name=\"calibre:series\" content=\"Alpha\"/><meta name=\"calibre:series_index\" content=\"1\"/>"));
    const qint64 c = addSimple(e, QStringLiteral("Solo"), QStringLiteral("Bob Builder"));
    Q_UNUSED(c)
    const auto authors = e.lib->authors();
    QCOMPARE(authors.size(), 2);
    QCOMPARE(authors.at(0).name, QStringLiteral("Ann Author"));
    QCOMPARE(authors.at(0).count, 2);
    QCOMPARE(e.lib->seriesList().size(), 1);
    QCOMPARE(e.lib->seriesList().first().count, 2);
    ListOptions o;
    o.author = QStringLiteral("Ann Author");
    QCOMPARE(e.lib->listBooks(o).size(), 2);
    ListOptions s;
    s.series = QStringLiteral("Alpha");
    s.sort = SortField::Series;
    QCOMPARE(titles(e.lib->listBooks(s)), (QStringList{"S Two", "S One"}));  // by number within the series
    ListOptions all;
    all.sort = SortField::Series;
    QCOMPARE(e.lib->listBooks(all).last().title, QStringLiteral("Solo"));  // no series: last
    // Editing moves a book between groups.
    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.author = QStringLiteral("Bob Builder");
    m.series.clear();
    QVERIFY(e.lib->updateMetadata(a, m));
    QVERIFY(!e.lib->book(a)->seriesIndex);
    QCOMPARE(e.lib->authors().size(), 2);
    QCOMPARE(e.lib->seriesList().first().count, 1);
    o.author = QStringLiteral("Bob Builder");
    QCOMPARE(e.lib->listBooks(o).size(), 2);
    Q_UNUSED(b)
  }

  void bulkEditChangesSeveralBooksAtOnce() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Bulk A"), QStringLiteral("Old One"));
    const qint64 b = addSimple(e, QStringLiteral("Bulk B"), QStringLiteral("Old Two"));
    const qint64 c = addSimple(e, QStringLiteral("Bulk C"), QStringLiteral("Old Three"));
    QVERIFY(e.lib->setBookTags(a, {QStringLiteral("keep"), QStringLiteral("drop")}));
    BulkEdit ed;
    ed.author = QStringLiteral("New Author");
    ed.series = QStringLiteral("Bulk Series");
    ed.addTags = {QStringLiteral("added"), QStringLiteral("keep")};
    ed.removeTags = {QStringLiteral("drop")};
    QCOMPARE(e.lib->bulkEdit({a, b}, ed), 2);
    for (qint64 id : {a, b}) {
      QCOMPARE(e.lib->book(id)->author, QStringLiteral("New Author"));
      QCOMPARE(e.lib->book(id)->series, QStringLiteral("Bulk Series"));
      QVERIFY(e.lib->book(id)->edited);
      QStringList tags;
      for (const Collection& col : e.lib->collectionsForBook(id)) {
        tags << col.name;
      }
      tags.sort();
      QCOMPARE(tags, (QStringList{"added", "keep"}));
    }
    // The third book is untouched.
    QCOMPARE(e.lib->book(c)->author, QStringLiteral("Old Three"));
    QVERIFY(!e.lib->book(c)->edited);
    QVERIFY(e.lib->collectionsForBook(c).isEmpty());
    QCOMPARE(titles(e.lib->listBooks(searchOpt(QStringLiteral("Bulk Series")))).size(), 2);
    // Each book can still be reset on its own.
    QVERIFY(e.lib->resetMetadata(b));
    QCOMPARE(e.lib->book(b)->author, QStringLiteral("Old Two"));
    QCOMPARE(e.lib->book(a)->author, QStringLiteral("New Author"));
    // Only some fields: the rest stay.
    BulkEdit onlyLang;
    onlyLang.language = QStringLiteral("fr");
    QCOMPARE(e.lib->bulkEdit({a, b}, onlyLang), 2);
    QCOMPARE(e.lib->book(a)->author, QStringLiteral("New Author"));
    QCOMPARE(e.lib->book(a)->language, QStringLiteral("fr"));
  }

  void setBookTagsIsExactAndKeepsShelves() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Tagged"), QStringLiteral("Ann"));
    const qint64 shelf = e.lib->createCollection(QStringLiteral("Favourites"), CollectionKind::Shelf);
    QVERIFY(e.lib->addToCollection(a, shelf));
    QVERIFY(e.lib->setBookTags(a, {QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("One")}));
    auto names = [&] {
      QStringList n;
      for (const Collection& c : e.lib->collectionsForBook(a)) {
        n << c.name;
      }
      n.sort();
      return n;
    };
    QCOMPARE(names(), (QStringList{"Favourites", "one", "two"}));
    QVERIFY(e.lib->setBookTags(a, {QStringLiteral("two")}));
    QCOMPARE(names(), (QStringList{"Favourites", "two"}));
    QVERIFY(e.lib->setBookTags(a, {}));
    QCOMPARE(names(), (QStringList{"Favourites"}));
    // Tags and shelves are not part of the book's metadata: reset keeps them.
    QVERIFY(e.lib->setBookTags(a, {QStringLiteral("keepme")}));
    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.title = QStringLiteral("Tagged Again");
    QVERIFY(e.lib->updateMetadata(a, m));
    QVERIFY(e.lib->resetMetadata(a));
    QCOMPARE(names(), (QStringList{"Favourites", "keepme"}));
  }

  void coverCanBeChosenAndResetToTheEmbeddedOne() {
    Env e = makeLibrary();
    const qint64 a = addWithMeta(e, QStringLiteral("Covered"), QStringLiteral("Ann"), QString(), true);
    const QByteArray own = e.lib->cover(a);
    QVERIFY(!own.isEmpty());
    QVERIFY(!e.lib->book(a)->coverGenerated);
    QVERIFY(!e.lib->setCover(a, QByteArray("definitely not an image")));
    QCOMPARE(e.lib->cover(a), own);
    QVERIFY(e.lib->setCover(a, pngBytes(300, 450, QColor(200, 30, 30))));
    QVERIFY(e.lib->cover(a) != own);
    QVERIFY(e.lib->book(a)->coverCustom);
    QVERIFY(e.lib->book(a)->edited);
    QImage img = QImage::fromData(e.lib->cover(a));
    QVERIFY(!img.isNull());
    QVERIFY(qRed(img.pixel(img.width() / 2, img.height() / 2)) > 150);
    QCOMPARE(e.lib->originalCover(a), own);
    QVERIFY(e.lib->resetCover(a));
    QCOMPARE(e.lib->cover(a), own);
    QVERIFY(!e.lib->book(a)->coverCustom);
    QVERIFY(!e.lib->book(a)->edited);
    // A chosen cover goes away with a full reset, too.
    QVERIFY(e.lib->setCover(a, pngBytes(100, 150, QColor(10, 10, 200))));
    QVERIFY(e.lib->resetMetadata(a));
    QCOMPARE(e.lib->cover(a), own);
    // A book without an embedded cover gets the generated tile back, and the tile follows title edits.
    const qint64 b = addSimple(e, QStringLiteral("Bare Book"), QStringLiteral("Ann"));
    QVERIFY(e.lib->book(b)->coverGenerated);
    const QByteArray tile = e.lib->cover(b);
    BookMetadata m = Library::metadataOf(*e.lib->book(b));
    m.title = QStringLiteral("Renamed Bare Book");
    QVERIFY(e.lib->updateMetadata(b, m));
    QVERIFY(e.lib->cover(b) != tile);
    QVERIFY(e.lib->setCover(b, pngBytes(100, 150, QColor(10, 200, 10))));
    QVERIFY(!e.lib->book(b)->coverGenerated);
    QVERIFY(e.lib->resetMetadata(b));
    QVERIFY(e.lib->book(b)->coverGenerated);
    QCOMPARE(e.lib->cover(b), tile);
  }

  void removingABookDropsItsOriginalMetadata() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Gone"), QStringLiteral("Ann"));
    BookMetadata m = Library::metadataOf(*e.lib->book(a));
    m.title = QStringLiteral("Gone Edited");
    QVERIFY(e.lib->updateMetadata(a, m));
    QVERIFY(e.lib->removeBook(a));
    QVERIFY(!e.lib->originalMetadata(a));
    QVERIFY(e.lib->listBooks(searchOpt(QStringLiteral("Gone"))).isEmpty());
  }

  void statisticsCountsEverything() {
    Env e = makeLibrary();
    const qint64 a = addSimple(e, QStringLiteral("Stat A"), QStringLiteral("Ann Author"));
    const qint64 b = addSimple(e, QStringLiteral("Stat B"), QString());
    addSimple(e, QStringLiteral("Stat C"), QString());
    e.lib->createCollection(QStringLiteral("t1"), CollectionKind::Tag);
    e.lib->createCollection(QStringLiteral("t2"), CollectionKind::Tag);
    e.lib->createCollection(QStringLiteral("s1"), CollectionKind::Shelf);
    ReadingState rs;
    rs.bookId = a;
    rs.spineHref = QStringLiteral("ch1.xhtml");
    QVERIFY(e.lib->saveReadingState(rs));
    rs.bookId = b;
    rs.finished = true;
    QVERIFY(e.lib->saveReadingState(rs));
    Bookmark bm;
    bm.bookId = a;
    bm.spineHref = QStringLiteral("ch1.xhtml");
    QVERIFY(e.lib->addBookmark(bm) > 0);
    QVERIFY(e.lib->addWatchFolder(e.srcDir) > 0);
    QVERIFY(QFile::remove(e.lib->book(b)->filePath));
    e.lib->refreshMissing();
    const LibraryStats st = e.lib->statistics();
    QCOMPARE(st.books, 3);
    QCOMPARE(st.missing, 1);
    QCOMPARE(st.inProgress, 1);
    QCOMPARE(st.finished, 1);
    QCOMPARE(st.tags, 2);
    QCOMPARE(st.shelves, 1);
    QCOMPARE(st.bookmarks, 1);
    QCOMPARE(st.watchFolders, 1);
    QVERIFY(st.authors >= 1);
    QVERIFY(st.booksBytes > 0);
    QVERIFY(st.indexedChunks >= 3);
    QVERIFY(st.databaseBytes > 0);
    QCOMPARE(st.schemaVersion, e.lib->schemaVersion());
  }

  void persistsAcrossReopen() {
    Env e = makeLibrary();
    const ImportResult r = e.lib->importBook(writeEpub3Full(e.srcDir));
    QVERIFY(r.ok());
    const qint64 coll = e.lib->createCollection(QStringLiteral("Keep"), CollectionKind::Shelf);
    e.lib->addToCollection(r.bookId, coll);
    ReadingState s;
    s.bookId = r.bookId;
    s.spineHref = QStringLiteral("OEBPS/text/ch1.xhtml");
    s.charOffset = 77;
    e.lib->saveReadingState(s);
    Library::Options o{e.dir + QStringLiteral("/library.db"), e.dir + QStringLiteral("/books")};
    e.lib.reset();

    Library again(o);
    QString err;
    QVERIFY2(again.open(&err), qPrintable(err));
    QCOMPARE(again.bookCount(), 1);
    QCOMPARE(again.readingState(r.bookId)->charOffset, qint64(77));
    QCOMPARE(again.listBooks(collOpt(coll)).size(), 1);
    QCOMPARE(again.listBooks(searchOpt(QStringLiteral("babbage"))).size(), 1);
    QCOMPARE(again.searchInBook(r.bookId, QStringLiteral("marmalade")).size(), 1);
    QVERIFY(!again.cover(r.bookId).isEmpty());
    QCOMPARE(again.importBook(writeEpub3Full(e.srcDir, QStringLiteral("again.epub"))).status, ImportResult::Status::Duplicate);
  }

  // ---------- a real, large book (read-only source; skipped when absent) ----------
  void importRealEEBook() {
    QString path = qEnvironmentVariable("ZREADER_TEST_EEBOOK");
    if (path.isEmpty()) {
      path = QDir::home().filePath(QStringLiteral("GITHUB/sbj-ee/PUBLIC/EE_Ref/EE-Book.epub"));
    }
    if (!QFileInfo::exists(path)) {
      QSKIP("EE-Book.epub not found on this machine");
    }
    const QByteArray before = QCryptographicHash::hash(QByteArray::number(QFileInfo(path).size()) +
                                                       QFileInfo(path).lastModified().toString().toUtf8(),
                                                       QCryptographicHash::Sha1);
    Env e = makeLibrary();
    QElapsedTimer t;
    t.start();
    const ImportResult r = e.lib->importBook(path);  // copies into the temp library only
    const qint64 importMs = t.elapsed();
    QVERIFY2(r.ok(), qPrintable(r.error));
    const auto b = e.lib->book(r.bookId);
    QVERIFY(b);
    QCOMPARE(b->title, QStringLiteral("Electrical Engineering Reference"));
    QVERIFY(!b->coverGenerated);  // it has a real JPEG cover
    const QImage cover = QImage::fromData(e.lib->cover(r.bookId));
    QVERIFY(!cover.isNull());
    QVERIFY(cover.width() <= kCoverMaxWidth && cover.height() <= kCoverMaxHeight);
    QCOMPARE(e.lib->listBooks(searchOpt(QStringLiteral("electrical"))).size(), 1);
    t.restart();
    const auto hits = e.lib->searchInBook(r.bookId, QStringLiteral("kirchhoff"));
    const qint64 searchMs = t.elapsed();
    QVERIFY(hits.size() > 3);
    for (int i = 1; i < hits.size(); ++i) {
      QVERIFY(hits[i - 1].spineIndex <= hits[i].spineIndex);
    }
    QVERIFY(searchMs < 2000);
    qInfo().noquote() << QStringLiteral("EE-Book import %1 ms; %2 hits for \"kirchhoff\" in %3 ms (first: %4)")
                             .arg(importMs).arg(hits.size()).arg(searchMs).arg(hits.first().snippet.left(80));
    // The source file is unchanged.
    const QByteArray after = QCryptographicHash::hash(QByteArray::number(QFileInfo(path).size()) +
                                                      QFileInfo(path).lastModified().toString().toUtf8(),
                                                      QCryptographicHash::Sha1);
    QCOMPARE(after, before);
  }
};

int main(int argc, char** argv) {
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QGuiApplication app(argc, argv);  // generated cover tiles draw text, which needs one
  TstLibrary t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_library.moc"
