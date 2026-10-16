// ePub importer compliance tests.
//
// Part 1: well-formed books in the layouts the ePub specs allow (EPUB 3 nav, EPUB 2 NCX,
//         odd OPF locations, percent-encoded and dotted hrefs, cover variants, ...).
// Part 2: deliberately malformed or hostile files. Each must fail (or be tolerated)
//         gracefully: no crash, a clear error message, and nothing half-imported in the
//         library (no row, no search text, no stray file in the books folder).
//
// Every fixture is generated here with libzip, so nothing binary is checked in.
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "Library.hpp"
#include "ZipArchive.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <zip.h>

using namespace zreader;
using namespace zreader::testing;

namespace {

struct Entry {
  QString name;
  QByteArray data;
  bool store = false;  // true: stored uncompressed
};
using Entries = QList<Entry>;

// Writes the entries in the order given (no implicit mimetype), so tests control the layout.
bool writeZip(const QString& path, const Entries& entries) {
  int err = 0;
  zip_t* z = zip_open(path.toUtf8().constData(), ZIP_CREATE | ZIP_TRUNCATE, &err);
  if (!z) {
    return false;
  }
  QList<QByteArray> keep;
  keep.reserve(entries.size());
  for (const Entry& e : entries) {
    keep.append(e.data);
    const QByteArray& ref = keep.last();
    zip_source_t* src = zip_source_buffer(z, ref.constData(), static_cast<zip_uint64_t>(ref.size()), 0);
    const zip_int64_t idx =
        src ? zip_file_add(z, e.name.toUtf8().constData(), src, ZIP_FL_ENC_UTF_8) : -1;
    if (idx < 0) {
      if (src) {
        zip_source_free(src);
      }
      zip_discard(z);
      return false;
    }
    zip_set_file_compression(z, static_cast<zip_uint64_t>(idx), e.store ? ZIP_CM_STORE : ZIP_CM_DEFLATE, 0);
  }
  return zip_close(z) == 0;
}

QByteArray u8(const QString& s) { return s.toUtf8(); }

QByteArray containerXml(const QString& opfPath) {
  return u8(QStringLiteral(
      "<?xml version=\"1.0\"?>\n"
      "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
      "<rootfiles><rootfile full-path=\"%1\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
      "</container>").arg(opfPath));
}

QByteArray xhtml(const QString& word, const QString& heading = QStringLiteral("Chapter")) {
  return u8(QStringLiteral(
      "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
      "<!DOCTYPE html>\n"
      "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>%1</title></head>"
      "<body><h1>%1</h1><p>The word is %2 and it is only here.</p></body></html>").arg(heading, word));
}

// OPF with caller-supplied manifest/spine fragments.
QByteArray opf(const QString& version, const QString& manifest, const QString& spine,
               const QString& extraMetadata = {}, const QString& spineAttrs = {}, const QString& tail = {}) {
  return u8(QStringLiteral(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"%1\" unique-identifier=\"bookid\">"
      "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
      "<dc:identifier id=\"bookid\">urn:uuid:compliance-test</dc:identifier>"
      "<dc:title>Compliance Book</dc:title><dc:creator>Test Author</dc:creator>"
      "<dc:language>en</dc:language>%2</metadata>"
      "<manifest>%3</manifest><spine%4>%5</spine>%6</package>")
                .arg(version, extraMetadata, manifest, spineAttrs.isEmpty() ? QString() : QLatin1Char(' ') + spineAttrs,
                     spine, tail));
}

QByteArray navDoc(const QList<QPair<QString, QString>>& links, bool landmarksFirst = false) {
  QString toc = QStringLiteral("<nav epub:type=\"toc\"><ol>");
  for (const auto& l : links) {
    toc += QStringLiteral("<li><a href=\"%1\">%2</a></li>").arg(l.first, l.second);
  }
  toc += QStringLiteral("</ol></nav>");
  const QString landmarks = QStringLiteral(
      "<nav epub:type=\"landmarks\"><ol><li><a href=\"%1\">Start</a></li></ol></nav>")
                                .arg(links.isEmpty() ? QStringLiteral("x.xhtml") : links.first().first);
  return u8(QStringLiteral(
                "<?xml version=\"1.0\" encoding=\"utf-8\"?><!DOCTYPE html>"
                "<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">"
                "<head><title>Contents</title></head><body>%1%2</body></html>")
                .arg(landmarksFirst ? landmarks : toc, landmarksFirst ? toc : landmarks));
}

QByteArray ncxDoc(const QList<QPair<QString, QString>>& points, bool nestSecond = false) {
  QString map;
  int n = 0;
  for (const auto& p : points) {
    ++n;
    const bool nest = nestSecond && n == 2;
    if (nest) {
      // the second point is a child of the first: close the first after it
      map.chop(QStringLiteral("</navPoint>").size());
    }
    map += QStringLiteral("<navPoint id=\"np%1\" playOrder=\"%1\"><navLabel><text>%2</text></navLabel>"
                          "<content src=\"%3\"/></navPoint>")
               .arg(n)
               .arg(p.second, p.first);
    if (nest) {
      map += QStringLiteral("</navPoint>");
    }
  }
  return u8(QStringLiteral(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
                "<head><meta name=\"dtb:uid\" content=\"x\"/></head><docTitle><text>Compliance Book</text></docTitle>"
                "<navMap>%1</navMap></ncx>")
                .arg(map));
}

const char kXhtml[] = "application/xhtml+xml";

QString item(const QString& id, const QString& href, const QString& type = QLatin1String(kXhtml),
             const QString& props = {}) {
  return QStringLiteral("<item id=\"%1\" href=\"%2\" media-type=\"%3\"%4/>")
      .arg(id, href, type, props.isEmpty() ? QString() : QStringLiteral(" properties=\"%1\"").arg(props));
}

Entries standard(const QString& opfPath, const QByteArray& opfData, const Entries& rest) {
  Entries e;
  e.append({QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true});
  e.append({QStringLiteral("META-INF/container.xml"), containerXml(opfPath), false});
  e.append({opfPath, opfData, false});
  e.append(rest);
  return e;
}

}  // namespace

class TstEpubCompliance : public QObject {
  Q_OBJECT

  QTemporaryDir root_;
  QString dir_;  // per-test scratch directory
  int counter_ = 0;
  std::unique_ptr<Library> lib_;

  QString path(const QString& name) const { return QDir(dir_).filePath(name); }

  QString make(const QString& name, const Entries& entries) {
    const QString p = path(name);
    [&] { QVERIFY2(writeZip(p, entries), "could not write fixture zip"); }();
    return p;
  }

  std::unique_ptr<EpubBook> openBook(const QString& p, QString* err = nullptr) {
    QString e;
    auto b = EpubBook::open(p, &e);
    if (err) {
      *err = e;
    }
    return b;
  }

