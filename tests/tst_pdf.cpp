// PDF books (0.4.0): PdfBook (QtPdf/PDFium) and the library side: import, duplicates, search, linked formats,
// positions, bookmarks, removal, the search-index rebuild. Fixture: tests/data/pdf/outline.pdf (source outline.tex).
#include "EpubFixture.hpp"
#include "Library.hpp"
#include "PdfBook.hpp"
#include "Schema.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString fixturePdf() { return QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"); }

QString copyTo(const QString& dir, const QString& name) {
  const QString dest = QDir(dir).filePath(name);
  QFile::remove(dest);
  return QFile::copy(fixturePdf(), dest) ? dest : QString();
}
}  // namespace

class TstPdf : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;

  std::unique_ptr<Library> freshLibrary(const QString& name) {
    Library::Options o;
    o.dbPath = dir_.filePath(name + QStringLiteral("/library.db"));
    o.booksDir = dir_.filePath(name + QStringLiteral("/books"));
    auto lib = std::make_unique<Library>(o);
    QString err;
    if (!lib->open(&err)) {
      qWarning() << err;
      return nullptr;
    }
    return lib;
  }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    QVERIFY(QFile::exists(fixturePdf()));
  }

  // ---- PdfBook
  void opensFixture() {
    QString err;
    auto pdf = PdfBook::open(fixturePdf(), &err);
    QVERIFY2(pdf, qPrintable(err));
    QCOMPARE(pdf->pageCount(), 3);
    QCOMPARE(pdf->metadata().title, QStringLiteral("Fixture Calculus"));
    QCOMPARE(pdf->metadata().author, QStringLiteral("Ada Fixture"));
    const QSizeF a5 = pdf->pageSize(0);  // A5 = 419.5 x 595.3 pt
    QVERIFY(qAbs(a5.width() - 419.5) < 1.5);
    QVERIFY(qAbs(a5.height() - 595.3) < 1.5);
    QVERIFY(pdf->pageText(0).contains(QStringLiteral("Searchword alpha")));
    QVERIFY(pdf->pageText(1).contains(QStringLiteral("beta")));
    QVERIFY(!pdf->pageText(1).contains(QStringLiteral("alpha")));
    QVERIFY(pdf->pageText(5).isEmpty());
  }

  void outlineIsFlattenedWithLevelsAndPages() {
    auto pdf = PdfBook::open(fixturePdf());
    QVERIFY(pdf);
    const QList<PdfOutlineEntry> o = pdf->outline();
    QCOMPARE(o.size(), 4);
    QCOMPARE(o.at(0).title, QStringLiteral("Limits"));
    QCOMPARE(o.at(0).level, 0);
    QCOMPARE(o.at(0).page, 0);
    QCOMPARE(o.at(1).title, QStringLiteral("One-sided limits"));
    QCOMPARE(o.at(1).level, 1);
    QCOMPARE(o.at(2).title, QStringLiteral("Integrals"));
    QCOMPARE(o.at(2).page, 1);
    QCOMPARE(o.at(3).page, 2);
    // 0.4.1: positions on the page: the subsection sits below its section on page 1.
    QVERIFY2(o.at(1).y > o.at(0).y && o.at(1).y > 0.1, qPrintable(QStringLiteral("%1 %2").arg(o.at(0).y).arg(o.at(1).y)));
  }

  void rendersOpaquePageInItsOwnColours() {
    auto pdf = PdfBook::open(fixturePdf());
    QVERIFY(pdf);
    const QImage img = pdf->render(0, 2.0);
    QVERIFY(!img.isNull());
    QCOMPARE(img.width(), int(pdf->pageSize(0).width() * 2 + 0.5));
    QVERIFY(!img.hasAlphaChannel());
    QCOMPARE(QColor(img.pixel(3, 3)), QColor(Qt::white));  // paper stays white, never recoloured
    int dark = 0;
    for (int y = 0; y < img.height(); y += 3) {
      for (int x = 0; x < img.width(); x += 3) {
        dark += qGray(img.pixel(x, y)) < 100 ? 1 : 0;
      }
    }
    QVERIFY(dark > 200);  // there is text
    const QImage cover = pdf->coverImage(QSize(200, 300));
    QVERIFY(cover.width() <= 200 && cover.height() <= 300);
    QVERIFY(cover.width() > 150 || cover.height() > 250);
  }

  void refusesNonPdf() {
    const QString fake = dir_.filePath(QStringLiteral("fake.pdf"));
    QFile f(fake);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("this is not a pdf at all\n");
    f.close();
    QVERIFY(!PdfBook::looksLikePdf(fake));
    QString err;
    QVERIFY(!PdfBook::open(fake, &err));
    QVERIFY(!err.isEmpty());
    // a broken file that only starts like a PDF
    const QString broken = dir_.filePath(QStringLiteral("broken.pdf"));
    QFile b(broken);
    QVERIFY(b.open(QIODevice::WriteOnly));
    b.write("%PDF-1.5\ngarbage garbage\n");
    b.close();
    QVERIFY(PdfBook::looksLikePdf(broken));
    QVERIFY(!PdfBook::open(broken, &err));
  }

  void hrefsRoundTrip() {
    QCOMPARE(pdfPageHref(0), QStringLiteral("pdf:page:0"));
    QCOMPARE(pdfPageFromHref(pdfPageHref(41)), 41);
    QCOMPARE(pdfPageFromHref(QStringLiteral("OEBPS/ch1.xhtml")), -1);
    QCOMPARE(pdfPageFromHref(QStringLiteral("pdf:page:x")), -1);
  }

  // ---- Library
  void importsPdfAsBook() {
    auto lib = freshLibrary(QStringLiteral("imp"));
    QVERIFY(lib);
    const QString src = copyTo(dir_.path(), QStringLiteral("Fixture_Calculus.pdf"));
    const ImportResult r = lib->importBook(src);
    QVERIFY2(r.status == ImportResult::Status::Imported, qPrintable(r.error));
    QVERIFY(!r.linked);
    const auto b = lib->book(r.bookId);
    QVERIFY(b);
    QCOMPARE(b->title, QStringLiteral("Fixture Calculus"));
    QCOMPARE(b->author, QStringLiteral("Ada Fixture"));
    QCOMPARE(b->format, QStringLiteral("pdf"));
    QCOMPARE(b->formats, QStringList{QStringLiteral("pdf")});
    QCOMPARE(b->pageCount, 3);
    QVERIFY(b->wordCount > 20);
    QVERIFY(b->filePath.endsWith(QStringLiteral(".pdf")));
    QVERIFY(QFile::exists(b->filePath));
    QVERIFY(QFile::exists(src));  // the source is only read
    QVERIFY(!b->coverGenerated);  // page 1 is the cover
    QVERIFY(!lib->cover(r.bookId).isEmpty());
    const auto files = lib->bookFiles(r.bookId);
    QCOMPARE(files.size(), 1);
    QCOMPARE(files.at(0).pageCount, 3);
    // library search by title/author
    ListOptions o;
    o.search = QStringLiteral("fixture calc");
    QCOMPARE(lib->listBooks(o).size(), 1);
    // duplicate by content, whatever the name
    const QString again = copyTo(dir_.path(), QStringLiteral("renamed.pdf"));
    const ImportResult d = lib->importBook(again);
    QCOMPARE(d.status, ImportResult::Status::Duplicate);
    QCOMPARE(d.bookId, r.bookId);
    QCOMPARE(lib->bookCount(), 1);
  }

  void searchesPdfTextByPage() {
    auto lib = freshLibrary(QStringLiteral("search"));
    QVERIFY(lib);
    const ImportResult r = lib->importBook(copyTo(dir_.path(), QStringLiteral("s.pdf")));
    QVERIFY(r.ok());
    const QList<TextHit> hits = lib->searchInPdf(r.bookId, QStringLiteral("searchword alpha"));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).spineIndex, 0);
    QCOMPARE(hits.at(1).spineIndex, 2);
    QCOMPARE(hits.at(1).spineHref, pdfPageHref(2));
    QVERIFY(hits.at(0).snippet.contains(kHitStart));
    QCOMPARE(lib->searchInPdf(r.bookId, QStringLiteral("beta")).size(), 1);
    QVERIFY(lib->searchInBook(r.bookId, QStringLiteral("alpha")).isEmpty());  // the ePub scope is separate
    // the rebuild keeps the PDF text
    QCOMPARE(lib->rebuildSearchIndex(), 1);
    QCOMPARE(lib->searchInPdf(r.bookId, QStringLiteral("searchword alpha")).size(), 2);
  }

  void pdfThenEpubIsOneLinkedBook() {
    auto lib = freshLibrary(QStringLiteral("link1"));
    QVERIFY(lib);
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("l1.pdf")));
    QVERIFY(p.ok());
    const QString epub = writeSimpleEpub(dir_.path(), QStringLiteral("fc.epub"), QStringLiteral("Fixture Calculus"),
                                         QStringLiteral("Ada Fixture"), {QStringLiteral("Reflowed zebrafish text.")});
    const ImportResult e = lib->importBook(epub);
    QVERIFY2(e.status == ImportResult::Status::Imported, qPrintable(e.error));
    QVERIFY(e.linked);
    QCOMPARE(e.bookId, p.bookId);
    QCOMPARE(lib->bookCount(), 1);
    const auto b = lib->book(p.bookId);
    QCOMPARE(b->formats, (QStringList{QStringLiteral("epub"), QStringLiteral("pdf")}));
    QCOMPARE(b->format, QStringLiteral("epub"));  // the ePub is the primary file
    QVERIFY(b->filePath.endsWith(QStringLiteral(".epub")));
    QCOMPARE(b->pageCount, 3);
    QCOMPARE(lib->bookFile(p.bookId, QStringLiteral("pdf"))->pageCount, 3);
    QCOMPARE(lib->searchInBook(p.bookId, QStringLiteral("zebrafish")).size(), 1);
    QCOMPARE(lib->searchInPdf(p.bookId, QStringLiteral("beta")).size(), 1);
    // importing the ePub again is a duplicate of the same book
    const ImportResult again = lib->importBook(epub);
    QCOMPARE(again.status, ImportResult::Status::Duplicate);
    QCOMPARE(again.bookId, p.bookId);
  }

  void epubThenPdfIsOneLinkedBookAndRemovesBothFiles() {
    auto lib = freshLibrary(QStringLiteral("link2"));
    QVERIFY(lib);
    const ImportResult e = lib->importBook(writeSimpleEpub(dir_.path(), QStringLiteral("fc2.epub"),
                                                           QStringLiteral("Fixture Calculus"), QString(),
                                                           {QStringLiteral("Body.")}));
    QVERIFY(e.ok());
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("l2.pdf")));
    QVERIFY(p.ok());
    QVERIFY(p.linked);  // the ePub names no author: title is enough
    QCOMPARE(p.bookId, e.bookId);
    const auto b = lib->book(e.bookId);
    QCOMPARE(b->format, QStringLiteral("epub"));
    QCOMPARE(b->formats.size(), 2);
    const QString pdfPath = lib->bookFile(e.bookId, QStringLiteral("pdf"))->filePath;
    QVERIFY(QFile::exists(pdfPath));
    QVERIFY(lib->removeBook(e.bookId));
    QVERIFY(!QFile::exists(pdfPath));
    QVERIFY(!QFile::exists(b->filePath));
    QCOMPARE(lib->bookCount(), 0);
  }

  void differentAuthorOrNoLinkStaysSeparate() {
    auto lib = freshLibrary(QStringLiteral("nolink"));
    QVERIFY(lib);
    QVERIFY(lib->importBook(writeSimpleEpub(dir_.path(), QStringLiteral("other.epub"),
                                            QStringLiteral("Fixture Calculus"), QStringLiteral("Somebody Else"),
                                            {QStringLiteral("x")}))
                .ok());
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("nl.pdf")));
    QVERIFY(p.ok());
    QVERIFY(!p.linked);
    QCOMPARE(lib->bookCount(), 2);
    auto lib2 = freshLibrary(QStringLiteral("nolink2"));
    QVERIFY(lib2->importBook(writeSimpleEpub(dir_.path(), QStringLiteral("o2.epub"), QStringLiteral("Fixture Calculus"),
                                             QString(), {QStringLiteral("x")}))
                .ok());
    const ImportResult p2 = lib2->importBook(copyTo(dir_.path(), QStringLiteral("nl2.pdf")), std::nullopt, false);
    QVERIFY(!p2.linked);
    QCOMPARE(lib2->bookCount(), 2);
  }

  void linkBooksMergesTwoShelfItems() {
    auto lib = freshLibrary(QStringLiteral("merge"));
    QVERIFY(lib);
    const ImportResult e = lib->importBook(writeSimpleEpub(dir_.path(), QStringLiteral("m.epub"),
                                                           QStringLiteral("Calculus (reflowed)"), QString(),
                                                           {QStringLiteral("okapi words")}));
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("m.pdf")));
    QVERIFY(e.ok() && p.ok() && !p.linked);
    const qint64 tag = lib->createCollection(QStringLiteral("Maths"), CollectionKind::Tag);
    QVERIFY(lib->addToCollection(p.bookId, tag));
    PdfState st;
    st.bookId = p.bookId;
    st.page = 2;
    st.progress = 0.9;
    QVERIFY(lib->savePdfState(st));
    Bookmark bm;
    bm.bookId = p.bookId;
    bm.spineHref = pdfPageHref(1);
    bm.label = QStringLiteral("Integrals");
    QVERIFY(lib->addBookmark(bm) > 0);
    // keep the PDF's row, take the ePub in: the ePub becomes primary
    QVERIFY2(lib->linkBooks(p.bookId, e.bookId), qPrintable(lib->lastError()));
    QCOMPARE(lib->bookCount(), 1);
    const auto b = lib->book(p.bookId);
    QCOMPARE(b->formats.size(), 2);
    QCOMPARE(b->format, QStringLiteral("epub"));
    QCOMPARE(lib->collectionsForBook(p.bookId).size(), 1);
    QCOMPARE(lib->pdfState(p.bookId)->page, 2);
    QCOMPARE(lib->pdfBookmarks(p.bookId).size(), 1);
    QCOMPARE(lib->searchInBook(p.bookId, QStringLiteral("okapi")).size(), 1);
    QVERIFY(!lib->book(e.bookId));
    // a second link of the same format is refused
    const ImportResult p2 = lib->importBook(writeSimpleEpub(dir_.path(), QStringLiteral("m2.epub"),
                                                            QStringLiteral("Another"), QString(), {QStringLiteral("x")}));
    QVERIFY(!lib->linkBooks(p.bookId, p2.bookId));
    QCOMPARE(lib->bookCount(), 2);
  }

  void pdfPositionAndBookmarksAreSeparateFromEpub() {
    auto lib = freshLibrary(QStringLiteral("state"));
    QVERIFY(lib);
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("st.pdf")));
    QVERIFY(p.ok());
    QVERIFY(!lib->pdfState(p.bookId));
    QVERIFY(lib->continueReading().isEmpty());
    PdfState s;
    s.bookId = p.bookId;
    s.page = 1;
    s.pageY = 0.25;
    s.zoom = 1.5;
    s.fit = QStringLiteral("custom");
    s.progress = 0.4;
    QVERIFY(lib->savePdfState(s));
    const auto back = lib->pdfState(p.bookId);
    QVERIFY(back);
    QCOMPARE(back->page, 1);
    QCOMPARE(back->pageY, 0.25);
    QCOMPARE(back->zoom, 1.5);
    QCOMPARE(back->fit, QStringLiteral("custom"));
    QVERIFY(back->updatedAt > 0);
    QCOMPARE(lib->continueReading().size(), 1);  // a PDF in progress is "continue reading"
    QVERIFY(lib->book(p.bookId)->lastOpenedAt);
    Bookmark bm;
    bm.bookId = p.bookId;
    bm.spineHref = pdfPageHref(2);
    bm.label = QStringLiteral("p3");
    QVERIFY(lib->addBookmark(bm) > 0);
    Bookmark bm0 = bm;
    bm0.spineHref = pdfPageHref(0);
    QVERIFY(lib->addBookmark(bm0) > 0);
    QCOMPARE(lib->pdfBookmarks(p.bookId).size(), 2);
    QCOMPARE(lib->pdfBookmarks(p.bookId).first().spineHref, pdfPageHref(0));  // page order
    QVERIFY(lib->bookmarks(p.bookId).isEmpty());  // the ePub reader never sees them
    s.finished = true;
    QVERIFY(lib->savePdfState(s));
    QVERIFY(lib->continueReading().isEmpty());
  }

  // Schema 5 on a copy of a real library.db made by 0.3.2 (schema 4). The copy is never committed (it is the
  // user's own library): set ZREADER_TEST_LIBRARY_COPY to a copy of one; the test copies it again into a temp dir.
  void migratesCopyOfExistingLibrary() {
    const QString src = qEnvironmentVariable("ZREADER_TEST_LIBRARY_COPY");
    if (src.isEmpty()) {
      QSKIP("ZREADER_TEST_LIBRARY_COPY not set (a copy of a schema-4 library.db)");
    }
    const QString dbPath = dir_.filePath(QStringLiteral("copy/library.db"));
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("copy"))));
    QVERIFY(QFile::copy(src, dbPath));
    struct Before {
      int books = 0, bookmarks = 0, annotations = 0, states = 0, chunks = 0;
      QStringList titles;
    } before;
    {
      QSqlDatabase d = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("pre"));
      d.setDatabaseName(dbPath);
      QVERIFY(d.open());
      QSqlQuery q(d);
      QVERIFY(q.exec(QStringLiteral("SELECT MAX(version) FROM schema_version")) && q.next());
      QCOMPARE(q.value(0).toInt(), 4);
      auto count = [&](const char* t) {
        return q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(QLatin1String(t))) && q.next() ? q.value(0).toInt()
                                                                                                     : -1;
      };
      before.books = count("books");
      before.bookmarks = count("bookmarks");
      before.annotations = count("annotations");
      before.states = count("reading_state");
      before.chunks = count("book_text_fts");
      QVERIFY(q.exec(QStringLiteral("SELECT title FROM books ORDER BY id")));
      while (q.next()) {
        before.titles << q.value(0).toString();
      }
      d.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("pre"));
    Library::Options o;
    o.dbPath = dbPath;
    o.booksDir = dir_.filePath(QStringLiteral("copy/books"));
    Library lib(o);
    QString err;
    QVERIFY2(lib.open(&err), qPrintable(err));
    QCOMPARE(lib.schemaVersion(), latestSchemaVersion());
    const LibraryStats st = lib.statistics();
    QCOMPARE(st.books, before.books);
    QCOMPARE(st.bookmarks, before.bookmarks);
    QCOMPARE(int(st.indexedChunks), before.chunks);
    QStringList titles;
    ListOptions all;
    all.sort = SortField::DateAdded;
    for (const BookRecord& b : lib.listBooks()) {
      QCOMPARE(b.format, QStringLiteral("epub"));
      QCOMPARE(b.formats, QStringList{QStringLiteral("epub")});
      QCOMPARE(lib.bookFiles(b.id).size(), 1);
      QCOMPARE(lib.bookFiles(b.id).first().filePath, b.filePath);
      titles << b.title;
    }
    std::sort(titles.begin(), titles.end());
    std::sort(before.titles.begin(), before.titles.end());
    QCOMPARE(titles, before.titles);
    QCOMPARE(lib.annotationCount(-1) >= 0, true);
    // and a PDF imports into it
    const ImportResult r = lib.importBook(copyTo(dir_.path(), QStringLiteral("into-copy.pdf")));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(lib.bookCount(), before.books + (r.linked ? 0 : 1));
  }

  void wordCountBackfillReadsPdf() {
    auto lib = freshLibrary(QStringLiteral("words"));
    QVERIFY(lib);
    const ImportResult p = lib->importBook(copyTo(dir_.path(), QStringLiteral("w.pdf")));
    QVERIFY(p.ok());
    QVERIFY(lib->setWordCount(p.bookId, 0));
    QCOMPARE(lib->booksWithoutWordCount(), 1);
    QCOMPARE(lib->backfillWordCounts(), 1);
    QVERIFY(lib->book(p.bookId)->wordCount > 20);
  }
};

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);  // generated cover tiles draw text
  TstPdf t;
  return QTest::qExec(&t, argc, argv);
}

#include "tst_pdf.moc"
