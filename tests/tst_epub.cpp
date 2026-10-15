#include "EpubBook.hpp"
#include "EpubFixture.hpp"

#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

class TstEpub : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;

  std::unique_ptr<EpubBook> openOk(const QString& path) {
    QString err;
    auto b = EpubBook::open(path, &err);
    if (!b) {
      qWarning() << "open failed:" << err;
    }
    return b;
  }

 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }

  // ---- EPUB 3 ----
  void epub3Metadata() {
    const QString path = writeEpub3Full(dir_.path());
    QVERIFY(!path.isEmpty());
    auto b = openOk(path);
    QVERIFY(b);
    QCOMPARE(b->version(), QStringLiteral("3.0"));
    QCOMPARE(b->opfPath(), QStringLiteral("OEBPS/content.opf"));
    const auto& m = b->metadata();
    QCOMPARE(m.title, QStringLiteral("The Test Book: A Tale of Caf\u00E9s"));
    QCOMPARE(m.authors, (QStringList{QStringLiteral("Ada Lovelace"), QStringLiteral("Charles Babbage")}));
    QCOMPARE(m.author(), QStringLiteral("Ada Lovelace, Charles Babbage"));
    QCOMPARE(m.language, QStringLiteral("en-GB"));
    QCOMPARE(m.publisher, QStringLiteral("Analytical Press"));
    QCOMPARE(m.date, QStringLiteral("1843-10-01"));
    QCOMPARE(m.description, QStringLiteral("Notes & sketches"));
    // the package's unique-identifier is "bookid", not the first dc:identifier
    QCOMPARE(m.identifier, QStringLiteral("urn:uuid:11111111-2222-3333-4444-555555555555"));
  }

  void epub3ManifestAndSpine() {
    auto b = openOk(writeEpub3Full(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->manifest().size(), 7);
    // dangling idref "nope" is dropped; percent-encoded href is decoded
    QCOMPARE(b->spine().size(), 3);
    QCOMPARE(b->spine()[0].href, QStringLiteral("OEBPS/text/ch1.xhtml"));
    QCOMPARE(b->spine()[1].href, QStringLiteral("OEBPS/text/chapter two.xhtml"));
    QCOMPARE(b->spine()[2].href, QStringLiteral("OEBPS/text/ch3.xhtml"));
    QVERIFY(b->spine()[0].linear);
    QVERIFY(!b->spine()[2].linear);
    QCOMPARE(b->spine()[0].mediaType, QStringLiteral("application/xhtml+xml"));
    QCOMPARE(b->spineIndexForHref(QStringLiteral("OEBPS/text/chapter two.xhtml#x")), 1);
    QCOMPARE(b->spineIndexForHref(QStringLiteral("nothing.xhtml")), -1);
  }

  void epub3Cover() {
    auto b = openOk(writeEpub3Full(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->coverHref(), QStringLiteral("OEBPS/images/cover.png"));
    QCOMPARE(b->coverMediaType(), QStringLiteral("image/png"));
    const QImage img = QImage::fromData(b->coverData());
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(60, 90));
  }

  void epub3NavToc() {
    auto b = openOk(writeEpub3Full(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->tocSource(), EpubBook::TocSource::Nav);
    const auto& t = b->toc();
    // the landmarks nav is ignored; the <span> group heading has no link
    QCOMPARE(t.size(), 4);
    QCOMPARE(t[0].title, QStringLiteral("Part One"));
    QCOMPARE(t[0].level, 0);
    QCOMPARE(t[0].href, QStringLiteral("OEBPS/text/ch1.xhtml"));
    QCOMPARE(t[1].title, QStringLiteral("First section"));
    QCOMPARE(t[1].level, 1);
    QCOMPARE(t[1].href, QStringLiteral("OEBPS/text/ch1.xhtml#sec1"));
    QCOMPARE(t[2].title, QStringLiteral("Chapter Two"));
    QCOMPARE(t[2].level, 1);
    QCOMPARE(t[2].href, QStringLiteral("OEBPS/text/chapter two.xhtml"));
    QCOMPARE(t[3].title, QStringLiteral("Chapter Three"));
    QCOMPARE(t[3].level, 1);
    QCOMPARE(b->spineIndexForHref(t[1].href), 0);
  }

  void epub3ChapterText() {
    auto b = openOk(writeEpub3Full(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->chapterText(0),
             QStringLiteral("Chapter One\n\n"
                            "The quick brown fox \u2014 with bold and italic text jumps over marmalade.\n\n"
                            "Line one\nLine two & more \u00E9 \u263A.\n\n"
                            "Loose div text"));
    QVERIFY(!b->chapterText(0).contains(QStringLiteral("nevershown")));
    QVERIFY(!b->chapterText(0).contains(QLatin1Char('<')));
    QCOMPARE(b->chapterText(1),
             QStringLiteral("Chapter Two\n\nA zeppelin drifts over the harbour.\n\nfirst item\n\nsecond item"));
    QCOMPARE(b->chapterText(2), QStringLiteral("Chapter Three\n\nThe quokka smiles."));
    QVERIFY(b->chapterText(99).isEmpty());
    QVERIFY(b->chapterText(-1).isEmpty());
  }

  // ---- EPUB 2 ----
  void epub2Ncx() {
    auto b = openOk(writeEpub2Ncx(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->version(), QStringLiteral("2.0"));
    QCOMPARE(b->opfPath(), QStringLiteral("OPS/package.opf"));
    QCOMPARE(b->metadata().title, QStringLiteral("Old Style Book"));
    QCOMPARE(b->metadata().authors, QStringList{QStringLiteral("Grace Hopper")});
    QCOMPARE(b->metadata().identifier, QStringLiteral("isbn-9780000000002"));
    QCOMPARE(b->spine().size(), 2);
    QCOMPARE(b->spine()[1].href, QStringLiteral("OPS/sub/b.html"));

    QCOMPARE(b->tocSource(), EpubBook::TocSource::Ncx);
    const auto& t = b->toc();
    QCOMPARE(t.size(), 3);  // pageList is not part of the TOC
    QCOMPARE(t[0].title, QStringLiteral("Alpha"));
    QCOMPARE(t[0].level, 0);
    QCOMPARE(t[0].href, QStringLiteral("OPS/a.html"));
    QCOMPARE(t[1].title, QStringLiteral("Alpha / deeper"));
    QCOMPARE(t[1].level, 1);
    QCOMPARE(t[1].href, QStringLiteral("OPS/a.html#deep"));
    QCOMPARE(t[2].title, QStringLiteral("Beta"));
    QCOMPARE(t[2].level, 0);
    QCOMPARE(t[2].href, QStringLiteral("OPS/sub/b.html"));
  }

  void epub2CoverViaMetaCover() {
    auto b = openOk(writeEpub2Ncx(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->coverHref(), QStringLiteral("OPS/img/front.png"));
    QVERIFY(!QImage::fromData(b->coverData()).isNull());
  }

  void epub2ToleratesSloppyHtml() {
    auto b = openOk(writeEpub2Ncx(dir_.path()));
    QVERIFY(b);
    QCOMPARE(b->chapterText(0), QStringLiteral("Alpha\n\nAlpha text with an unclosed tag.\n\nSecond para"));
    QCOMPARE(b->chapterText(1), QStringLiteral("Beta text \u00A9 2020."));
  }

  // ---- pdf2epub-style: sparse metadata, no cover, no TOC ----
  void pdf2epubStyleSparse() {
    auto b = openOk(writePdf2EpubStyle(dir_.path()));
    QVERIFY(b);
    QVERIFY(b->metadata().title.isEmpty());
    QVERIFY(b->metadata().authors.isEmpty());
    QCOMPARE(b->metadata().language, QStringLiteral("en"));
    QCOMPARE(b->metadata().identifier, QStringLiteral("pdf2epub-0123456789"));
    QVERIFY(b->coverHref().isEmpty());
    QVERIFY(b->coverData().isEmpty());
    QCOMPARE(b->tocSource(), EpubBook::TocSource::None);
    QVERIFY(b->toc().isEmpty());
    QCOMPARE(b->spine().size(), 3);
    QCOMPARE(b->chapterText(1),
             QStringLiteral("Page 2 begins here with ragged text from a scanned PDF.\n\n"
                            "Hyphen- ated words wrap across lines."));
  }

  // ---- error handling ----
  void rejectsMissingFile() {
    QString err;
    QVERIFY(!EpubBook::open(dir_.filePath(QStringLiteral("nope.epub")), &err));
    QVERIFY(!err.isEmpty());
  }
  void rejectsNonZip() {
    const QString p = dir_.filePath(QStringLiteral("text.epub"));
    QFile f(p);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("this is not a zip file at all");
    f.close();
    QString err;
    QVERIFY(!EpubBook::open(p, &err));
    QVERIFY(!err.isEmpty());
  }
  void rejectsZipWithoutContainer() {
    ZipBuilder z;
    z.add(QStringLiteral("hello.txt"), "hi");
    const QString p = dir_.filePath(QStringLiteral("nocontainer.epub"));
    QVERIFY(z.write(p));
    QString err;
    QVERIFY(!EpubBook::open(p, &err));
    QVERIFY(err.contains(QStringLiteral("container.xml")));
  }
  void rejectsMissingOpf() {
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"),
          "<container><rootfiles><rootfile full-path=\"gone.opf\" "
          "media-type=\"application/oebps-package+xml\"/></rootfiles></container>");
    const QString p = dir_.filePath(QStringLiteral("noopf.epub"));
    QVERIFY(z.write(p));
    QString err;
    QVERIFY(!EpubBook::open(p, &err));
    QVERIFY(!err.isEmpty());
  }
  void rejectsEmptySpine() {
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"),
          "<container><rootfiles><rootfile full-path=\"c.opf\" "
          "media-type=\"application/oebps-package+xml\"/></rootfiles></container>");
    z.add(QStringLiteral("c.opf"),
          "<package version=\"3.0\"><metadata/><manifest/><spine/></package>");
    const QString p = dir_.filePath(QStringLiteral("emptyspine.epub"));
    QVERIFY(z.write(p));
    QString err;
    QVERIFY(!EpubBook::open(p, &err));
    QVERIFY(err.contains(QStringLiteral("spine")));
  }
  void rejectsGarbageOpf() {
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"),
          "<container><rootfiles><rootfile full-path=\"c.opf\"/></rootfiles></container>");
    z.add(QStringLiteral("c.opf"), "not xml <<<");
    const QString p = dir_.filePath(QStringLiteral("garbageopf.epub"));
    QVERIFY(z.write(p));
    QVERIFY(!EpubBook::open(p));
  }

  void doesNotModifySource() {
    const QString path = writeEpub3Full(dir_.path(), QStringLiteral("readonly-check.epub"));
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray before = f.readAll();
    f.close();
    { auto b = openOk(path); QVERIFY(b); (void)b->chapterText(0); }
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), before);
  }

  void resolveHrefCases() {
    QCOMPARE(EpubBook::resolveHref(QStringLiteral("OEBPS"), QStringLiteral("text/a.xhtml")),
             QStringLiteral("OEBPS/text/a.xhtml"));
    QCOMPARE(EpubBook::resolveHref(QStringLiteral("OEBPS/text"), QStringLiteral("../img/c%20d.png")),
             QStringLiteral("OEBPS/img/c d.png"));
    QCOMPARE(EpubBook::resolveHref(QString(), QStringLiteral("a.xhtml#frag")), QStringLiteral("a.xhtml#frag"));
    QCOMPARE(EpubBook::resolveHref(QStringLiteral("x"), QStringLiteral("/abs/p.xhtml")),
             QStringLiteral("abs/p.xhtml"));
    QCOMPARE(EpubBook::resolveHref(QStringLiteral("x"), QStringLiteral("../../escape.xhtml")),
             QStringLiteral("escape.xhtml"));
  }

  // ---- a real book (read-only; skipped when it is not on this machine) ----
  void realEEBook() {
    QString path = qEnvironmentVariable("ZREADER_TEST_EEBOOK");
    if (path.isEmpty()) {
      path = QDir::home().filePath(QStringLiteral("GITHUB/sbj-ee/PUBLIC/EE_Ref/EE-Book.epub"));
    }
    if (!QFileInfo::exists(path)) {
      QSKIP("EE-Book.epub not found on this machine");
    }
    QElapsedTimer t;
    t.start();
    auto b = openOk(path);
    QVERIFY(b);
    QVERIFY(!b->metadata().title.isEmpty());
    QVERIFY(b->spine().size() >= 10);
    QVERIFY(!b->toc().isEmpty());
    // every TOC entry points into the spine
    for (const TocEntry& e : b->toc()) {
      QVERIFY2(b->spineIndexForHref(e.href) >= 0, qPrintable(e.href));
    }
    qint64 chars = 0;
    int nonEmpty = 0;
    for (int i = 0; i < b->spine().size(); ++i) {
      const QString txt = b->chapterText(i);
      chars += txt.size();
      nonEmpty += txt.isEmpty() ? 0 : 1;
      QVERIFY(!txt.contains(QLatin1String("</p>")));
    }
    QVERIFY(nonEmpty > 5);
    QVERIFY(chars > 100000);
    qInfo().noquote() << QStringLiteral("EE-Book: \"%1\" by %2; %3 spine items, %4 TOC entries (%5), %6 chars of text, cover=%7, %8 ms")
                             .arg(b->metadata().title, b->metadata().author())
                             .arg(b->spine().size()).arg(b->toc().size())
                             .arg(b->tocSource() == EpubBook::TocSource::Nav ? QStringLiteral("nav") : QStringLiteral("ncx"))
                             .arg(chars).arg(b->coverHref()).arg(t.elapsed());
  }
};

QTEST_GUILESS_MAIN(TstEpub)
#include "tst_epub.moc"
