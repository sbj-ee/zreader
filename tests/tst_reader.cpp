// Reader view tests: they load real chapters into QtWebEngine (offscreen).
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubResources.hpp"
#include "EpubSchemeHandler.hpp"
#include "HtmlText.hpp"
#include "Library.hpp"
#include "ReaderScript.hpp"
#include "ReaderSettings.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QRawFont>
#include <QFontDatabase>
#include <QListWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QWebEnginePage>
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
    for (const QString& id : {QStringLiteral("chem"), QStringLiteral("nested"), QStringLiteral("edges"), QStringLiteral("units"),
                              QStringLiteral("tail")}) {
      const double h = o.value(id).toObject().value(QStringLiteral("h")).toDouble();
      const double lines = std::round(h / lh);
      QVERIFY2(qAbs(h - lines * lh) < 1.5,
               qPrintable(QStringLiteral("%1: height %2 is not a multiple of line height %3").arg(id).arg(h).arg(lh)));
    }
    for (const QString& id : {QStringLiteral("many"), QStringLiteral("manyplain")}) {
      const double h = o.value(id).toObject().value(QStringLiteral("h")).toDouble();
      const double lines = std::round(h / lh);
      QVERIFY2(lines >= 3, "long paragraph wraps");
      QVERIFY2(qAbs(h - lines * lh) < 1.5,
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
    openAndWait(subsupId_);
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
    // The text model still sees the math's characters (so offsets stay in step with core).
    const QString text = eval(QStringLiteral("window.__zr.text()")).toString();
    QVERIFY(text.contains(QStringLiteral("After the equation.")));
  }

  // Which of the required glyphs does the reader's font stack cover on this machine? Fails on tofu.
  void fontStackCoversSubSupAndMathGlyphs() {
    const QString required = kSubSupUnicode;
    QStringList stack = {QStringLiteral("Noto Serif")};  // default serif on the dev box; others come from the fallback list
    stack += readerFallbackFamilies();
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
    QCOMPARE(bg, QStringLiteral("rgb(30, 30, 30)"));
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).fontSize")).toString(), QStringLiteral("30px"));
    s.themeId = QStringLiteral("light");
    s.fontSize = 19;
    reader_->setSettings(s);
    QTest::qWait(300);
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).backgroundColor")).toString(),
             QStringLiteral("rgb(255, 255, 255)"));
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
