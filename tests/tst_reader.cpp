// Reader view tests: they load real chapters into QtWebEngine (offscreen).
#include "AppearanceDialog.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubResources.hpp"
#include "EpubSchemeHandler.hpp"
#include "HtmlText.hpp"
#include "Library.hpp"
#include "MathJaxAssets.hpp"
#include "ReaderScript.hpp"
#include "ReaderSettings.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QRawFont>
#include <QFontDatabase>
#include <QListWidget>
#include <QSettings>
#include <QSplitter>
#include <QTextDocument>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QWebEnginePage>
#include <QWebEngineSettings>
#include <QWebEngineView>
#include <QtTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
const QByteArray kContainer =
    "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
    "<rootfiles><rootfile full-path=\"content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>";

QString opf(const QString& title, int chapters) {
  QString manifest, spine;
  for (int i = 1; i <= chapters; ++i) {
    manifest += QStringLiteral("<item id=\"c%1\" href=\"c%1.xhtml\" media-type=\"application/xhtml+xml\"/>").arg(i);
    spine += QStringLiteral("<itemref idref=\"c%1\"/>").arg(i);
  }
  return QStringLiteral(
             "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">"
             "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">%1</dc:identifier>"
             "<dc:title>%1</dc:title><dc:language>en</dc:language></metadata><manifest>%2</manifest><spine>%3</spine></package>")
      .arg(title, manifest, spine);
}
}  // namespace