  // Number of files left in the library's books folder (incl. hidden temp files).
  int filesInBooksDir() const {
    int n = 0;
    QDirIterator it(lib_->booksDir(), QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
      it.next();
      ++n;
    }
    return n;
  }

  // After a failed import nothing may be left: no book row, no stray file, no indexed text.
  void verifyNothingImported() {
    QCOMPARE(lib_->bookCount(), 0);
    QCOMPARE(filesInBooksDir(), 0);
    QVERIFY(lib_->listBooks().isEmpty());
  }

  // Imports and checks the usual success invariants; returns the book id.
  qint64 importOk(const QString& p, const QString& searchWord = {}) {
    const ImportResult r = lib_->importBook(p);
    if (r.status != ImportResult::Status::Imported) {
      qWarning() << "import failed:" << r.error;
    }
    if (r.status != ImportResult::Status::Imported) {
      QTest::qFail("import should succeed", __FILE__, __LINE__);
      return 0;
    }
    const auto rec = lib_->book(r.bookId);
    if (!rec || rec->title.isEmpty()) {
      QTest::qFail("imported book has a record and a title", __FILE__, __LINE__);
      return r.bookId;
    }
    if (!searchWord.isEmpty() && lib_->searchInBook(r.bookId, searchWord).isEmpty()) {
      QTest::qFail("text of the imported book is searchable", __FILE__, __LINE__);
    }
    return r.bookId;
  }

  // Import must fail with an error containing `needle`, and leave the library untouched.
  void importFails(const QString& p, const QString& needle) {
    const ImportResult r = lib_->importBook(p);
    QCOMPARE(r.status, ImportResult::Status::Failed);
    QVERIFY2(!r.error.trimmed().isEmpty(), "error message must not be empty");
    QVERIFY2(r.error.contains(needle, Qt::CaseInsensitive),
             qPrintable(QStringLiteral("error \"%1\" should mention \"%2\"").arg(r.error, needle)));
    QVERIFY2(r.error.size() > 15, "error message should be descriptive");
    verifyNothingImported();
    // EpubBook::open reports the same failure without throwing or crashing.
    QString e;
    QVERIFY(!EpubBook::open(p, &e));
    QVERIFY(!e.trimmed().isEmpty());
  }

 private slots:
  void initTestCase() { QVERIFY(root_.isValid()); }

  void init() {
    dir_ = root_.filePath(QStringLiteral("t%1").arg(++counter_));
    QVERIFY(QDir().mkpath(dir_));
    Library::Options o;
    o.dbPath = QDir(dir_).filePath(QStringLiteral("lib/library.db"));
    o.booksDir = QDir(dir_).filePath(QStringLiteral("lib/books"));
    lib_ = std::make_unique<Library>(o);
    QString err;
    QVERIFY2(lib_->open(&err), qPrintable(err));
    QVERIFY(QDir().mkpath(QDir(dir_).filePath(QStringLiteral("src"))));
  }
  void cleanup() { lib_.reset(); }

  // =====================================================================================
  // Part 1: compliant books
  // =====================================================================================

