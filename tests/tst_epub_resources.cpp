#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubResources.hpp"

#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

class TstEpubResources : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<EpubBook> book_;

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    const QString path = writeEpub3Full(dir_.path());
    QString err;
    book_ = EpubBook::open(path, &err);
    QVERIFY2(book_, qPrintable(err));
  }

  void urlRoundTrip() {
    const QUrl u = epubUrl(42, QStringLiteral("OEBPS/text/chapter two.xhtml"));
    QCOMPARE(u.scheme(), QStringLiteral("epub"));
    QCOMPARE(u.host(), QStringLiteral("b42"));
    QCOMPARE(epubBookId(u), qint64(42));
    QCOMPARE(epubZipPath(u), QStringLiteral("OEBPS/text/chapter two.xhtml"));
    // The anchor is split off the path.
    const QUrl a = epubUrl(7, QStringLiteral("OEBPS/text/ch1.xhtml#sec1"));
    QCOMPARE(a.fragment(), QStringLiteral("sec1"));
    QCOMPARE(epubZipPath(a), QStringLiteral("OEBPS/text/ch1.xhtml"));
    // A percent sign or a hash in a file name survives.
    const QUrl odd = epubUrl(1, QStringLiteral("OEBPS/100%.xhtml"));
    QCOMPARE(epubZipPath(odd), QStringLiteral("OEBPS/100%.xhtml"));
    // Not our scheme or malformed hosts.
    QCOMPARE(epubBookId(QUrl(QStringLiteral("http://b1/x"))), qint64(-1));
    QCOMPARE(epubBookId(QUrl(QStringLiteral("epub://12/x"))), qint64(-1));
    QCOMPARE(epubBookId(QUrl(QStringLiteral("epub://bxyz/x"))), qint64(-1));
    QCOMPARE(epubBookId(QUrl(QStringLiteral("epub://b0/x"))), qint64(-1));
  }

  void servesManifestFiles() {
    const EpubResource ch = loadEpubResource(*book_, epubUrl(1, QStringLiteral("OEBPS/text/ch1.xhtml")));
    QCOMPARE(ch.status, 200);
    QCOMPARE(ch.mime, QByteArrayLiteral("application/xhtml+xml"));
    QVERIFY(ch.data.contains("marmalade"));

    const EpubResource css = loadEpubResource(*book_, epubUrl(1, QStringLiteral("OEBPS/css/style.css")));
    QCOMPARE(css.status, 200);
    QCOMPARE(css.mime, QByteArrayLiteral("text/css"));

    const EpubResource img = loadEpubResource(*book_, epubUrl(1, QStringLiteral("OEBPS/images/cover.png")));
    QCOMPARE(img.status, 200);
    QCOMPARE(img.mime, QByteArrayLiteral("image/png"));
    QVERIFY(img.data.startsWith("\x89PNG"));
  }

  void percentEncodedNamesAndCase() {
    // The manifest href has "%20"; the zip entry has a space.
    QUrl u;
    u.setScheme(QStringLiteral("epub"));
    u.setHost(QStringLiteral("b1"));
    u.setPath(QStringLiteral("/OEBPS/text/chapter%20two.xhtml"), QUrl::TolerantMode);
    const EpubResource r = loadEpubResource(*book_, u);
    QCOMPARE(r.status, 200);
    QVERIFY(r.data.contains("zeppelin"));
    const EpubResource upper = loadEpubResource(*book_, epubUrl(1, QStringLiteral("OEBPS/CSS/Style.css")));
    QCOMPARE(upper.status, 200);
  }

  void refusesEverythingElse() {
    // Not in the manifest: container, the package itself, arbitrary names.
    for (const char* p : {"META-INF/container.xml", "mimetype", "OEBPS/nothing.xhtml", "OEBPS/text/missing.xhtml"}) {
      QCOMPARE(loadEpubResource(*book_, epubUrl(1, QString::fromLatin1(p))).status, 404);
    }
    QCOMPARE(loadEpubResource(*book_, QUrl(QStringLiteral("epub://b1/"))).status, 404);
  }

  void pathTraversalCannotEscape() {
    for (const char* p : {"../../etc/passwd", "OEBPS/../../../META-INF/container.xml", "/../mimetype",
                          "OEBPS/text/../../META-INF/container.xml"}) {
      QUrl u;
      u.setScheme(QStringLiteral("epub"));
      u.setHost(QStringLiteral("b1"));
      u.setPath(QStringLiteral("/") + QString::fromLatin1(p), QUrl::TolerantMode);
      const EpubResource r = loadEpubResource(*book_, u);
      QCOMPARE(r.status, 404);
      QVERIFY(r.data.isEmpty());
    }
    // ".." that stays inside is normalised and served.
    QUrl u;
    u.setScheme(QStringLiteral("epub"));
    u.setHost(QStringLiteral("b1"));
    u.setPath(QStringLiteral("/OEBPS/text/../css/style.css"), QUrl::TolerantMode);
    QCOMPARE(loadEpubResource(*book_, u).status, 200);
  }
};

QTEST_GUILESS_MAIN(TstEpubResources)
#include "tst_epub_resources.moc"