class TstReader : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  std::unique_ptr<ReaderWidget> reader_;
  qint64 longId_ = -1;
  qint64 figId_ = -1;
  qint64 fullId_ = -1;
  qint64 subsupId_ = -1;

  Library::Options options() const {
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("data/library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("data/books"));
    return o;
  }

  QVariant eval(const QString& js, int timeoutMs = 10000) {
    QVariant result;
    bool done = false;
    reader_->evaluate(js, [&](const QVariant& v) {
      result = v;
      done = true;
    });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < timeoutMs) {
      QTest::qWait(10);
    }
    return result;
  }

  // Opens a book at its saved/first position and waits until the first chapter is up.
  void openAndWait(qint64 id) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->openBook(id);
    QVERIFY(loaded.wait(30000));
    QTest::qWait(700);  // restoring_ window
  }
  void gotoAndWait(int spineIndex, qint64 offset = 0) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->jumpTo(reader_->book()->spine().at(spineIndex).href, offset);
    if (spineIndex != reader_->spineIndex() || loaded.isEmpty()) {
      loaded.wait(20000);
    }
    QTest::qWait(900);
  }
  qint64 importBook(const QString& path) {
    const ImportResult r = lib_->importBook(path);
    return r.ok() ? r.bookId : -1;
  }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("src"))));
    lib_ = std::make_unique<Library>(options());
    QVERIFY(lib_->open());
    longId_ = importBook(writeLongBook(dir_.filePath(QStringLiteral("src")), QStringLiteral("long.epub"), 4, 30));
    fullId_ = importBook(writeEpub3Full(dir_.filePath(QStringLiteral("src"))));
    subsupId_ = importBook(writeSubSupBook(dir_.filePath(QStringLiteral("src"))));
    QVERIFY(subsupId_ > 0);
    QVERIFY(longId_ > 0);
    QVERIFY(fullId_ > 0);
    reader_ = std::make_unique<ReaderWidget>(lib_.get());
    reader_->resize(1000, 720);
    reader_->show();
    QVERIFY(QTest::qWaitForWindowExposed(reader_.get()));
  }
  void cleanupTestCase() {
    reader_.reset();
    lib_.reset();
  }

  // ---- settings, interceptor ----

  void settingsRoundTripAndSanitize() {
    QTemporaryDir d;
    QSettings s(d.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    ReaderSettings a;
    a.themeId = QStringLiteral("dark");
    a.fontFamily = QStringLiteral("DejaVu Sans");
    a.fontSize = 23;
    a.lineHeight = 1.9;
    a.margin = 5;
    a.publisherStyles = true;
    a.save(s);
    QCOMPARE(ReaderSettings::load(s), a);
    ReaderSettings b;
    b.fontSize = 500;
    b.lineHeight = 0.1;
    b.margin = -3;
    b.fontFamily = QStringLiteral("  ");
    b.sanitize();
    QCOMPARE(b.fontSize, 64);
    QCOMPARE(b.lineHeight, 1.0);
    QCOMPARE(b.margin, 0);
    QCOMPARE(b.fontFamily, QStringLiteral("Serif"));
  }

  void interceptorAllowsOnlyTheBook() {
    QVERIFY(BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("epub://b1/x.xhtml"))));
    QVERIFY(BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("data:image/png;base64,AAAA"))));
    QVERIFY(!BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("http://example.com/x.png"))));
    QVERIFY(!BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("https://example.com/"))));
    QVERIFY(!BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("file:///etc/passwd"))));
    QVERIFY(!BlockNetworkInterceptor::isAllowed(QUrl(QStringLiteral("ftp://example.com/"))));
  }

  // ---- position mapping: the page script and core agree on character offsets ----

  void scriptTextMatchesCoreExtraction_data() {
    QTest::addColumn<int>("which");
    QTest::addColumn<int>("chapter");
    for (int c = 0; c < 4; ++c) {
      QTest::addRow("long book chapter %d", c + 1) << 0 << c;
    }
    QTest::addRow("epub3 fixture chapter 1 (script, comment, entities, br)") << 1 << 0;
    QTest::addRow("epub3 fixture chapter 2 (list)") << 1 << 1;
  }
  void scriptTextMatchesCoreExtraction() {
    QFETCH(int, which);
    QFETCH(int, chapter);
    openAndWait(which == 0 ? longId_ : fullId_);
    gotoAndWait(chapter);
    QVERIFY(reader_->book());
    QByteArray bytes;
    QVERIFY(reader_->book()->readEntry(reader_->book()->spine().at(chapter).href, &bytes));
    const QString expected = htmlToText(bytes);
    const QString actual = eval(QStringLiteral("window.__zr.text()")).toString();
    QVERIFY(!expected.isEmpty());
    if (actual != expected) {
      int i = 0;
      while (i < actual.size() && i < expected.size() && actual.at(i) == expected.at(i)) {
        ++i;
      }
      qWarning() << "first difference at" << i << "script:" << actual.mid(qMax(0, i - 20), 50) << "core:"
                 << expected.mid(qMax(0, i - 20), 50);
    }
    QCOMPARE(actual.size(), expected.size());
    QVERIFY(actual == expected);
  }

  void scrollToOffsetAndBackAgrees() {
    openAndWait(longId_);
    gotoAndWait(1);
    const QString text = eval(QStringLiteral("window.__zr.text()")).toString();
    QVERIFY(text.size() > 5000);
    int checked = 0;
    for (qint64 target = 500; target < text.size() - 2000; target += text.size() / 9) {
      eval(QStringLiteral("window.__zr.scrollToOffset(%1); 1").arg(target));
      QTest::qWait(150);
      const QJsonObject st =
          QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(window.__zr.state())")).toString().toUtf8()).object();
      const qint64 got = st.value(QStringLiteral("offset")).toVariant().toLongLong();
      // The top line starts within a line's worth of characters of the target.
      QVERIFY2(qAbs(got - target) < 260, qPrintable(QStringLiteral("target %1 got %2").arg(target).arg(got)));
      ++checked;
    }
    QVERIFY(checked >= 5);
    // The very top maps to offset 0.
    eval(QStringLiteral("window.scrollTo(0,0); 1"));
    QTest::qWait(100);
    const QJsonObject top =
        QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(window.__zr.state())")).toString().toUtf8()).object();
    QCOMPARE(top.value(QStringLiteral("offset")).toVariant().toLongLong(), qint64(0));
    QVERIFY(top.value(QStringLiteral("atTop")).toBool());
  }

  // ---- safety ----

  void bookScriptsDoNotRunButOursDo() {
    const QString src = dir_.filePath(QStringLiteral("src/evil.epub"));
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"), kContainer);
    z.add(QStringLiteral("content.opf"), opf(QStringLiteral("Evil"), 1).toUtf8());
    z.add(QStringLiteral("c1.xhtml"),
          QByteArrayLiteral("<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>t</title>"
                            "<script>document.documentElement.setAttribute('data-ran','head');</script></head>"
                            "<body onload=\"document.documentElement.setAttribute('data-onload','1')\">"
                            "<p>Hello <a href=\"javascript:document.documentElement.setAttribute('data-js','1')\">x</a></p>"
                            "<script>document.documentElement.setAttribute('data-ran','body');</script></body></html>"));
    QVERIFY(z.write(src));
    const qint64 id = importBook(src);
    QVERIFY(id > 0);
    openAndWait(id);
    QCOMPARE(eval(QStringLiteral("document.documentElement.getAttribute('data-ran')")).toString(), QString());
    QCOMPARE(eval(QStringLiteral("document.documentElement.getAttribute('data-onload')")).toString(), QString());
    // Our script ran, in the isolated world.
    QCOMPARE(eval(QStringLiteral("typeof window.__zr")).toString(), QStringLiteral("object"));
    QCOMPARE(eval(QStringLiteral("window.__zr.text()")).toString(), QStringLiteral("Hello x"));
    QVERIFY(eval(QStringLiteral("document.getElementById('zr-style') !== null")).toBool());
  }

  void networkIsBlocked() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int connections = 0;
    connect(&server, &QTcpServer::newConnection, this, [&] {
      ++connections;
      while (QTcpSocket* s = server.nextPendingConnection()) {
        s->close();
      }
    });
    const QString url = QStringLiteral("http://127.0.0.1:%1/x.png").arg(server.serverPort());
    const QString src = dir_.filePath(QStringLiteral("src/net.epub"));
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"), kContainer);
    z.add(QStringLiteral("content.opf"), opf(QStringLiteral("Net"), 1).toUtf8());
    z.add(QStringLiteral("c1.xhtml"),
          QStringLiteral("<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>t</title>"
                         "<link rel=\"stylesheet\" href=\"%1\"/></head><body><p>Net test</p>"
                         "<img src=\"%1\" alt=\"x\"/><iframe src=\"%1\"></iframe></body></html>")
              .arg(url)
              .toUtf8());
    QVERIFY(z.write(src));
    const qint64 id = importBook(src);
    openAndWait(id);
    QTest::qWait(1200);
    QCOMPARE(connections, 0);
    // A programmatic navigation off the book is refused as well.
    const QUrl before = reader_->page()->url();
    reader_->page()->setUrl(QUrl(url));
    QTest::qWait(800);
    QCOMPARE(connections, 0);
    QCOMPARE(reader_->page()->url(), before);
  }

  void malformedXhtmlFallsBackToHtml() {
    const QString src = dir_.filePath(QStringLiteral("src/sloppy.epub"));
    ZipBuilder z;
    z.add(QStringLiteral("META-INF/container.xml"), kContainer);
    z.add(QStringLiteral("content.opf"), opf(QStringLiteral("Sloppy"), 1).toUtf8());
    z.add(QStringLiteral("c1.xhtml"),
          QByteArrayLiteral("<html><body><p>Sloppy markup<br>second line &nbsp; here<p>next paragraph</body></html>"));
    QVERIFY(z.write(src));
    const qint64 id = importBook(src);
    QVERIFY(id > 0);
    openAndWait(id);
    QTest::qWait(1000);
    const QString text = eval(QStringLiteral("window.__zr ? window.__zr.text() : ''")).toString();
    QVERIFY2(text.contains(QLatin1String("Sloppy markup")) && text.contains(QLatin1String("next paragraph")),
             qPrintable(text));
    QVERIFY(reader_->schemeHandler()->isLenient(QStringLiteral("c1.xhtml")));
  }

  // ---- subscripts, superscripts, MathML, glyph coverage ----

  void subSupDefaultsAreInjectedAndLayered() {
    const QString js = readerLibraryScript();
    QVERIFY(js.contains(QLatin1String("@layer zr-defaults")));
    QVERIFY(js.contains(QLatin1String("line-height: 0; position: relative")));
    QVERIFY(js.contains(QLatin1String("data-zr-book-subsup")));
    QVERIFY(!js.contains(QLatin1String("@FALLBACK@")));
    QVERIFY(js.contains(QLatin1String("\"DejaVu Serif\"")));
    openAndWait(subsupId_);
    gotoAndWait(0);
    const QString css = eval(QStringLiteral("document.getElementById('zr-style').textContent")).toString();
    QVERIFY(css.contains(QLatin1String("@layer zr-defaults")));
    // The book does not style sub/sup: our defaults apply (0.75em, relative offset, no line-height).
    QCOMPARE(eval(QStringLiteral("document.documentElement.hasAttribute('data-zr-book-subsup')")).toBool(), false);
    const QVariantMap m = eval(QStringLiteral(
        "(function(){var e=document.querySelector('#chem sub'),c=getComputedStyle(e),p=getComputedStyle(e.parentElement);"
        "var u=document.querySelector('#chem sub');var sp=getComputedStyle(document.querySelector('#nested sup'));"
        "return {ratio:parseFloat(c.fontSize)/parseFloat(p.fontSize), va:c.verticalAlign, pos:c.position, lh:c.lineHeight, "
        "top:c.top, supTop:sp.top};})()")).toMap();
    QVERIFY2(qAbs(m.value(QStringLiteral("ratio")).toDouble() - 0.75) < 0.01, qPrintable(QString::number(m.value(QStringLiteral("ratio")).toDouble())));
    QCOMPARE(m.value(QStringLiteral("va")).toString(), QStringLiteral("baseline"));
    QCOMPARE(m.value(QStringLiteral("pos")).toString(), QStringLiteral("relative"));
    QCOMPARE(m.value(QStringLiteral("lh")).toString(), QStringLiteral("0px"));
    QVERIFY(m.value(QStringLiteral("top")).toString().startsWith(QLatin1Char('4')) ||  // 0.25em of ~14px -> 3.x/4.x px
            m.value(QStringLiteral("top")).toString().startsWith(QLatin1Char('3')));
    QVERIFY(m.value(QStringLiteral("supTop")).toString().startsWith(QLatin1Char('-')));
  }

  void subSupSchemeHandlerServesTheFixture() {
    openAndWait(subsupId_);
    const auto book = reader_->book();
    QVERIFY(book);
    const EpubResource r = loadEpubResource(*book, epubUrl(subsupId_, QStringLiteral("OEBPS/ch1.xhtml")));
    QCOMPARE(r.status, 200);
    QVERIFY(r.data.contains("H<sub>2</sub>O"));
    QVERIFY(r.data.contains("x<sub>i</sub><sup>2</sup>"));
    QVERIFY(isWellFormedXml(r.data));
    const EpubResource m = loadEpubResource(*book, epubUrl(subsupId_, QStringLiteral("OEBPS/ch2.xhtml")));
    QCOMPARE(m.status, 200);
    QVERIFY(m.data.contains("http://www.w3.org/1998/Math/MathML"));
    QVERIFY(isWellFormedXml(m.data));
    QVERIFY(!reader_->schemeHandler()->isLenient(QStringLiteral("OEBPS/ch1.xhtml")));
  }

  // A line that holds sub/sup must not be taller than a plain line: every paragraph's height is a whole number
  // of line-heights (no line grew), and one-line paragraphs equal the plain one-line paragraph.
  void subSupLinesDoNotGrow_data() {
    QTest::addColumn<bool>("publisher");
    QTest::newRow("our styles") << false;
    QTest::newRow("publisher styles") << true;
  }
  void subSupLinesDoNotGrow() {
    QFETCH(bool, publisher);
    openAndWait(subsupId_);
    ReaderSettings st = reader_->settings();
    st.publisherStyles = publisher;
    st.themeId = QStringLiteral("light");
    reader_->setSettings(st);
    gotoAndWait(0);
    QTest::qWait(300);
    const QString js = QStringLiteral(
        "(function(){var o={};['plain','chem','nested','edges','units','unicode','many','manyplain','tail'].forEach(function(id){"
        "var p=document.getElementById(id),c=getComputedStyle(p);var lh=parseFloat(c.lineHeight);"
        "if(isNaN(lh)){lh=o.plain?o.plain.h:p.getBoundingClientRect().height;}"
        "o[id]={h:p.getBoundingClientRect().height,lh:lh};});return JSON.stringify(o);})()");
    const QJsonObject o = QJsonDocument::fromJson(eval(js).toString().toUtf8()).object();
    QVERIFY(!o.isEmpty());
    const double plainH = o.value(QStringLiteral("plain")).toObject().value(QStringLiteral("h")).toDouble();
    const double lh = o.value(QStringLiteral("plain")).toObject().value(QStringLiteral("lh")).toDouble();
    QVERIFY(lh > 5);
    QVERIFY2(qAbs(plainH - lh) < 1.5, "plain paragraph is one line");
    double tolerance = 1.5;
#ifdef Q_OS_MACOS
    if (publisher) {
      tolerance = 4;  // "line-height: normal" follows the fonts on the line, and a macOS fallback font is about 3 px taller
    }
#endif
    for (const QString& id : {QStringLiteral("chem"), QStringLiteral("nested"), QStringLiteral("edges"), QStringLiteral("units"),
                              QStringLiteral("tail")}) {
      const double h = o.value(id).toObject().value(QStringLiteral("h")).toDouble();
      const double lines = std::round(h / lh);
      QVERIFY2(qAbs(h - lines * lh) < tolerance,
               qPrintable(QStringLiteral("%1: height %2 is not a multiple of line height %3").arg(id).arg(h).arg(lh)));
    }
    for (const QString& id : {QStringLiteral("many"), QStringLiteral("manyplain")}) {
      const double h = o.value(id).toObject().value(QStringLiteral("h")).toDouble();
      const double lines = std::round(h / lh);
      QVERIFY2(lines >= 3, "long paragraph wraps");
      QVERIFY2(qAbs(h - lines * lh) < tolerance,
               qPrintable(QStringLiteral("%1: height %2 is not a multiple of line height %3").arg(id).arg(h).arg(lh)));
    }
    // And with many sub/sup the paragraph is not taller than plain text of the same length by more than the
    // extra wrapping the (narrower) small glyphs could cause: at most one line either way.
    const double many = o.value(QStringLiteral("many")).toObject().value(QStringLiteral("h")).toDouble();
    const double manyPlain = o.value(QStringLiteral("manyplain")).toObject().value(QStringLiteral("h")).toDouble();
    QVERIFY2(qAbs(many - manyPlain) <= lh * 1.5, qPrintable(QStringLiteral("many=%1 plain=%2").arg(many).arg(manyPlain)));
    st.publisherStyles = false;
    reader_->setSettings(st);
  }

  void publisherSubSupStylingIsKept() {
    openAndWait(subsupId_);
    gotoAndWait(2);
    for (bool publisher : {false, true}) {
      ReaderSettings st = reader_->settings();
      st.publisherStyles = publisher;
      reader_->setSettings(st);
      QTest::qWait(300);
      // book.css says 0.6em / vertical-align: sup/sub; our 0.75em/relative defaults must not apply.
      QCOMPARE(eval(QStringLiteral("document.documentElement.hasAttribute('data-zr-book-subsup')")).toBool(), true);
      const QVariantMap m = eval(QStringLiteral(
          "(function(){var e=document.querySelector('#pub sup'),c=getComputedStyle(e),p=getComputedStyle(e.parentElement);"
          "return {ratio:parseFloat(c.fontSize)/parseFloat(p.fontSize), va:c.verticalAlign, pos:c.position};})()")).toMap();
      QVERIFY2(qAbs(m.value(QStringLiteral("ratio")).toDouble() - 0.6) < 0.01,
               qPrintable(QString::number(m.value(QStringLiteral("ratio")).toDouble())));
      QCOMPARE(m.value(QStringLiteral("va")).toString(), QStringLiteral("super"));
      QCOMPARE(m.value(QStringLiteral("pos")).toString(), QStringLiteral("static"));
    }
    ReaderSettings st = reader_->settings();
    st.publisherStyles = false;
    reader_->setSettings(st);
  }

  void mathMlKeepsItsNamespaceAndLaysOut() {
    NoMathJax off;  // the CSS fallback layout
    openAndWait(subsupId_);
    gotoAndWait(0);
    gotoAndWait(1);
    QTest::qWait(300);
    const QVariantMap m = eval(QStringLiteral(
        "(function(){var m=document.querySelector('#blockmath math');"
        "var f=m.querySelector('mfrac'),kids=f?f.children:[];"
        "var r0=kids[0]?kids[0].getBoundingClientRect():null,r1=kids[1]?kids[1].getBoundingClientRect():null;"
        "var root=m.querySelector('msqrt'),rr=root?root.getBoundingClientRect():null;"
        "var sub=document.querySelector('#inlinemath msub'),subk=sub?sub.children:[];"
        "return {ns:m.namespaceURI,nsHtml:document.documentElement.namespaceURI,hasMathMLElement:(typeof MathMLElement!=='undefined'),"
        "w:m.getBoundingClientRect().width,h:m.getBoundingClientRect().height,"
        "stacked:(r0&&r1)?(r1.top>=r0.bottom-1):false,"
        "numCenterX:r0?(r0.left+r0.right)/2:0,denCenterX:r1?(r1.left+r1.right)/2:0,"
        "subLower:(subk.length==2)?(subk[1].getBoundingClientRect().bottom>subk[0].getBoundingClientRect().bottom):false,"
        "rootWidth:rr?rr.width:0};})()")).toMap();
    qInfo() << "MathML probe:" << m;
    QCOMPARE(m.value(QStringLiteral("ns")).toString(), QStringLiteral("http://www.w3.org/1998/Math/MathML"));
    QVERIFY(m.value(QStringLiteral("w")).toDouble() > 20);
    QVERIFY2(m.value(QStringLiteral("stacked")).toBool(), "fraction numerator sits above the denominator");
    QVERIFY2(m.value(QStringLiteral("subLower")).toBool(), "msub puts its script below the base");
    // Pandoc's <semantics><mrow>…</mrow><annotation>TeX</annotation></semantics> form lays out too (the TeX is hidden).
    const QVariantMap pm = eval(QStringLiteral(
        "(function(){var a=document.querySelector('#pandoc math'),b=document.querySelector('#pandocblock math'),an=document.querySelector('#pandoc annotation');"
        "return {inlineW:a.getBoundingClientRect().width,inlineH:a.getBoundingClientRect().height,blockW:b.getBoundingClientRect().width,blockH:b.getBoundingClientRect().height,"
        "annDisplay:getComputedStyle(an).display};})()")).toMap();
    qInfo() << "pandoc-style probe:" << pm;
    QVERIFY(pm.value(QStringLiteral("inlineW")).toDouble() > 15);
    QVERIFY(pm.value(QStringLiteral("blockW")).toDouble() > 20);
    QVERIFY(pm.value(QStringLiteral("blockH")).toDouble() > 15);
    QCOMPARE(pm.value(QStringLiteral("annDisplay")).toString(), QStringLiteral("none"));
    // The text model still sees the math's characters (so offsets stay in step with core).
    const QString text = eval(QStringLiteral("window.__zr.text()")).toString();
    QVERIFY(text.contains(QStringLiteral("After the equation.")));
  }

  // Which of the required glyphs does the reader's font stack cover on this machine? Fails on tofu.
  void fontStackCoversSubSupAndMathGlyphs() {
    const QString required = kSubSupUnicode;
    QStringList stack = {QStringLiteral("Noto Serif")};  // default serif on the dev box; others come from the fallback list
    stack += readerFallbackFamilies();
#ifdef Q_OS_MACOS
    // No text font on macOS has U+2C7C (subscript j); the system's own per-glyph fallback, which Chromium asks last, is Menlo.
    stack << QStringLiteral("Menlo");
#endif
    const QStringList installed = QFontDatabase::families();
    QSet<uint> missing;
    for (uint cp : required.toUcs4()) {
      if (cp != ' ') {
        missing.insert(cp);
      }
    }
    QStringList used;
    for (const QString& fam : stack) {
      if (!installed.contains(fam)) {
        continue;
      }
      const QRawFont raw = QRawFont::fromFont(QFont(fam));
      if (!raw.isValid()) {
        continue;
      }
      used << fam;
      for (auto it = missing.begin(); it != missing.end();) {
        it = raw.supportsCharacter(*it) ? missing.erase(it) : std::next(it);
      }
    }
    QStringList names;
    for (uint cp : missing) {
      names << QStringLiteral("U+%1").arg(cp, 4, 16, QLatin1Char('0'));
    }
    qInfo() << "stack fonts installed here:" << used << "uncovered:" << names;
    if (used.isEmpty()) {
      QSKIP("none of the reader fallback fonts is installed here");
    }
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("no font in the stack has: ") + names.join(QLatin1Char(' '))));
  }

  // ---- position, bookmarks, search, navigation ----

  void positionIsSavedAndRestored() {
    openAndWait(longId_);
    gotoAndWait(2, 3000);
    const qint64 shown = reader_->currentOffset();
    QTest::qWait(1800);  // poll + debounce
    reader_->closeBook();
    const auto st = lib_->readingState(longId_);
    QVERIFY(st.has_value());
    QCOMPARE(st->spineHref, QStringLiteral("OEBPS/ch3.xhtml"));
    QVERIFY2(st->charOffset > 2000, qPrintable(QString::number(st->charOffset)));
    QVERIFY(st->progress > 0.4 && st->progress < 0.9);
    Q_UNUSED(shown)
    // Reopen: same chapter, offset restored to the line.
    openAndWait(longId_);
    QCOMPARE(reader_->spineIndex(), 2);
    QTest::qWait(900);
    const QJsonObject s2 =
        QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(window.__zr.state())")).toString().toUtf8()).object();
    QVERIFY2(qAbs(s2.value(QStringLiteral("offset")).toVariant().toLongLong() - st->charOffset) < 260,
             qPrintable(QStringLiteral("saved %1 now %2").arg(st->charOffset).arg(s2.value(QStringLiteral("offset")).toInt())));
  }

  void chapterNavigationAndContents() {
    openAndWait(longId_);
    QVERIFY(reader_->tocTree()->topLevelItemCount() >= 4);
    QCOMPARE(reader_->tocTree()->topLevelItem(0)->childCount(), 1);  // nested level
    gotoAndWait(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->nextChapter();
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 1);
    loaded.clear();
    reader_->previousChapter();
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 0);
    loaded.clear();
    QVERIFY(reader_->goToHref(QStringLiteral("OEBPS/ch4.xhtml")));
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 3);
  }

  // 0.4.1 regression: clicking a section ("Section 3.2", ch3.xhtml#s) navigates AND keeps the section highlighted;
  // the sync after the load used to select its chapter ("Chapter 3", ch3.xhtml) so a second click was needed.
  void clickedSectionStaysHighlighted() {
    openAndWait(longId_);
    gotoAndWait(0);
    QTreeWidget* toc = reader_->tocTree();
    QTreeWidgetItem* chapter = toc->topLevelItem(2);
    QVERIFY(chapter);
    QCOMPARE(chapter->childCount(), 1);
    toc->expandItem(chapter);
    QTreeWidgetItem* section = chapter->child(0);
    QCOMPARE(section->text(0), QStringLiteral("Section 3.2"));
    toc->scrollToItem(section);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    const QRect r = toc->visualItemRect(section);
    QVERIFY(r.isValid());
    QTest::mouseClick(toc->viewport(), Qt::LeftButton, {}, r.center());
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 2);
    QTest::qWait(1500);  // url sync, poll, debounce
    QCOMPARE(toc->currentItem(), section);
    // Navigating to the bare chapter selects the chapter (the deepest entry for that document without a fragment).
    loaded.clear();
    QVERIFY(reader_->goToHref(QStringLiteral("OEBPS/ch4.xhtml")));
    QVERIFY(loaded.wait(20000));
    QTest::qWait(800);
    QCOMPARE(toc->currentItem(), toc->topLevelItem(3));
  }

  // 0.4.1 regression: a List of Figures link (pandoc markup, as in the EE Book: the id is on an empty <a> in the
  // caption paragraph, the image is the NEXT paragraph) must land with the figure itself on screen, continuous and
  // paged, both via the app (goToHref) and via a link clicked inside the book.
  void figureLinkShowsTheFigure_data() {
    QTest::addColumn<bool>("paged");
    QTest::newRow("continuous") << false;
    QTest::newRow("paged") << true;
  }
  void figureLinkShowsTheFigure() {
    QFETCH(bool, paged);
    if (figId_ < 0) {
      const QString src = dir_.filePath(QStringLiteral("src/figures.epub"));
      ZipBuilder z;
      z.add(QStringLiteral("META-INF/container.xml"), kContainer);
      z.add(QStringLiteral("content.opf"), opf(QStringLiteral("Figures"), 2).toUtf8());
      const QByteArray head = "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>t</title></head><body>";
      z.add(QStringLiteral("c1.xhtml"), head + "<h1>List of Figures</h1><p><a id=\"lof\" href=\"c2.xhtml#fig-2-1\">Figure 2.1</a></p></body></html>");
      QByteArray body = head + "<h1>Chapter 2</h1>";
      for (int i = 0; i < 60; ++i) {
        body += "<p>Filler paragraph " + QByteArray::number(i) + " about circuits, signals and the noise in them.</p>";
      }
      body += "<p><a id=\"fig-2-1\"></a> <strong>Figure 2.1:</strong> A tall figure</p>"
              "<p><svg xmlns=\"http://www.w3.org/2000/svg\" id=\"the-figure\" width=\"300\" height=\"320\">"
              "<rect width=\"300\" height=\"320\" fill=\"#4a8\"/></svg></p>";
      for (int i = 0; i < 40; ++i) {
        body += "<p>Trailing paragraph " + QByteArray::number(i) + ".</p>";
      }
      z.add(QStringLiteral("c2.xhtml"), body + "</body></html>");
      QVERIFY(z.write(src));
      figId_ = importBook(src);
      QVERIFY(figId_ > 0);
    }
    openAndWait(figId_);
    ReaderSettings st = reader_->settings();
    st.paged = paged;
    st.columns = 1;
    st.turnStyle = QStringLiteral("none");
    reader_->setSettings(st);
    gotoAndWait(0);
    const QString visible = QStringLiteral(
        "(function(){var r=document.getElementById('the-figure').getBoundingClientRect();"
        "return r.left>=-1&&r.right<=window.innerWidth+1&&r.top>=-1&&r.bottom<=window.innerHeight+1;})()");
    // 1. Through the app, as Contents or Go to does.
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QVERIFY(reader_->goToHref(QStringLiteral("c2.xhtml#fig-2-1")));
    QVERIFY(loaded.wait(20000));
    QTest::qWait(1400);
    QVERIFY2(eval(visible).toBool(), "goToHref: figure not on screen");
    // 2. Re-pagination (a settings change) keeps it on screen.
    st.fontSize += 2;
    reader_->setSettings(st);
    QTest::qWait(600);
    QVERIFY2(eval(visible).toBool(), "after re-layout: figure not on screen");
    // 3. A link clicked in the book's own List of Figures.
    gotoAndWait(0);
    loaded.clear();
    eval(QStringLiteral("document.getElementById('lof').click(); 1"));
    QVERIFY(loaded.wait(20000));
    QTest::qWait(1400);
    QVERIFY2(eval(visible).toBool(), "in-book link: figure not on screen");
    st.paged = false;
    st.fontSize -= 2;
    reader_->setSettings(st);
  }

  void bookmarksAddJumpDelete() {
    openAndWait(longId_);
    gotoAndWait(1, 1500);
    QTest::qWait(800);
    reader_->addBookmark();
    QTRY_COMPARE_WITH_TIMEOUT(reader_->bookmarkList()->count(), 1, 5000);
    const auto bms = lib_->bookmarks(longId_);
    QCOMPARE(bms.size(), 1);
    QCOMPARE(bms.first().spineHref, QStringLiteral("OEBPS/ch2.xhtml"));
    QVERIFY(!bms.first().snippet.isEmpty());
    gotoAndWait(3);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->jumpTo(bms.first().spineHref, bms.first().charOffset);
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 1);
    QVERIFY(lib_->removeBookmark(bms.first().id));
  }

  void inBookSearchFindsAndJumps() {
    openAndWait(longId_);
    reader_->runSearch(QStringLiteral("zeitgeist"));
    QCOMPARE(reader_->searchResults()->count(), 4);
    reader_->runSearch(QStringLiteral("zeitgeist3"));
    QCOMPARE(reader_->searchResults()->count(), 1);
    reader_->runSearch(QStringLiteral("qqqzzznothing"));
    QCOMPARE(reader_->searchResults()->count(), 0);
    reader_->runSearch(QStringLiteral("zeitgeist3"));
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    emit reader_->searchResults()->itemActivated(reader_->searchResults()->item(0));
    QVERIFY(loaded.wait(20000));
    QCOMPARE(reader_->spineIndex(), 2);
    QTest::qWait(1200);
    // The hit is on screen: the marker text is within the viewport.
    const QVariant visible = eval(QStringLiteral(
        "(function(){var t=window.__zr.text();var i=t.indexOf('zeitgeist3');var s=window.__zr.state();"
        "return JSON.stringify({i:i,o:s.offset});})()"));
    const QJsonObject o = QJsonDocument::fromJson(visible.toString().toUtf8()).object();
    const int idx = o.value(QStringLiteral("i")).toInt();
    const int off = o.value(QStringLiteral("o")).toInt();
    QVERIFY2(idx >= off && idx - off < 3000, qPrintable(QStringLiteral("hit %1 top %2").arg(idx).arg(off)));
  }

  void settingsApplyToThePage() {
    openAndWait(longId_);
    gotoAndWait(0);
    ReaderSettings s = reader_->settings();
    s.themeId = QStringLiteral("dark");
    s.fontSize = 30;
    reader_->setSettings(s);
    QTest::qWait(500);
    const QString bg = eval(QStringLiteral("getComputedStyle(document.body).backgroundColor")).toString();
    QCOMPARE(bg, QStringLiteral("rgb(27, 22, 18)"));  // #1B1612
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).fontSize")).toString(), QStringLiteral("30px"));
    s.themeId = QStringLiteral("light");
    s.fontSize = 19;
    reader_->setSettings(s);
    QTest::qWait(300);
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).backgroundColor")).toString(),
             QStringLiteral("rgb(251, 248, 240)"));  // #FBF8F0
  }

  // ================= polish: helpers =================
 public:
  // Runs with MathJax unavailable (the CSS fallback), restoring the environment afterwards.
  struct NoMathJax {
    QTemporaryDir empty;
    QByteArray old;
    bool had;
    NoMathJax() : had(qEnvironmentVariableIsSet("ZREADER_MATHJAX_DIR")), old(qgetenv("ZREADER_MATHJAX_DIR")) {
      qputenv("ZREADER_MATHJAX_DIR", empty.path().toUtf8());
    }
    ~NoMathJax() {
      if (had) {
        qputenv("ZREADER_MATHJAX_DIR", old);
      } else {
        qunsetenv("ZREADER_MATHJAX_DIR");
      }
    }
  };

 private:
  QJsonObject evalJson(const QString& js) {
    return QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(") + js + QLatin1Char(')')).toString().toUtf8()).object();
  }
  QJsonObject pageState() { return evalJson(QStringLiteral("window.__zr.state()")); }
  void key(Qt::Key k, Qt::KeyboardModifiers m = Qt::NoModifier) {
    QTest::keyClick(reader_->webView(), k, m);
    QTest::qWait(450);
  }
  void setPaged(bool paged, int columns = 1) {
    ReaderSettings st = reader_->settings();
    st.paged = paged;
    st.columns = columns;
    reader_->setSettings(st);
    QTest::qWait(600);
  }
  bool waitMath(const QString& want = QStringLiteral("ok"), int ms = 40000) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
      const QString s = eval(QStringLiteral("window.__zr.mathState()")).toString();
      if (s.startsWith(want)) {
        return true;
      }
      if (s.startsWith(QStringLiteral("failed"))) {
        qWarning() << "MathJax state:" << s;
        return false;
      }
      QTest::qWait(100);
    }
    return false;
  }

 private slots:
  // ================= stacked sub/sup =================

  void stackedSubSupPairsSitOnTopOfEachOther() {
    openAndWait(subsupId_);
    ReaderSettings st = reader_->settings();
    st.paged = false;
    st.publisherStyles = false;
    reader_->setSettings(st);
    gotoAndWait(0);
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){function R(e){var r=document.createRange();r.selectNodeContents(e);return r.getBoundingClientRect();}"
        "var p=document.getElementById('stackcmp');var ws=p.querySelectorAll('.zr-ss'),pairs=[];"
        "for(var i=0;i<ws.length;i++){var a=R(ws[i].querySelector('sup')),b=R(ws[i].querySelector('sub'));"
        "pairs.push({supLeft:a.left,subLeft:b.left,supTop:a.top,subTop:b.top,supBottom:a.bottom,subBottom:b.bottom,"
        "supFirst:ws[i].firstElementChild.localName==='sup'});}"
        "var lone=p.querySelector('sup:not(.zr-ss > sup)'),lsub=p.querySelector('sub:not(.zr-ss > sub)');"
        "return {n:ws.length,pairs:pairs,loneSupTop:R(lone).top,loneSubTop:R(lsub).top,"
        "manyWrapped:document.querySelectorAll('#many .zr-ss').length};})()"));
    QCOMPARE(o.value(QStringLiteral("n")).toInt(), 2);
    QVERIFY(o.value(QStringLiteral("manyWrapped")).toInt() >= 10);
    const QJsonArray pairs = o.value(QStringLiteral("pairs")).toArray();
    for (const QJsonValue& v : pairs) {
      const QJsonObject p = v.toObject();
      QVERIFY2(qAbs(p.value(QStringLiteral("supLeft")).toDouble() - p.value(QStringLiteral("subLeft")).toDouble()) < 1.0,
               "sub starts under the sup");
      QVERIFY2(p.value(QStringLiteral("subTop")).toDouble() > p.value(QStringLiteral("supTop")).toDouble() + 3, "sub is below sup");
      QVERIFY2(p.value(QStringLiteral("subTop")).toDouble() - p.value(QStringLiteral("supTop")).toDouble() >= 8.0,
               qPrintable(QStringLiteral("scripts too close (content boxes overlap by design; ink must not): sup %1..%2 sub %3..%4")
                              .arg(p.value(QStringLiteral("supTop")).toDouble()).arg(p.value(QStringLiteral("supBottom")).toDouble())
                              .arg(p.value(QStringLiteral("subTop")).toDouble()).arg(p.value(QStringLiteral("subBottom")).toDouble())));
      // Same vertical places as the lone scripts on the same line.
      QVERIFY2(qAbs(p.value(QStringLiteral("supTop")).toDouble() - o.value(QStringLiteral("loneSupTop")).toDouble()) < 2.0, "sup level");
      QVERIFY2(qAbs(p.value(QStringLiteral("subTop")).toDouble() - o.value(QStringLiteral("loneSubTop")).toDouble()) < 2.0, "sub level");
    }
    // Both orders were seen: c<sub><sup> (sub first in the DOM) and d<sup><sub> (sup first), and both end up sup over sub.
    QVERIFY(pairs.at(0).toObject().value(QStringLiteral("supFirst")).toBool() !=
            pairs.at(1).toObject().value(QStringLiteral("supFirst")).toBool());
  }

  void stackedSubSupKeepsTheTextAndTheBooksOwnStyles() {
    openAndWait(subsupId_);
    for (int chapter : {0, 2}) {
      gotoAndWait(chapter);
      QByteArray bytes;
      QVERIFY(reader_->book()->readEntry(reader_->book()->spine().at(chapter).href, &bytes));
      const QString expected = htmlToText(bytes);
      const QString actual = eval(QStringLiteral("window.__zr.text()")).toString();
      QVERIFY2(actual == expected, qPrintable(QStringLiteral("chapter %1 text differs").arg(chapter)));
    }
    // Book-styled chapter (0.6em, vertical-align): the pair is stacked too, and the book's size is kept.
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){var w=document.querySelector('#pub .zr-ss');if(!w)return {stacked:false};"
        "function R(e){var r=document.createRange();r.selectNodeContents(e);return r.getBoundingClientRect();}"
        "var a=R(w.querySelector('sup')),b=R(w.querySelector('sub'));"
        "var c=getComputedStyle(w.querySelector('sup')),p=getComputedStyle(w);"
        "return {stacked:true,below:b.top>a.top+2,left:Math.abs(a.left-b.left)<1,ratio:parseFloat(c.fontSize)/parseFloat(p.fontSize)};})()"));
    QVERIFY2(o.value(QStringLiteral("stacked")).toBool(), "book-styled pair is wrapped");
    QVERIFY(o.value(QStringLiteral("below")).toBool());
    QVERIFY(o.value(QStringLiteral("left")).toBool());
    QVERIFY2(qAbs(o.value(QStringLiteral("ratio")).toDouble() - 0.6) < 0.01, "the book's own size is kept");
  }

  void eeBookRealPairsStackAndOffsetsHold() {
    const QString path = QDir::home().filePath(QStringLiteral("GITHUB/sbj-ee/PUBLIC/EE_Ref/EE-Book.epub"));
    if (!QFileInfo::exists(path)) {
      QSKIP("EE-Book.epub is not on this machine");
    }
    const qint64 id = importBook(path);
    QVERIFY(id > 0);
    openAndWait(id);
    ReaderSettings st = reader_->settings();
    st.paged = false;
    st.publisherStyles = true;  // EE-Book styles sub/sup itself
    reader_->setSettings(st);
    int chapter = -1;
    for (int i = 0; i < reader_->spineCount(); ++i) {
      if (reader_->book()->spine().at(i).href.endsWith(QStringLiteral("ch004.xhtml"))) {
        chapter = i;
      }
    }
    QVERIFY(chapter >= 0);
    gotoAndWait(chapter);
    QByteArray bytes;
    QVERIFY(reader_->book()->readEntry(reader_->book()->spine().at(chapter).href, &bytes));
    const int expectedPairs = bytes.count("</sub><sup") + bytes.count("</sup><sub");
    QVERIFY(expectedPairs > 5);
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){function R(e){var r=document.createRange();r.selectNodeContents(e);return r.getBoundingClientRect();}"
        "var ws=document.querySelectorAll('.zr-ss'),ok=0;for(var i=0;i<ws.length;i++){"
        "var a=R(ws[i].querySelector('sup')),b=R(ws[i].querySelector('sub'));"
        "if(Math.abs(a.left-b.left)<1.5&&b.top>a.top+1)ok++;}return {n:ws.length,ok:ok};})()"));
    qInfo() << "EE-Book ch004: stacked pairs" << o.value(QStringLiteral("n")).toInt() << "of expected" << expectedPairs;
    QVERIFY(qAbs(o.value(QStringLiteral("n")).toInt() - expectedPairs) <= 3);
    QCOMPARE(o.value(QStringLiteral("ok")).toInt(), o.value(QStringLiteral("n")).toInt());
    QVERIFY(eval(QStringLiteral("window.__zr.text()")).toString() == htmlToText(bytes));
    st.publisherStyles = false;
    reader_->setSettings(st);
    QVERIFY(lib_->removeBook(id));
  }

  // ================= MathJax =================

  void mathChapterIsTypesetByMathJax() {
    QVERIFY2(!mathJaxScriptPath().isEmpty(), "bundled MathJax not found");
    openAndWait(subsupId_);
    gotoAndWait(1);
    QVERIFY(reader_->schemeHandler()->chapterHasMath(QStringLiteral("OEBPS/ch2.xhtml")));
    QVERIFY2(waitMath(), "MathJax finished");
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){return {math:document.querySelectorAll('math:not(mjx-container math)').length,mjx:document.querySelectorAll('mjx-container').length,"
        "svg:document.querySelectorAll('mjx-container svg').length,hidden:document.querySelectorAll('math[data-zr-mj]').length,"
        "blockDisplay:document.querySelectorAll('#blockmath mjx-container[display=\"true\"]').length,"
        "inlineDisplay:document.querySelectorAll('#inlinemath mjx-container[display=\"true\"]').length,"
        "inlineMjx:document.querySelectorAll('#inlinemath mjx-container').length,"
        "blockRectW:document.querySelector('#blockmath mjx-container').getBoundingClientRect().width,"
        "assistive:document.querySelectorAll('mjx-assistive-mml').length,blockCentred:getComputedStyle(document.querySelector('#blockmath mjx-container')).display,"
        "globalPage:(typeof window.MathJax),state:window.__zr.mathState()};})()"));
    qInfo() << "MathJax probe:" << o;
    QVERIFY(o.value(QStringLiteral("math")).toInt() >= 8);
    QCOMPARE(o.value(QStringLiteral("mjx")).toInt(), o.value(QStringLiteral("math")).toInt());
    QVERIFY(o.value(QStringLiteral("svg")).toInt() >= o.value(QStringLiteral("math")).toInt());
    QCOMPARE(o.value(QStringLiteral("hidden")).toInt(), o.value(QStringLiteral("math")).toInt());
    QVERIFY(o.value(QStringLiteral("blockDisplay")).toInt() >= 1);  // display math stays display
    QCOMPARE(o.value(QStringLiteral("inlineDisplay")).toInt(), 0);  // inline math stays inline
    QVERIFY(o.value(QStringLiteral("inlineMjx")).toInt() >= 1);
    QVERIFY(o.value(QStringLiteral("blockRectW")).toDouble() > 20);
    QCOMPARE(eval(QStringLiteral("document.querySelectorAll('#pandocblock mjx-container[display=\"true\"] svg').length")).toInt(), 1);
    QCOMPARE(eval(QStringLiteral("document.querySelectorAll('#pandoc mjx-container:not([display]) svg').length")).toInt(), 1);
    QCOMPARE(o.value(QStringLiteral("assistive")).toInt(), 0);  // no duplicate MathML text next to the originals
    // Book scripts stay off: the page world has no MathJax; ours has it.
    QCOMPARE(reader_->page()->settings()->testAttribute(QWebEngineSettings::JavascriptEnabled), false);
  }

  void mathTextOffsetsAreStableWithMathJax() {
    openAndWait(subsupId_);
    // Before: with the CSS fallback only.
    QString before;
    {
      NoMathJax off;
      gotoAndWait(0);
      gotoAndWait(1);
      before = eval(QStringLiteral("window.__zr.text()")).toString();
      QCOMPARE(eval(QStringLiteral("document.querySelectorAll('mjx-container').length")).toInt(), 0);
    }
    gotoAndWait(0);
    gotoAndWait(1);
    QVERIFY(waitMath());
    const QString after = eval(QStringLiteral("window.__zr.text()")).toString();
    QByteArray bytes;
    QVERIFY(reader_->book()->readEntry(reader_->book()->spine().at(1).href, &bytes));
    QVERIFY2(after == before, "text is identical with and without MathJax");
    QVERIFY2(after == htmlToText(bytes), "and equals core's extraction");
    QVERIFY(after.contains(QStringLiteral("After the equation.")));
    // Offsets map to the same place: scrolling to the offset of a later paragraph and back.
    const int idx = after.indexOf(QStringLiteral("After the equation."));
    const QJsonObject r = evalJson(QStringLiteral("(function(){window.__zr.scrollToOffset(%1);return window.__zr.state();})()").arg(idx));
    QVERIFY(r.value(QStringLiteral("offset")).toInt() <= idx);
  }

  void noMathChapterDoesNotLoadMathJax() {
    openAndWait(subsupId_);
    gotoAndWait(0);
    QVERIFY(!reader_->schemeHandler()->chapterHasMath(QStringLiteral("OEBPS/ch1.xhtml")));
    QCOMPARE(reader_->mathState(), QStringLiteral("none"));
    QCOMPARE(eval(QStringLiteral("typeof window.MathJax")).toString(), QStringLiteral("undefined"));
    QCOMPARE(eval(QStringLiteral("window.__zr.mathState()")).toString(), QStringLiteral("none"));
    QCOMPARE(eval(QStringLiteral("document.getElementById('zr-mjx-style')===null")).toBool(), true);
    // A long book chapter without math too.
    openAndWait(longId_);
    QCOMPARE(eval(QStringLiteral("typeof window.MathJax")).toString(), QStringLiteral("undefined"));
  }

  void mathJaxSvgFollowsTheThemeColour() {
    openAndWait(subsupId_);
    gotoAndWait(1);
    QVERIFY(waitMath());
    QString colours[2];
    int i = 0;
    for (const QString& theme : {QStringLiteral("light"), QStringLiteral("dark")}) {
      ReaderSettings st = reader_->settings();
      st.themeId = theme;
      reader_->setSettings(st);
      QTest::qWait(500);
      const QJsonObject o = evalJson(QStringLiteral(
          "(function(){var g=document.querySelector('#blockmath mjx-container svg g[fill=\"currentColor\"], #blockmath mjx-container svg [fill=\"currentColor\"]');"
          "var p=document.querySelector('#blockmath mjx-container svg path');"
          "return {fill:g?getComputedStyle(g).fill:'none',pathFill:p?getComputedStyle(p).fill:'none',body:getComputedStyle(document.body).color,"
          "typeset:document.querySelectorAll('mjx-container svg').length};})()"));
      QVERIFY(o.value(QStringLiteral("typeset")).toInt() >= 8);  // still typeset: no re-typeset needed
      QCOMPARE(o.value(QStringLiteral("fill")).toString(), o.value(QStringLiteral("body")).toString());
      colours[i++] = o.value(QStringLiteral("body")).toString();
    }
    QVERIFY(colours[0] != colours[1]);
    ReaderSettings st = reader_->settings();
    st.themeId = QStringLiteral("light");
    reader_->setSettings(st);
  }

  void mathFallsBackToCssWhenTheAssetIsMissing() {
    NoMathJax off;
    openAndWait(subsupId_);
    gotoAndWait(0);
    gotoAndWait(1);
    QCOMPARE(reader_->mathState(), QStringLiteral("unavailable"));
    QTest::qWait(500);
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){var m=document.querySelector('#blockmath math'),f=m.querySelector('mfrac');"
        "var a=f.children[0].getBoundingClientRect(),b=f.children[1].getBoundingClientRect();"
        "return {mjx:document.querySelectorAll('mjx-container').length,w:m.getBoundingClientRect().width,stacked:b.top>=a.bottom-1,"
        "marked:document.querySelectorAll('math[data-zr-mj]').length};})()"));
    QCOMPARE(o.value(QStringLiteral("mjx")).toInt(), 0);
    QCOMPARE(o.value(QStringLiteral("marked")).toInt(), 0);
    QVERIFY(o.value(QStringLiteral("w")).toDouble() > 20);
    QVERIFY(o.value(QStringLiteral("stacked")).toBool());
  }

  void mathFallsBackWhenMathJaxThrows() {
    openAndWait(subsupId_);
    gotoAndWait(1);
    QVERIFY(waitMath());
    // A pristine page where typesetting is asked for again after MathJax is broken: the originals stay visible.
    const QJsonObject o = evalJson(QStringLiteral(
        "(function(){var m=document.querySelector('#blockmath math');return {vis:m.hasAttribute('data-zr-mj'),state:window.__zr.mathState()};})()"));
    QVERIFY(o.value(QStringLiteral("vis")).toBool());
    // Break mathml2svg, reload the chapter without MathJax in the page, typeset: the state reports the failure and
    // nothing is hidden.
    gotoAndWait(0);
    gotoAndWait(1);
    QVERIFY(waitMath());
    QCOMPARE(eval(QStringLiteral(
                      "(function(){var ms=document.querySelectorAll('math');for(var i=0;i<ms.length;i++){ms[i].removeAttribute('data-zr-mj');}"
                      "var cs=document.querySelectorAll('mjx-container');for(var j=0;j<cs.length;j++){cs[j].remove();}"
                      "MathJax.mathml2svg=function(){throw new Error('boom');};window.__zr.typesetMath();return 1;})()")).toInt(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(eval(QStringLiteral("window.__zr.mathState()")).toString().startsWith(QStringLiteral("failed")), 10000);
    QCOMPARE(eval(QStringLiteral("document.querySelectorAll('math[data-zr-mj]').length")).toInt(), 0);
    QVERIFY(eval(QStringLiteral("document.querySelector('#blockmath math').getBoundingClientRect().width")).toDouble() > 20);
  }

  // ================= paged mode =================

  void pagedModeTurnsPagesWithTheKeys() {
    openAndWait(longId_);
    setPaged(true, 1);
    gotoAndWait(1);
    QJsonObject s = pageState();
    QVERIFY(s.value(QStringLiteral("paged")).toBool());
    const int pages = s.value(QStringLiteral("pages")).toInt();
    QVERIFY2(pages >= 3, qPrintable(QString::number(pages)));
    QCOMPARE(s.value(QStringLiteral("page")).toInt(), 0);
    QCOMPARE(reader_->pageCount(), pages);
    QVERIFY2(reader_->positionText().contains(QStringLiteral("Page 1 of %1").arg(pages)), qPrintable(reader_->positionText()));
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.documentElement).overflowY")).toString(), QStringLiteral("hidden"));
    const qint64 o0 = reader_->currentOffset();
    key(Qt::Key_Right);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 1);
    QVERIFY(reader_->currentOffset() > o0);
    QVERIFY(reader_->positionText().contains(QStringLiteral("Page 2 of")));
    key(Qt::Key_Space);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 2);
    key(Qt::Key_Space, Qt::ShiftModifier);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 1);
    key(Qt::Key_PageDown);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 2);
    key(Qt::Key_PageUp);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 1);
    key(Qt::Key_Left);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 0);
    key(Qt::Key_End);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), pages - 1);
    key(Qt::Key_Home);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), 0);
    // Exactly one page is on screen: the scroll position is a whole number of pages.
    const QJsonObject g = evalJson(QStringLiteral(
        "(function(){var se=document.scrollingElement;return {sx:window.scrollX,w:window.innerWidth,sw:se.scrollWidth,h:document.body.getBoundingClientRect().height,ih:window.innerHeight};})()"));
    QCOMPARE(int(g.value(QStringLiteral("sx")).toDouble()) % int(g.value(QStringLiteral("w")).toDouble()), 0);
    QVERIFY(g.value(QStringLiteral("h")).toDouble() <= g.value(QStringLiteral("ih")).toDouble() + 1);
    setPaged(false);
  }

  void pagedModeCrossesChapterBoundaries() {
    openAndWait(longId_);
    setPaged(true, 1);
    gotoAndWait(0);
    key(Qt::Key_End);
    QJsonObject s = pageState();
    QVERIFY(s.value(QStringLiteral("atBottom")).toBool());
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    key(Qt::Key_Right);  // end of chapter 1 -> chapter 2, first page
    QVERIFY(loaded.count() > 0 || loaded.wait(20000));
    QTest::qWait(900);
    QCOMPARE(reader_->spineIndex(), 1);
    s = pageState();
    QCOMPARE(s.value(QStringLiteral("page")).toInt(), 0);
    loaded.clear();
    key(Qt::Key_Left);  // start of chapter 2 -> last page of chapter 1
    QVERIFY(loaded.count() > 0 || loaded.wait(20000));
    QTest::qWait(1200);
    QCOMPARE(reader_->spineIndex(), 0);
    s = pageState();
    QVERIFY2(s.value(QStringLiteral("page")).toInt() == s.value(QStringLiteral("pages")).toInt() - 1 &&
                 s.value(QStringLiteral("pages")).toInt() > 1,
             qPrintable(QStringLiteral("page %1 of %2").arg(s.value(QStringLiteral("page")).toInt()).arg(s.value(QStringLiteral("pages")).toInt())));
    setPaged(false);
  }

  void pagedPositionRestoresIntoTheRightPage_data() {
    QTest::addColumn<int>("columns");
    QTest::newRow("one page") << 1;
    QTest::newRow("two pages") << 2;
  }
  void pagedPositionRestoresIntoTheRightPage() {
    QFETCH(int, columns);
    openAndWait(longId_);
    setPaged(true, columns);
    gotoAndWait(2);
    key(Qt::Key_PageDown);
    key(Qt::Key_PageDown);
    const QJsonObject before = pageState();
    const int page = before.value(QStringLiteral("page")).toInt();
    QVERIFY(page >= 2);
    const qint64 offset = before.value(QStringLiteral("offset")).toVariant().toLongLong();
    QTest::qWait(1800);
    reader_->closeBook();
    const auto saved = lib_->readingState(longId_);
    QVERIFY(saved.has_value());
    QCOMPARE(saved->spineHref, QStringLiteral("OEBPS/ch3.xhtml"));
    QVERIFY2(qAbs(saved->charOffset - offset) < 400, qPrintable(QStringLiteral("saved %1 vs %2").arg(saved->charOffset).arg(offset)));
    openAndWait(longId_);
    QTest::qWait(900);
    const QJsonObject after = pageState();
    QVERIFY2(after.value(QStringLiteral("page")).toInt() == page,
             qPrintable(QStringLiteral("page before %1 after %2; offset before %3 saved %4 after %5 pages %6")
                            .arg(page).arg(after.value(QStringLiteral("page")).toInt()).arg(offset).arg(saved->charOffset)
                            .arg(after.value(QStringLiteral("offset")).toVariant().toLongLong()).arg(after.value(QStringLiteral("pages")).toInt())));
    // The same position works in continuous mode too (offset is mode independent).
    setPaged(false);
    QTest::qWait(500);
    const qint64 cont = pageState().value(QStringLiteral("offset")).toVariant().toLongLong();
    QVERIFY2(qAbs(cont - offset) < 600, qPrintable(QStringLiteral("continuous %1 vs paged %2").arg(cont).arg(offset)));
    setPaged(true, columns);
    QTest::qWait(500);
    QCOMPARE(pageState().value(QStringLiteral("page")).toInt(), page);
    setPaged(false);
  }

  void pagedModeRepaginatesOnResizeAndFontSizeKeepingPosition() {
    openAndWait(longId_);
    setPaged(true, 1);
    gotoAndWait(1);
    key(Qt::Key_PageDown);
    key(Qt::Key_PageDown);
    key(Qt::Key_PageDown);
    const QJsonObject before = pageState();
    const qint64 offset = before.value(QStringLiteral("offset")).toVariant().toLongLong();
    const int pages = before.value(QStringLiteral("pages")).toInt();
    QVERIFY(offset > 500);
    auto holds = [&](const char* what) {
      const QJsonObject s = pageState();
      const qint64 now = s.value(QStringLiteral("offset")).toVariant().toLongLong();
      QVERIFY2(now <= offset + 40 && offset - now < 3500,
               qPrintable(QStringLiteral("%1: page top %2, wanted around %3").arg(QLatin1String(what)).arg(now).arg(offset)));
    };
    ReaderSettings st = reader_->settings();
    st.fontSize = 30;
    reader_->setSettings(st);
    QTest::qWait(900);
    QVERIFY2(pageState().value(QStringLiteral("pages")).toInt() > pages, "bigger text means more pages");
    holds("font size 30");
    st.fontSize = 14;
    reader_->setSettings(st);
    QTest::qWait(900);
    QVERIFY2(pageState().value(QStringLiteral("pages")).toInt() < pages, "smaller text means fewer pages");
    holds("font size 14");
    st.fontSize = 19;
    reader_->setSettings(st);
    QTest::qWait(900);
    const QSize old = reader_->size();
    reader_->resize(760, 560);
    QTest::qWait(1200);
    holds("resize");
    reader_->resize(old);
    QTest::qWait(1200);
    holds("resize back");
    setPaged(false);
  }

  void twoPageSpreadHasTwoColumns() {
    openAndWait(longId_);
    setPaged(true, 1);
    gotoAndWait(1);
    const int onePages = pageState().value(QStringLiteral("pages")).toInt();
    setPaged(true, 2);
    const QJsonObject s = pageState();
    qInfo() << "one-column pages" << onePages << "two-column state" << s << evalJson(QStringLiteral(
        "(function(){var b=getComputedStyle(document.body);return {cc:b.columnCount,cw:b.columnWidth,gap:b.columnGap,sw:document.scrollingElement.scrollWidth,iw:window.innerWidth,bw:document.body.getBoundingClientRect().width};})()"));
    QVERIFY2(s.value(QStringLiteral("pages")).toInt() < onePages, "two pages per spread halves the number of turns");
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).columnCount")).toString(), QStringLiteral("2"));
    setPaged(false);
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).columnCount")).toString(), QStringLiteral("auto"));
  }

  void pagedColumnAlignmentAndScrollOffsetHoldOnEveryPage() {
    openAndWait(longId_);
    gotoAndWait(1);
    const QSize origSize = reader_->size();

    auto checkAlignment = [&](const char* label, int cols, int margin, int fontSize, QSize winSize) {
      reader_->resize(winSize);
      ReaderSettings st = reader_->settings();
      st.paged = true;
      st.columns = cols;
      st.margin = margin;
      st.fontSize = fontSize;
      st.turnStyle = QStringLiteral("none");
      reader_->setSettings(st);
      QTest::qWait(600);

      const QJsonObject init = pageState();
      const int pages = init.value(QStringLiteral("pages")).toInt();
      QVERIFY2(pages >= 2, qPrintable(QStringLiteral("%1: expected >= 2 pages, got %2").arg(label).arg(pages)));

      const int padPct = cols == 2 ? std::min(6, std::max(3, margin)) : std::max(3, margin);

      // Check first, second, and last page (plus wait past snapTimer on the last page).
      const QList<int> toCheck = pages > 2 ? QList<int>{0, 1, pages - 1} : QList<int>{0, pages - 1};
      for (int p : toCheck) {
        eval(QStringLiteral("JSON.stringify(window.__zr.gotoPage(%1))").arg(p));
        QTest::qWait(p == pages - 1 ? 350 : 200);

        const QJsonObject m = evalJson(QStringLiteral(R"JS((function(){
          var se = document.scrollingElement || document.documentElement;
          var W = window.innerWidth;
          var ps = [];
          Array.from(document.querySelectorAll('p')).forEach(function(el){
            Array.from(el.getClientRects()).forEach(function(r){
              if (r.width > 1 && r.right > 1 && r.left < W - 1) {
                ps.push({l: r.left, r: r.right, w: r.width});
              }
            });
          });
          return {
            st: window.__zr.state(),
            W: W,
            sw: se.scrollWidth,
            sx: window.scrollX,
            pCount: ps.length,
            minL: ps.length ? Math.min.apply(null, ps.map(function(x){ return x.l; })) : -1,
            maxR: ps.length ? Math.max.apply(null, ps.map(function(x){ return x.r; })) : -1
          };
        })())JS"));

        const QJsonObject stObj = m.value(QStringLiteral("st")).toObject();
        const int W = m.value(QStringLiteral("W")).toInt();
        const int sw = m.value(QStringLiteral("sw")).toInt();
        const double sx = m.value(QStringLiteral("sx")).toDouble();
        const double padPx = W * padPct / 100.0;

        QVERIFY2(stObj.value(QStringLiteral("page")).toInt() == p,
                 qPrintable(QStringLiteral("%1 p=%2: reported page %3 of %4")
                                .arg(label).arg(p).arg(stObj.value(QStringLiteral("page")).toInt()).arg(pages)));
        QVERIFY2(std::abs(sx - p * W) <= 1.5,
                 qPrintable(QStringLiteral("%1 p=%2: scrollX=%3 expected %4 (sw=%5 W=%6)")
                                .arg(label).arg(p).arg(sx).arg(p * W).arg(sw).arg(W)));
        QVERIFY2(sw >= pages * W - 1,
                 qPrintable(QStringLiteral("%1 p=%2: scrollWidth=%3 < pages*W=%4").arg(label).arg(p).arg(sw).arg(pages * W)));

        if (m.value(QStringLiteral("pCount")).toInt() > 0) {
          const double minL = m.value(QStringLiteral("minL")).toDouble();
          const double maxR = m.value(QStringLiteral("maxR")).toDouble();
          QVERIFY2(std::abs(minL - padPx) <= 2.5,
                   qPrintable(QStringLiteral("%1 p=%2: left=%3 expected ~%4 (W=%5)").arg(label).arg(p).arg(minL).arg(padPx).arg(W)));
          QVERIFY2(maxR <= W - padPx + 2.5,
                   qPrintable(QStringLiteral("%1 p=%2: right=%3 exceeds W-pad=%4 (W=%5)").arg(label).arg(p).arg(maxR).arg(W - padPx).arg(W)));
        }
      }
    };

    checkAlignment("1col_1024_m14_f19", 1, 14, 19, QSize(1024, 820));
    checkAlignment("1col_1024_m14_f24", 1, 14, 24, QSize(1024, 820));
    checkAlignment("1col_760_m6_f19",   1, 6,  19, QSize(760,  560));
    checkAlignment("2col_1024_m14_f19", 2, 14, 19, QSize(1024, 820));

    // Hostile book CSS on html/body must not skew paged column stride or alignment.
    eval(QStringLiteral(R"JS((function(){
      var s = document.createElement('style');
      s.id = 'test-hostile-book-css';
      s.textContent = 'html { margin: 24px; padding: 32px; } body { min-width: 1400px; border: 12px solid red; column-width: 200px; }';
      document.head.appendChild(s);
    })())JS"));
    QTest::qWait(200);
    checkAlignment("hostile_book_css", 1, 14, 19, QSize(1024, 820));
    eval(QStringLiteral("var el = document.getElementById('test-hostile-book-css'); if (el) el.remove();"));

    // Returning to continuous mode removes the page tail so there is no horizontal overflow.
    setPaged(false);
    QTest::qWait(300);
    const QJsonObject cont = evalJson(QStringLiteral(
        "(function(){var t=document.getElementById('zr-page-tail');return {sw:document.scrollingElement.scrollWidth,iw:window.innerWidth,tailDisp:t?t.style.display:'none'};})()"));
    QCOMPARE(cont.value(QStringLiteral("tailDisp")).toString(), QStringLiteral("none"));
    QVERIFY2(cont.value(QStringLiteral("sw")).toInt() <= cont.value(QStringLiteral("iw")).toInt() + 1,
             qPrintable(QStringLiteral("continuous scrollWidth=%1 > innerWidth=%2")
                            .arg(cont.value(QStringLiteral("sw")).toInt())
                            .arg(cont.value(QStringLiteral("iw")).toInt())));

    reader_->resize(origSize);
  }

  // ================= font picker =================

  void chosenFontFamilyHeadsTheFallbackStack() {
    openAndWait(longId_);
    gotoAndWait(0);
    ReaderSettings st = reader_->settings();
    for (const QString& fam : {QStringLiteral("DejaVu Sans"), QStringLiteral("Monospace"), QStringLiteral("Serif")}) {
      st.fontFamily = fam;
      reader_->setSettings(st);
      QTest::qWait(300);
      const QString ff = eval(QStringLiteral("getComputedStyle(document.body).fontFamily")).toString();
      QVERIFY2(ff.startsWith(fam.contains(QLatin1Char(' ')) ? QLatin1Char('"') + fam : fam, Qt::CaseInsensitive),
               qPrintable(fam + " -> " + ff));
      QVERIFY2(ff.contains(QStringLiteral("Noto Sans Math")) || ff.contains(QStringLiteral("DejaVu")), qPrintable(ff));  // per-glyph fallbacks
    }
    st.fontFamily = QStringLiteral("Serif");
    reader_->setSettings(st);
  }

  // ================= font picker dialog =================

  void fontPickerListsGenericsFirstThenProportionalFamilies() {
    const QStringList choices = AppearanceDialog::fontChoices();
    QVERIFY(choices.size() > 4);
    QCOMPARE(choices.mid(0, 3), (QStringList{QStringLiteral("Serif"), QStringLiteral("Sans-serif"), QStringLiteral("Monospace")}));
    for (const QString& f : choices.mid(3)) {
      QVERIFY2(!QFontDatabase::isFixedPitch(f), qPrintable(f + " is monospaced"));
    }
#ifdef Q_OS_MACOS
    QVERIFY(choices.contains(QStringLiteral("Georgia")));  // ships with macOS
#else
    QVERIFY(choices.contains(QStringLiteral("DejaVu Sans")) || choices.contains(QStringLiteral("Noto Serif")));
#endif
    AppearanceDialog dlg(ReaderSettings{});
    QCOMPARE(dlg.fontCombo()->itemText(0), QStringLiteral("Serif"));
    QCOMPARE(dlg.fontCombo()->itemText(2), QStringLiteral("Monospace"));
    QVERIFY(dlg.fontCombo()->count() >= choices.size());
  }

  void fontPickerAppliesAndRemembersFamilySizeAndPaging() {
    QTemporaryDir d;
    ReaderSettings start;
    AppearanceDialog dlg(start);
    QSignalSpy changed(&dlg, &AppearanceDialog::settingsChanged);
    const QString fam = AppearanceDialog::fontChoices().contains(QStringLiteral("DejaVu Sans")) ? QStringLiteral("DejaVu Sans")
                                                                                              : AppearanceDialog::fontChoices().at(3);
    dlg.fontCombo()->setCurrentIndex(dlg.fontCombo()->findData(fam));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(qvariant_cast<ReaderSettings>(changed.last().at(0)).fontFamily, fam);
    dlg.sizeSpin()->setValue(27);
    QCOMPARE(qvariant_cast<ReaderSettings>(changed.last().at(0)).fontSize, 27);
    QVERIFY(!dlg.columnsCombo()->isEnabled());
    dlg.pagedCheck()->setChecked(true);
    QVERIFY(dlg.columnsCombo()->isEnabled());
    dlg.columnsCombo()->setCurrentIndex(1);
    const ReaderSettings s = qvariant_cast<ReaderSettings>(changed.last().at(0));
    QVERIFY(s.paged);
    QCOMPARE(s.columns, 2);
    QCOMPARE(s.fontFamily, fam);
    QCOMPARE(s.fontSize, 27);
    // Remembered in QSettings.
    QSettings ini(d.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    s.save(ini);
    ini.sync();
    QSettings again(d.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    const ReaderSettings r = ReaderSettings::load(again);
    QCOMPARE(r.fontFamily, fam);
    QCOMPARE(r.fontSize, 27);
    QVERIFY(r.paged);
    QCOMPARE(r.columns, 2);
    // A new dialog shows the remembered choice.
    AppearanceDialog dlg2(r);
    QCOMPARE(dlg2.fontCombo()->currentData().toString(), fam);
    QVERIFY(dlg2.pagedCheck()->isChecked());
    QCOMPARE(dlg2.columnsCombo()->currentData().toInt(), 2);
    QCOMPARE(dlg2.settings(), r);
  }

  // ================= in-book search rows =================

  void searchRowsSizeToTheirWrappedText() {
    openAndWait(longId_);
    reader_->showPanel(2);
    reader_->runSearch(QStringLiteral("zeitgeist"));
    QListWidget* list = reader_->searchResults();
    QCOMPARE(list->count(), 4);
    QTest::qWait(300);
    const QFontMetrics fm(list->font());
    auto check = [&](const char* when) {
      const int w = list->viewport()->width();
      for (int i = 0; i < list->count(); ++i) {
        QTextDocument doc;
        doc.setDefaultFont(list->font());
        doc.setHtml(list->item(i)->text());
        doc.setDocumentMargin(4);
        doc.setTextWidth(w);
        const int need = int(std::ceil(doc.size().height()));
        const int rowH = list->visualItemRect(list->item(i)).height();
        QVERIFY2(rowH >= need + 4, qPrintable(QStringLiteral("%1: row %2 is %3 px, its wrapped text needs %4 (+padding), width %5")
                                                   .arg(QLatin1String(when)).arg(i).arg(rowH).arg(need).arg(w)));
        QVERIFY2(need >= 2 * fm.height(), "the row has a title and at least one snippet line");
        if (i > 0) {  // rows do not overlap
          QVERIFY(list->visualItemRect(list->item(i)).top() >= list->visualItemRect(list->item(i - 1)).bottom() - 1);
        }
      }
    };
    check("normal width");
    // A narrower panel wraps more and the rows grow with it.
    const int before = list->visualItemRect(list->item(0)).height();
    QSplitter* sp = list->window()->findChild<QSplitter*>();
    QVERIFY(sp);
    const QList<int> sizes = sp->sizes();
    sp->setSizes({sizes.at(0) + sizes.at(1) - 260, 260});
    QTest::qWait(500);
    check("narrow panel");
    QVERIFY2(list->visualItemRect(list->item(0)).height() >= before, "narrower panel: row is not shorter");
    sp->setSizes(sizes);
    QTest::qWait(300);
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_reader: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  QApplication app(argc, argv);
  TstReader t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_reader.moc"