  void epub3NavDocument() {
    const QString opfPath = QStringLiteral("OEBPS/content.opf");
    const QString p = make(QStringLiteral("src/e3.epub"),
        standard(opfPath,
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("c1"), QStringLiteral("c1.xhtml")) +
                         item(QStringLiteral("c2"), QStringLiteral("c2.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/><itemref idref=\"c2\"/>")),
                 {{QStringLiteral("OEBPS/nav.xhtml"),
                   navDoc({{QStringLiteral("c1.xhtml"), QStringLiteral("One")},
                           {QStringLiteral("c2.xhtml#s"), QStringLiteral("Two")}}), false},
                  {QStringLiteral("OEBPS/c1.xhtml"), xhtml(QStringLiteral("alphaquokka")), false},
                  {QStringLiteral("OEBPS/c2.xhtml"), xhtml(QStringLiteral("betawombat")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->version(), QStringLiteral("3.0"));
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Nav);
    QCOMPARE(b->toc().size(), 2);
    QCOMPARE(b->toc()[1].href, QStringLiteral("OEBPS/c2.xhtml#s"));
    QCOMPARE(b->spine().size(), 2);
    importOk(p, QStringLiteral("betawombat"));
  }

  void epub2NcxOnly() {
    const QString p = make(QStringLiteral("src/e2.epub"),
        standard(QStringLiteral("OPS/package.opf"),
                 opf(QStringLiteral("2.0"),
                     item(QStringLiteral("ncx"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c1"), QStringLiteral("c1.xhtml")) +
                         item(QStringLiteral("c2"), QStringLiteral("c2.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/><itemref idref=\"c2\"/>"), {},
                     QStringLiteral("toc=\"ncx\"")),
                 {{QStringLiteral("OPS/toc.ncx"),
                   ncxDoc({{QStringLiteral("c1.xhtml"), QStringLiteral("One")},
                           {QStringLiteral("c2.xhtml"), QStringLiteral("Two")}}, true), false},
                  {QStringLiteral("OPS/c1.xhtml"), xhtml(QStringLiteral("gammazebra")), false},
                  {QStringLiteral("OPS/c2.xhtml"), xhtml(QStringLiteral("deltalemur")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->version(), QStringLiteral("2.0"));
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Ncx);
    QCOMPARE(b->toc().size(), 2);
    QCOMPARE(b->toc()[0].level, 0);
    QCOMPARE(b->toc()[1].level, 1);  // nested navPoint
    QCOMPARE(b->toc()[1].href, QStringLiteral("OPS/c2.xhtml"));
    importOk(p, QStringLiteral("deltalemur"));
  }

  void epub2NcxFoundByMediaTypeWithoutSpineTocAttribute() {
    const QString p = make(QStringLiteral("src/e2b.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("2.0"),
                     item(QStringLiteral("toc"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c1"), QStringLiteral("c1.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/>")),  // no toc= on <spine>
                 {{QStringLiteral("toc.ncx"), ncxDoc({{QStringLiteral("c1.xhtml"), QStringLiteral("One")}}), false},
                  {QStringLiteral("c1.xhtml"), xhtml(QStringLiteral("epsilonkiwi")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Ncx);
    QCOMPARE(b->toc().size(), 1);
    QCOMPARE(b->opfPath(), QStringLiteral("content.opf"));  // OPF at the zip root
  }

  void navPreferredOverNcxAndMultiTokenProperties() {
    const QString p = make(QStringLiteral("src/both.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("scripted nav")) +
                         item(QStringLiteral("ncx"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c1"), QStringLiteral("c1.xhtml")) +
                         item(QStringLiteral("c2"), QStringLiteral("c2.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/><itemref idref=\"c2\"/>"), {},
                     QStringLiteral("toc=\"ncx\"")),
                 {{QStringLiteral("OEBPS/nav.xhtml"),
                   navDoc({{QStringLiteral("c1.xhtml"), QStringLiteral("One")},
                           {QStringLiteral("c2.xhtml"), QStringLiteral("Two")}}, /*landmarksFirst=*/true), false},
                  {QStringLiteral("OEBPS/toc.ncx"), ncxDoc({{QStringLiteral("c1.xhtml"), QStringLiteral("Only")}}), false},
                  {QStringLiteral("OEBPS/c1.xhtml"), xhtml(QStringLiteral("zetaotter")), false},
                  {QStringLiteral("OEBPS/c2.xhtml"), xhtml(QStringLiteral("etaheron")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Nav);
    // the landmarks <nav> comes first in the file but the epub:type="toc" one is used
    QCOMPARE(b->toc().size(), 2);
    QCOMPARE(b->toc()[0].title, QStringLiteral("One"));
  }

  void nonStandardOpfLocations_data() {
    QTest::addColumn<QString>("opfPath");
    QTest::newRow("root") << QStringLiteral("package.opf");
    QTest::newRow("deep") << QStringLiteral("a/b/c/d/book.opf");
    QTest::newRow("spaces") << QStringLiteral("Content Files/pkg v2/my book.opf");
    QTest::newRow("unicode") << QStringLiteral("Dossier \u00E9t\u00E9/livre.opf");
    QTest::newRow("uppercase-ext") << QStringLiteral("OEBPS/CONTENT.OPF");
  }
  void nonStandardOpfLocations() {
    QFETCH(QString, opfPath);
    const QString base = opfPath.contains(QLatin1Char('/')) ? opfPath.left(opfPath.lastIndexOf(QLatin1Char('/')) + 1) : QString();
    const QString p = make(QStringLiteral("src/opfpath.epub"),
        standard(opfPath,
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("c1"), QStringLiteral("text/c1.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/>")),
                 {{base + QStringLiteral("text/c1.xhtml"), xhtml(QStringLiteral("thetapanda")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->opfPath(), opfPath);
    QCOMPARE(b->spine().size(), 1);
    QCOMPARE(b->spine()[0].href, base + QStringLiteral("text/c1.xhtml"));
    QVERIFY(!b->chapterText(0).isEmpty());
    importOk(p, QStringLiteral("thetapanda"));
  }

  void hrefForms_data() {
    QTest::addColumn<QString>("manifestHref");
    QTest::addColumn<QString>("entryName");  // actual zip entry
    QTest::addColumn<QString>("resolved");   // expected EpubBook href
    QTest::newRow("plain") << "t/c.xhtml" << "OEBPS/t/c.xhtml" << "OEBPS/t/c.xhtml";
    QTest::newRow("percent-space") << "t/Chapter%20One.xhtml" << "OEBPS/t/Chapter One.xhtml" << "OEBPS/t/Chapter One.xhtml";
    QTest::newRow("percent-utf8") << "t/caf%C3%A9.xhtml" << "OEBPS/t/caf\u00E9.xhtml" << "OEBPS/t/caf\u00E9.xhtml";
    QTest::newRow("raw-space") << "t/Chapter One.xhtml" << "OEBPS/t/Chapter One.xhtml" << "OEBPS/t/Chapter One.xhtml";
    QTest::newRow("raw-utf8") << "t/caf\u00E9.xhtml" << "OEBPS/t/caf\u00E9.xhtml" << "OEBPS/t/caf\u00E9.xhtml";
    QTest::newRow("dot-slash") << "./t/c.xhtml" << "OEBPS/t/c.xhtml" << "OEBPS/t/c.xhtml";
    QTest::newRow("dot-dot") << "t/../t/c.xhtml" << "OEBPS/t/c.xhtml" << "OEBPS/t/c.xhtml";
    QTest::newRow("up-one") << "../shared/c.xhtml" << "shared/c.xhtml" << "shared/c.xhtml";
    QTest::newRow("absolute") << "/OEBPS/t/c.xhtml" << "OEBPS/t/c.xhtml" << "OEBPS/t/c.xhtml";
    QTest::newRow("case-mismatch") << "T/C.XHTML" << "OEBPS/t/c.xhtml" << "OEBPS/T/C.XHTML";
  }
  void hrefForms() {
    QFETCH(QString, manifestHref);
    QFETCH(QString, entryName);
    QFETCH(QString, resolved);
    const QString p = make(QStringLiteral("src/href.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c1"), manifestHref), QStringLiteral("<itemref idref=\"c1\"/>")),
                 {{entryName, xhtml(QStringLiteral("iotaibis")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->spine().size(), 1);
    QCOMPARE(b->spine()[0].href, resolved);
    QVERIFY2(b->chapterText(0).contains(QStringLiteral("iotaibis")), "chapter must be readable via the resolved href");
    importOk(p, QStringLiteral("iotaibis"));
  }

  void percentEncodedFragmentsInToc() {
    const QString p = make(QStringLiteral("src/frag.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("c1"), QStringLiteral("My%20Chapter.xhtml")),
                     QStringLiteral("<itemref idref=\"c1\"/>")),
                 {{QStringLiteral("OEBPS/nav.xhtml"),
                   navDoc({{QStringLiteral("My%20Chapter.xhtml#part%201"), QStringLiteral("Part 1")}}), false},
                  {QStringLiteral("OEBPS/My Chapter.xhtml"), xhtml(QStringLiteral("kappakoala")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->toc().size(), 1);
    // the file part is decoded so it matches the spine; the fragment is kept verbatim
    QCOMPARE(b->toc()[0].href, QStringLiteral("OEBPS/My Chapter.xhtml#part%201"));
    QCOMPARE(b->spineIndexForHref(b->toc()[0].href), 0);
  }

  void coverVariants_data() {
    QTest::addColumn<QString>("manifest");
    QTest::addColumn<QString>("metaExtra");
    QTest::addColumn<QString>("tail");
    QTest::addColumn<QString>("expectedCover");
    const QString img = QStringLiteral("image/png");
    QTest::newRow("cover-image-property")
        << item(QStringLiteral("img"), QStringLiteral("i/cov.png"), img, QStringLiteral("cover-image")) << QString() << QString()
        << QStringLiteral("OEBPS/i/cov.png");
    QTest::newRow("meta-name-cover")
        << item(QStringLiteral("img"), QStringLiteral("i/cov.png"), img) << QStringLiteral("<meta name=\"cover\" content=\"img\"/>")
        << QString() << QStringLiteral("OEBPS/i/cov.png");
    QTest::newRow("meta-cover-forward-reference")  // <meta> before the manifest item, attributes reversed
        << item(QStringLiteral("img"), QStringLiteral("i/cov.png"), img) << QStringLiteral("<meta content=\"img\" name=\"cover\"/>")
        << QString() << QStringLiteral("OEBPS/i/cov.png");
    QTest::newRow("id-convention")
        << item(QStringLiteral("cover"), QStringLiteral("i/cov.png"), img) << QString() << QString()
        << QStringLiteral("OEBPS/i/cov.png");
    QTest::newRow("guide-reference")
        << item(QStringLiteral("img"), QStringLiteral("i/cov.png"), img) << QString()
        << QStringLiteral("<guide><reference type=\"cover\" title=\"Cover\" href=\"i/cov.png\"/></guide>")
        << QStringLiteral("OEBPS/i/cov.png");
    QTest::newRow("meta-cover-points-at-non-image")  // ignored, not used as a cover
        << item(QStringLiteral("c1x"), QStringLiteral("c1.xhtml")) << QStringLiteral("<meta name=\"cover\" content=\"c1x\"/>")
        << QString() << QString();
    QTest::newRow("no-cover") << QString() << QString() << QString() << QString();
  }
  void coverVariants() {
    QFETCH(QString, manifest);
    QFETCH(QString, metaExtra);
    QFETCH(QString, tail);
    QFETCH(QString, expectedCover);
    const QString p = make(QStringLiteral("src/cover.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c1"), QStringLiteral("c1.xhtml")) + manifest,
                     QStringLiteral("<itemref idref=\"c1\"/>"), metaExtra, {}, tail),
                 {{QStringLiteral("OEBPS/c1.xhtml"), xhtml(QStringLiteral("lambdalynx")), false},
                  {QStringLiteral("OEBPS/i/cov.png"), pngBytes(30, 45, Qt::darkGreen), true}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->coverHref(), expectedCover);
    QCOMPARE(b->coverData().isEmpty(), expectedCover.isEmpty());
    // import always yields a cover: the real image, or a generated tile
    const qint64 id = importOk(p);
    const auto rec = lib_->book(id);
    QVERIFY(rec);
    QCOMPARE(rec->coverGenerated, expectedCover.isEmpty());
  }

  void linearNoIsKept() {
    const QString p = make(QStringLiteral("src/linear.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("a"), QStringLiteral("a.xhtml")) + item(QStringLiteral("b"), QStringLiteral("b.xhtml")),
                     QStringLiteral("<itemref idref=\"a\"/><itemref idref=\"b\" linear=\"no\"/>")),
                 {{QStringLiteral("OEBPS/a.xhtml"), xhtml(QStringLiteral("muaardvark")), false},
                  {QStringLiteral("OEBPS/b.xhtml"), xhtml(QStringLiteral("nuaxolotl")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QVERIFY(b->spine()[0].linear);
    QVERIFY(!b->spine()[1].linear);
    importOk(p, QStringLiteral("nuaxolotl"));  // non-linear content is still indexed
  }

  void multipleRootfiles() {
    // Two <rootfile>s: a non-OPF one first, then two OPFs. The first OEBPS package is used.
    const QByteArray container = QByteArrayLiteral(
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles>"
        "<rootfile full-path=\"print/book.pdf\" media-type=\"application/pdf\"/>"
        "<rootfile full-path=\"main/a.opf\" media-type=\"application/oebps-package+xml\"/>"
        "<rootfile full-path=\"alt/b.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>");
    auto pkg = [](const QString& word) {
      return opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>"));
      Q_UNUSED(word)
    };
    Entries e;
    e.append({QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true});
    e.append({QStringLiteral("META-INF/container.xml"), container, false});
    e.append({QStringLiteral("main/a.opf"), pkg(QStringLiteral("a")), false});
    e.append({QStringLiteral("main/c.xhtml"), xhtml(QStringLiteral("rhoraven")), false});
    e.append({QStringLiteral("alt/b.opf"), pkg(QStringLiteral("b")), false});
    e.append({QStringLiteral("alt/c.xhtml"), xhtml(QStringLiteral("sigmasloth")), false});
    const QString p = make(QStringLiteral("src/multi.epub"), e);
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->opfPath(), QStringLiteral("main/a.opf"));
    QVERIFY(b->chapterText(0).contains(QStringLiteral("rhoraven")));
  }

  void containerWithOnlyUnknownMediaTypeFallsBack() {
    const QByteArray container = QByteArrayLiteral(
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"book.opf\" media-type=\"text/plain\"/></rootfiles></container>");
    Entries e;
    e.append({QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true});
    e.append({QStringLiteral("META-INF/container.xml"), container, false});
    e.append({QStringLiteral("book.opf"), opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                                              QStringLiteral("<itemref idref=\"c\"/>")), false});
    e.append({QStringLiteral("c.xhtml"), xhtml(QStringLiteral("tauthrush")), false});
    auto b = openBook(make(QStringLiteral("src/fallback.epub"), e));
    QVERIFY(b);
    QCOMPARE(b->opfPath(), QStringLiteral("book.opf"));
  }

  // The importer is tolerant of mimetype problems (the ePub spec says a reader MAY reject them;
  // zreader opens the book anyway). These tests pin that behaviour down.
  void mimetypeProblemsAreTolerated_data() {
    QTest::addColumn<int>("variant");
    QTest::newRow("deflated") << 0;
    QTest::newRow("not-first") << 1;
    QTest::newRow("missing") << 2;
    QTest::newRow("wrong-content") << 3;
    QTest::newRow("trailing-newline") << 4;
  }
  void mimetypeProblemsAreTolerated() {
    QFETCH(int, variant);
    const QByteArray o = opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                             QStringLiteral("<itemref idref=\"c\"/>"));
    Entry mime{QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true};
    if (variant == 0) {
      mime.store = false;
    } else if (variant == 3) {
      mime.data = QByteArrayLiteral("application/zip");
    } else if (variant == 4) {
      mime.data = QByteArrayLiteral("application/epub+zip\n");
    }
    Entries e;
    if (variant != 1 && variant != 2) {
      e.append(mime);
    }
    e.append({QStringLiteral("META-INF/container.xml"), containerXml(QStringLiteral("content.opf")), false});
    e.append({QStringLiteral("content.opf"), o, false});
    e.append({QStringLiteral("c.xhtml"), xhtml(QStringLiteral("upsilonuakari")), false});
    if (variant == 1) {
      e.append(mime);  // last instead of first
    }
    const QString p = make(QStringLiteral("src/mime.epub"), e);
    QVERIFY(openBook(p));
    importOk(p, QStringLiteral("upsilonuakari"));
  }

  void missingNavAndNcxStillImports() {
    const QString p = make(QStringLiteral("src/notoc.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("phipika")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::None);
    QVERIFY(b->toc().isEmpty());
    importOk(p, QStringLiteral("phipika"));
  }

  void navDeclaredButMissingFallsBackToNcx() {
    const QString p = make(QStringLiteral("src/navmissing.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("gone.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("ncx"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"c\"/>"), {}, QStringLiteral("toc=\"ncx\"")),
                 {{QStringLiteral("OEBPS/toc.ncx"), ncxDoc({{QStringLiteral("c.xhtml"), QStringLiteral("One")}}), false},
                  {QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("chiclam")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Ncx);
    QCOMPARE(b->toc().size(), 1);
  }

  void landmarksOnlyNavIsNotATocAndNcxIsUsed() {
    // A nav document whose only <nav> is epub:type="landmarks" has no table of contents.
    const QString p = make(QStringLiteral("src/landmarks.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/nav.xhtml"), navDoc({}), false},
                  {QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("tapir")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::None);
    QVERIFY(b->toc().isEmpty());
  }

  void emptyNavFallsBackToNcx() {
    const QString p = make(QStringLiteral("src/navempty.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("ncx"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/nav.xhtml"), navDoc({}), false},
                  {QStringLiteral("OEBPS/toc.ncx"), ncxDoc({{QStringLiteral("c.xhtml"), QStringLiteral("One")}}), false},
                  {QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("psiseal")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Ncx);
  }

  void missingChapterFileIsSkipped() {
    const QString p = make(QStringLiteral("src/missingch.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("a"), QStringLiteral("a.xhtml")) + item(QStringLiteral("b"), QStringLiteral("gone.xhtml")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"a\"/><itemref idref=\"b\"/><itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/a.xhtml"), xhtml(QStringLiteral("omegaoryx")), false},
                  {QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("alphaadax")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->spine().size(), 3);
    QVERIFY(b->chapterText(1).isEmpty());  // missing entry: empty text, no crash
    QVERIFY(!b->chapterText(0).isEmpty());
    QVERIFY(b->chapterText(99).isEmpty());   // out-of-range indexes are safe
    QVERIFY(b->chapterText(-1).isEmpty());
    QByteArray junk;
    QString err;
    QVERIFY(!b->readEntry(QStringLiteral("OEBPS/gone.xhtml"), &junk, &err));
    QVERIFY(!err.isEmpty());
    importOk(p, QStringLiteral("alphaadax"));
  }

  void danglingSpineIdrefsAreDropped() {
    const QString p = make(QStringLiteral("src/dangling.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("a"), QStringLiteral("a.xhtml")),
                     QStringLiteral("<itemref idref=\"nope\"/><itemref idref=\"a\"/><itemref/><itemref idref=\"alsonope\"/>")),
                 {{QStringLiteral("OEBPS/a.xhtml"), xhtml(QStringLiteral("brightbat")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->spine().size(), 1);
    QCOMPARE(b->spine()[0].idref, QStringLiteral("a"));
  }

  void utf8BomAndEncodingDeclarations() {
    QByteArray o = opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>"));
    o.prepend("\xEF\xBB\xBF");
    QByteArray c = containerXml(QStringLiteral("content.opf"));
    c.prepend("\xEF\xBB\xBF");
    Entries e;
    e.append({QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true});
    e.append({QStringLiteral("META-INF/container.xml"), c, false});
    e.append({QStringLiteral("content.opf"), o, false});
    e.append({QStringLiteral("c.xhtml"), xhtml(QStringLiteral("crimsoncrow")), false});
    const QString p = make(QStringLiteral("src/bom.epub"), e);
    QVERIFY(openBook(p));
    importOk(p, QStringLiteral("crimsoncrow"));
  }

  void xhtmlNamedEntitiesAndBrokenChapterMarkup() {
    // &nbsp;/&eacute; need the HTML entity table; the broken chapter is not well-formed XML.
    const QByteArray good = u8(QStringLiteral(
        "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
        "<p>caf&eacute;&nbsp;society golden&mdash;finch</p></body></html>"));
    const QByteArray broken = QByteArrayLiteral("<html><body><p>unclosed <b>tag <p>mangled pelican<br></body>");
    const QString p = make(QStringLiteral("src/entities.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("a"), QStringLiteral("a.xhtml")) + item(QStringLiteral("b"), QStringLiteral("b.xhtml")),
                     QStringLiteral("<itemref idref=\"a\"/><itemref idref=\"b\"/>")),
                 {{QStringLiteral("a.xhtml"), good, false}, {QStringLiteral("b.xhtml"), broken, false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QVERIFY(b->chapterText(0).contains(QStringLiteral("caf\u00E9")));
    QVERIFY(b->chapterText(1).contains(QStringLiteral("pelican")));
    importOk(p, QStringLiteral("pelican"));
  }

  void obfuscatedFontsAndEncryptionXmlDoNotBreakImport() {
    // META-INF/encryption.xml with the IDPF font obfuscation: the importer only reads text,
    // so a book with obfuscated fonts imports fine (the fonts themselves are not decoded).
    const QByteArray enc = QByteArrayLiteral(
        "<?xml version=\"1.0\"?><encryption xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<EncryptedData xmlns=\"http://www.w3.org/2001/04/xmlenc#\">"
        "<EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"
        "<CipherData><CipherReference URI=\"fonts/f.otf\"/></CipherData></EncryptedData></encryption>");
    const QString p = make(QStringLiteral("src/font.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("c"), QStringLiteral("c.xhtml")) +
                         item(QStringLiteral("f"), QStringLiteral("fonts/f.otf"), QStringLiteral("application/vnd.ms-opentype")),
                     QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("META-INF/encryption.xml"), enc, false},
                  {QStringLiteral("fonts/f.otf"), QByteArray(64, '\x07'), false},
                  {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("scarletibis")), false}}));
    importOk(p, QStringLiteral("scarletibis"));
  }

  void manyEntriesAndHugeManifestStayFast() {
    Entries rest;
    QString manifest = item(QStringLiteral("c"), QStringLiteral("c.xhtml"));
    for (int i = 0; i < 3000; ++i) {
      rest.append({QStringLiteral("assets/f%1.txt").arg(i), QByteArray("x"), true});
      manifest += item(QStringLiteral("m%1").arg(i), QStringLiteral("assets/f%1.txt").arg(i), QStringLiteral("text/plain"));
    }
    rest.append({QStringLiteral("c.xhtml"), xhtml(QStringLiteral("cobaltcod")), false});
    const QString p = make(QStringLiteral("src/many.epub"),
        standard(QStringLiteral("content.opf"), opf(QStringLiteral("3.0"), manifest, QStringLiteral("<itemref idref=\"c\"/>")), rest));
    QElapsedTimer t;
    t.start();
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->manifest().size(), 3001);
    importOk(p, QStringLiteral("cobaltcod"));
    QVERIFY2(t.elapsed() < 20000, "importing a 3000-entry book should take well under 20 s");
  }

  // =====================================================================================
  // Part 2: malformed and hostile input. Import must fail cleanly and leave nothing behind.
  // =====================================================================================

  void notAZipTextFile() {
    QFile f(path(QStringLiteral("src/text.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("This is just a text file that was renamed to .epub\n");
    f.close();
    importFails(f.fileName(), QStringLiteral("zip"));
  }

  void notAZipBinaryNoise() {
    QFile f(path(QStringLiteral("src/noise.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    QByteArray n(4096, 0);
    for (int i = 0; i < n.size(); ++i) {
      n[i] = static_cast<char>((i * 131 + 17) & 0xFF);
    }
    f.write(n);
    f.close();
    importFails(f.fileName(), QStringLiteral("zip"));
  }

  void notAZipPdfHeader() {
    QFile f(path(QStringLiteral("src/fake.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.7\n1 0 obj\n<<>>\nendobj\n");
    f.close();
    importFails(f.fileName(), QStringLiteral("zip"));
  }

  void emptyFile() {
    QFile f(path(QStringLiteral("src/empty.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    importFails(f.fileName(), QStringLiteral("empty"));
  }

  void directoryNamedEpub() {
    QVERIFY(QDir().mkpath(path(QStringLiteral("src/dir.epub"))));
    importFails(path(QStringLiteral("src/dir.epub")), QStringLiteral("not a file"));
  }

  void missingFile() {
    importFails(path(QStringLiteral("src/nonexistent.epub")), QStringLiteral("not a file"));
  }

  void truncatedZip_data() {
    QTest::addColumn<double>("keep");  // fraction of the file kept
    QTest::newRow("half") << 0.5;
    QTest::newRow("almost-all-central-directory-cut") << 0.97;
    QTest::newRow("first-bytes-only") << 0.02;
  }
  void truncatedZip() {
    QFETCH(double, keep);
    const QString good = make(QStringLiteral("src/good.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/c.xhtml"), xhtml(QString::fromLatin1(QByteArray(4000, 'q'))), false}}));
    QFile in(good);
    QVERIFY(in.open(QIODevice::ReadOnly));
    const QByteArray all = in.readAll();
    in.close();
    QFile out(path(QStringLiteral("src/trunc.epub")));
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(all.left(qMax<qsizetype>(1, static_cast<qsizetype>(static_cast<double>(all.size()) * keep))));
    out.close();
    importFails(out.fileName(), QStringLiteral("zip"));
  }

  void corruptedEntryDataIsReportedNotCrashed() {
    // Flip bytes inside the deflated chapter data: CRC/inflate failure at read time.
    const QString good = make(QStringLiteral("src/good2.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("c.xhtml"), xhtml(QStringLiteral("flamingo")), true}}));
    QFile in(good);
    QVERIFY(in.open(QIODevice::ReadOnly));
    QByteArray all = in.readAll();
    in.close();
    const qsizetype at = all.indexOf("flamingo");
    QVERIFY(at > 0);
    all[at] = '#';
    all[at + 1] = '#';
    QFile out(path(QStringLiteral("src/corrupt.epub")));
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(all);
    out.close();
    // The book structure is intact: it must either import (with the bad chapter skipped) or fail
    // with a message; never crash, and a failure must leave no residue.
    const ImportResult r = lib_->importBook(out.fileName());
    if (r.status == ImportResult::Status::Failed) {
      QVERIFY(!r.error.isEmpty());
      verifyNothingImported();
    } else {
      QCOMPARE(lib_->bookCount(), 1);
    }
  }

  void passwordProtectedZip() {
    const QString p = path(QStringLiteral("src/locked.epub"));
    int err = 0;
    zip_t* z = zip_open(p.toUtf8().constData(), ZIP_CREATE | ZIP_TRUNCATE, &err);
    QVERIFY(z);
    const QList<QPair<QString, QByteArray>> files = {
        {QStringLiteral("META-INF/container.xml"), containerXml(QStringLiteral("content.opf"))},
        {QStringLiteral("content.opf"), opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                                            QStringLiteral("<itemref idref=\"c\"/>"))},
        {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("secret"))}};
    QList<QByteArray> keep;
    bool encOk = true;
    for (const auto& f : files) {
      keep.append(f.second);
      zip_source_t* src = zip_source_buffer(z, keep.last().constData(), static_cast<zip_uint64_t>(keep.last().size()), 0);
      const zip_int64_t idx = zip_file_add(z, f.first.toUtf8().constData(), src, ZIP_FL_ENC_UTF_8);
      QVERIFY(idx >= 0);
      if (zip_file_set_encryption(z, static_cast<zip_uint64_t>(idx), ZIP_EM_AES_256, "hunter2") != 0) {
        encOk = false;
      }
    }
    const int closed = zip_close(z);
    if (!encOk || closed != 0) {
      QSKIP("this libzip build cannot write encrypted entries");
    }
    importFails(p, QStringLiteral("password-protected"));  // not the misleading "container.xml is missing"
  }

  void emptyZipArchive() {
    // A valid zip with no entries is just the 22-byte end-of-central-directory record.
    QFile f(path(QStringLiteral("src/emptyzip.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray("PK\x05\x06", 4) + QByteArray(18, '\0'));
    f.close();
    importFails(f.fileName(), QStringLiteral("container.xml"));
  }

  void zipThatIsNotAnEpub() {
    const QString p = make(QStringLiteral("src/docx.epub"),
        {{QStringLiteral("[Content_Types].xml"), QByteArrayLiteral("<Types/>"), false},
         {QStringLiteral("word/document.xml"), QByteArrayLiteral("<w:document/>"), false}});
    importFails(p, QStringLiteral("container.xml"));
  }

  void missingContainerXml() {
    const QString p = make(QStringLiteral("src/nocontainer.epub"),
        {{QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true},
         {QStringLiteral("content.opf"), opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                                             QStringLiteral("<itemref idref=\"c\"/>")), false},
         {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("x")), false}});
    importFails(p, QStringLiteral("container.xml"));
  }

  void containerXmlNotXml() {
    const QString p = make(QStringLiteral("src/badcontainer.epub"),
        {{QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true},
         {QStringLiteral("META-INF/container.xml"), QByteArrayLiteral("\x01\x02 not xml at all <<<"), false}});
    importFails(p, QStringLiteral("container"));
  }

  void containerXmlWithoutRootfile() {
    const QString p = make(QStringLiteral("src/norootfile.epub"),
        {{QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true},
         {QStringLiteral("META-INF/container.xml"),
          QByteArrayLiteral("<?xml version=\"1.0\"?><container xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                            "<rootfiles/></container>"), false}});
    importFails(p, QStringLiteral("package document"));
  }

  void containerXmlRootfileWithoutFullPath() {
    const QString p = make(QStringLiteral("src/nofullpath.epub"),
        {{QStringLiteral("META-INF/container.xml"),
          QByteArrayLiteral("<container><rootfiles><rootfile media-type=\"application/oebps-package+xml\"/></rootfiles></container>"),
          false}});
    importFails(p, QStringLiteral("package document"));
  }

  void containerPointsToMissingOpf() {
    const QString p = make(QStringLiteral("src/missingopf.epub"),
        {{QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true},
         {QStringLiteral("META-INF/container.xml"), containerXml(QStringLiteral("OEBPS/content.opf")), false}});
    importFails(p, QStringLiteral("OEBPS/content.opf"));
  }

  void opfIsGarbage() {
    const QString p = make(QStringLiteral("src/garbageopf.epub"),
        standard(QStringLiteral("content.opf"), QByteArrayLiteral("\x00\x01\x02 definitely not xml"), {}));
    importFails(p, QStringLiteral("package"));
  }

  void opfIsXmlButNotAPackage() {
    const QString p = make(QStringLiteral("src/notpackage.epub"),
        standard(QStringLiteral("content.opf"), QByteArrayLiteral("<?xml version=\"1.0\"?><html><body>hi</body></html>"), {}));
    importFails(p, QStringLiteral("package"));
  }

  void opfEmptyFile() {
    const QString p = make(QStringLiteral("src/emptyopf.epub"), standard(QStringLiteral("content.opf"), QByteArray(), {}));
    importFails(p, QStringLiteral("package"));
  }

  void opfTruncatedBeforeSpine() {
    // Well-formed up to the manifest, then cut off: the spine never appears.
    QByteArray o = opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>"));
    o.truncate(o.indexOf("<spine"));
    const QString p = make(QStringLiteral("src/truncopf.epub"),
        standard(QStringLiteral("content.opf"), o, {{QStringLiteral("c.xhtml"), xhtml(QStringLiteral("x")), false}}));
    importFails(p, QStringLiteral("spine"));
  }

  void zeroSpine() {
    const QString p = make(QStringLiteral("src/zerospine.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QString()),
                 {{QStringLiteral("c.xhtml"), xhtml(QStringLiteral("x")), false}}));
    importFails(p, QStringLiteral("empty spine"));
  }

  void everySpineIdrefDangling() {
    const QString p = make(QStringLiteral("src/alldangling.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"x1\"/><itemref idref=\"x2\"/>")),
                 {{QStringLiteral("c.xhtml"), xhtml(QStringLiteral("x")), false}}));
    importFails(p, QStringLiteral("empty spine"));
  }

  void manifestItemsWithoutIdOrHrefAreIgnored() {
    const QString p = make(QStringLiteral("src/badmanifest.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"),
                     QStringLiteral("<item href=\"orphan.xhtml\" media-type=\"application/xhtml+xml\"/>"
                                    "<item id=\"nohref\" media-type=\"application/xhtml+xml\"/>") +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"nohref\"/><itemref idref=\"c\"/>")),
                 {{QStringLiteral("c.xhtml"), xhtml(QStringLiteral("hazelhen")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->manifest().size(), 1);
    QCOMPARE(b->spine().size(), 1);
    importOk(p, QStringLiteral("hazelhen"));
  }

  void badNavAndNcxAreIgnoredNotFatal() {
    const QString p = make(QStringLiteral("src/badtoc.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("ncx"), QStringLiteral("toc.ncx"), QStringLiteral("application/x-dtbncx+xml")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"c\"/>"), {}, QStringLiteral("toc=\"ncx\"")),
                 {{QStringLiteral("nav.xhtml"), QByteArrayLiteral("<<<<not xml"), false},
                  {QStringLiteral("toc.ncx"), QByteArrayLiteral("<ncx><navMap><navPoint><navLabel><text>half"), false},
                  {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("junglefowl")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::None);
    importOk(p, QStringLiteral("junglefowl"));
  }

  void tocEntriesPointingOutsideTheBookAreHarmless() {
    const QString p = make(QStringLiteral("src/tocout.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("nav"), QStringLiteral("nav.xhtml"), kXhtml, QStringLiteral("nav")) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("nav.xhtml"),
                   navDoc({{QStringLiteral("http://example.com/x"), QStringLiteral("Web")},
                           {QStringLiteral("../../../../etc/passwd"), QStringLiteral("Escape")},
                           {QStringLiteral("c.xhtml"), QStringLiteral("Real")}}), false},
                  {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("grouse")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    for (const TocEntry& t : b->toc()) {
      QVERIFY2(!t.href.startsWith(QLatin1String("..")), "resolved hrefs never climb out of the archive");
      QVERIFY(!t.href.startsWith(QLatin1Char('/')));
    }
    QVERIFY(b->spineIndexForHref(QStringLiteral("etc/passwd")) < 0);
    importOk(p, QStringLiteral("grouse"));
  }

  // ---- path traversal ----

  void resolveHrefNeverEscapes_data() {
    QTest::addColumn<QString>("base");
    QTest::addColumn<QString>("href");
    QTest::addColumn<QString>("expected");
    QTest::newRow("one-up") << "OEBPS" << "../a.xhtml" << "a.xhtml";
    QTest::newRow("many-up") << "OEBPS" << "../../../../../etc/passwd" << "etc/passwd";
    QTest::newRow("nested-base") << "a/b/c" << "../../../../x.xhtml" << "x.xhtml";
    QTest::newRow("encoded-dots") << "OEBPS" << "%2e%2e/%2e%2e/secret.txt" << "secret.txt";
    QTest::newRow("absolute") << "OEBPS" << "/etc/passwd" << "etc/passwd";
    QTest::newRow("dot-only") << "" << "." << "";
    QTest::newRow("fragment-kept") << "OEBPS" << "../a.xhtml#top" << "a.xhtml#top";
    QTest::newRow("backslash-stays-literal") << "OEBPS" << "..\\a.xhtml" << "OEBPS/..\\a.xhtml";
  }
  void resolveHrefNeverEscapes() {
    QFETCH(QString, base);
    QFETCH(QString, href);
    QFETCH(QString, expected);
    const QString r = EpubBook::resolveHref(base, href);
    QCOMPARE(r, expected);
    QVERIFY(!r.startsWith(QLatin1String("../")));
    QVERIFY(!r.startsWith(QLatin1Char('/')));
  }

  void zipSlipEntriesAreNeverExtracted() {
    // Entry names that would escape a naive extractor. The importer never extracts, so the
    // book imports and no file appears outside the library folder.
    const QString marker = QStringLiteral("zreader-zipslip-marker");
    Entries rest = {
        {QStringLiteral("../") + marker + QStringLiteral("-1.txt"), QByteArrayLiteral("pwned"), false},
        {QStringLiteral("../../") + marker + QStringLiteral("-2.txt"), QByteArrayLiteral("pwned"), false},
        {QStringLiteral("/tmp/") + marker + QStringLiteral("-3.txt"), QByteArrayLiteral("pwned"), false},
        {QStringLiteral("OEBPS/../../") + marker + QStringLiteral("-4.txt"), QByteArrayLiteral("pwned"), false},
        {QStringLiteral("c.xhtml"), xhtml(QStringLiteral("magpie")), false},
    };
    const QString p = make(QStringLiteral("src/zipslip.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>")),
                 rest));
    importOk(p, QStringLiteral("magpie"));
    auto b = openBook(p);
    QVERIFY(b);
    QVERIFY(b->chapterText(0).contains(QStringLiteral("magpie")));
    // Nothing was written next to or above the books folder, nor to /tmp.
    for (const QString& base : {root_.path(), QDir(dir_).filePath(QStringLiteral("lib")), QStringLiteral("/tmp")}) {
        QDirIterator it(base, {marker + QStringLiteral("*")}, QDir::Files, QDirIterator::Subdirectories);
        QVERIFY2(!it.hasNext(), qPrintable(QStringLiteral("zip-slip file appeared under %1").arg(base)));
    }
    QVERIFY(!QFile::exists(QDir(dir_).filePath(QStringLiteral("../") + marker + QStringLiteral("-1.txt"))));
  }

  void hrefOutsideArchiveCannotReadHostFiles() {
    // A chapter whose href climbs out of the archive towards a real host file must not be
    // served from the host: the lookup stays inside the zip, so the chapter is simply empty.
    const QString hostFile = path(QStringLiteral("src/host-secret.txt"));
    QFile f(hostFile);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("<html><body><p>hostsecret</p></body></html>");
    f.close();
    const QString p = make(QStringLiteral("src/escape.epub"),
        standard(QStringLiteral("OEBPS/content.opf"),
                 opf(QStringLiteral("3.0"),
                     item(QStringLiteral("a"), QStringLiteral("../../../../../../../../") + hostFile.mid(1)) +
                         item(QStringLiteral("c"), QStringLiteral("c.xhtml")),
                     QStringLiteral("<itemref idref=\"a\"/><itemref idref=\"c\"/>")),
                 {{QStringLiteral("OEBPS/c.xhtml"), xhtml(QStringLiteral("starling")), false}}));
    auto b = openBook(p);
    QVERIFY(b);
    QCOMPARE(b->spine().size(), 2);
    QVERIFY(!b->spine()[0].href.startsWith(QLatin1String("..")));
    QVERIFY(b->chapterText(0).isEmpty());
    QVERIFY(!b->chapterText(0).contains(QStringLiteral("hostsecret")));
    importOk(p, QStringLiteral("starling"));
    QVERIFY(lib_->searchInBook(1, QStringLiteral("hostsecret")).isEmpty());
  }

  // ---- size guards ----

  void oversizedEntryIsRefusedByTheZipGuard() {
    const QString p = make(QStringLiteral("src/big.zip"),
        {{QStringLiteral("big.txt"), QByteArray(200000, 'a'), false}, {QStringLiteral("small.txt"), QByteArray(10, 'b'), false}});
    QString err;
    auto z = ZipArchive::open(p, &err);
    QVERIFY(z);
    QByteArray out;
    QVERIFY(!z->read(QStringLiteral("big.txt"), &out, &err, /*maxBytes=*/100000));
    QVERIFY(!err.trimmed().isEmpty());
    QVERIFY(out.isEmpty());
    err.clear();
    QVERIFY(z->read(QStringLiteral("small.txt"), &out, &err, 100000));
    QCOMPARE(out.size(), 10);
    QVERIFY(z->read(QStringLiteral("big.txt"), &out, &err));  // default limit is far higher
    QCOMPARE(out.size(), 200000);
    // asking for entries that do not exist is an error, not a crash
    QVERIFY(!z->read(QStringLiteral("nothing.txt"), &out, &err));
    QVERIFY(!err.isEmpty());
  }

  void highlyCompressibleChapterImportsWithoutBlowingUp() {
    // ~6 MB of text that deflates to a few KB: the importer must cope (bounded time, no crash).
    QByteArray body = "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>";
    for (int i = 0; i < 40000; ++i) {
      body += "<p>padding padding padding padding padding padding padding padding padding padding padding</p>";
    }
    body += "<p>needleword</p></body></html>";
    const QString p = make(QStringLiteral("src/bomb.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QStringLiteral("<itemref idref=\"c\"/>")),
                 {{QStringLiteral("c.xhtml"), body, false}}));
    QVERIFY2(QFileInfo(p).size() < 200000, "the fixture must be highly compressed");
    QElapsedTimer t;
    t.start();
    importOk(p, QStringLiteral("needleword"));
    QVERIFY2(t.elapsed() < 60000, "a 6 MB chapter should import in well under a minute");
  }

  // ---- library state after failures ----

  void failedImportsDoNotBlockALaterGoodImport() {
    QFile f(path(QStringLiteral("src/bad.epub")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("nope");
    f.close();
    for (int i = 0; i < 3; ++i) {
      QCOMPARE(lib_->importBook(f.fileName()).status, ImportResult::Status::Failed);
    }
    verifyNothingImported();
    const QString good = writeSimpleEpub(path(QStringLiteral("src")), QStringLiteral("ok.epub"), QStringLiteral("Fine Book"),
                                         QStringLiteral("An Author"), {QStringLiteral("a calm paragraph about herons")});
    importOk(good, QStringLiteral("herons"));
    QCOMPARE(lib_->bookCount(), 1);
    // a failed import after a good one leaves the good one alone
    QCOMPARE(lib_->importBook(f.fileName()).status, ImportResult::Status::Failed);
    QCOMPARE(lib_->bookCount(), 1);
    QCOMPARE(filesInBooksDir(), 1);
  }

  void sameBadFileTwiceGivesTheSameError() {
    const QString p = make(QStringLiteral("src/zs.epub"),
        standard(QStringLiteral("content.opf"),
                 opf(QStringLiteral("3.0"), item(QStringLiteral("c"), QStringLiteral("c.xhtml")), QString()), {}));
    const ImportResult a = lib_->importBook(p);
    const ImportResult b = lib_->importBook(p);
    QCOMPARE(a.status, ImportResult::Status::Failed);
    QCOMPARE(b.status, ImportResult::Status::Failed);
    QCOMPARE(a.error, b.error);
    verifyNothingImported();
  }
};

QTEST_MAIN(TstEpubCompliance)
#include "tst_epub_compliance.moc"
