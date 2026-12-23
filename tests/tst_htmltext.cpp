#include "HtmlText.hpp"

#include <QtTest>

using zreader::chunkText;
using zreader::decodeMarkup;
using zreader::htmlToText;

class TstHtmlText : public QObject {
  Q_OBJECT
 private slots:
  void stripsTagsAndKeepsParagraphBreaks() {
    QCOMPARE(htmlToText(QStringLiteral("<p>One <b>two</b></p><p>Three</p>")),
             QStringLiteral("One two\n\nThree"));
  }
  void headingsDivsAndListsAreParagraphs() {
    QCOMPARE(htmlToText(QStringLiteral("<h1>Title</h1><div>Body</div><ul><li>a</li><li>b</li></ul>")),
             QStringLiteral("Title\n\nBody\n\na\n\nb"));
  }
  void brIsSingleNewline() {
    QCOMPARE(htmlToText(QStringLiteral("<p>a<br/>b<br>c</p>")), QStringLiteral("a\nb\nc"));
  }
  void collapsesWhitespace() {
    QCOMPARE(htmlToText(QStringLiteral("<p>  many \n\t spaces\r\n here  </p>")),
             QStringLiteral("many spaces here"));
  }
  void decodesEntities() {
    QCOMPARE(htmlToText(QStringLiteral("<p>a&nbsp;b &amp; c &lt;d&gt; &mdash; &#233;&#x263A; &unknown; AT&T</p>")),
             QStringLiteral("a b & c <d> \u2014 \u00E9\u263A &unknown; AT&T"));
  }
  void dropsScriptStyleHeadAndComments() {
    QCOMPARE(htmlToText(QStringLiteral("<html><head><title>T</title><style>p{}</style></head><body>"
                                       "<p>keep</p><script>if (a<b) x();</script><!-- no -->"
                                       "<style>.x{}</style><p>this</p></body></html>")),
             QStringLiteral("keep\n\nthis"));
  }
  void tolerantOfMalformedMarkup() {
    QCOMPARE(htmlToText(QStringLiteral("<p>unclosed <b>bold<p>next 1 < 2 and <")),
             QStringLiteral("unclosed bold\n\nnext 1 < 2 and <"));
  }
  void attributeWithGreaterThanInQuotes() {
    QCOMPARE(htmlToText(QStringLiteral("<p title=\"a>b\">visible</p>")), QStringLiteral("visible"));
  }
  void cdataKeptAsText() {
    QCOMPARE(htmlToText(QStringLiteral("<p><![CDATA[x < y]]></p>")), QStringLiteral("x < y"));
  }
  void preservesPreformattedLines() {
    QCOMPARE(htmlToText(QStringLiteral("<p>intro</p><pre>line 1\n  indented\nline 3</pre><p>after</p>")),
             QStringLiteral("intro\n\nline 1\n  indented\nline 3\n\nafter"));
  }
  void namespacedTagsAreRecognised() {
    QCOMPARE(htmlToText(QStringLiteral("<x:p>a</x:p><x:p>b</x:p>")), QStringLiteral("a\n\nb"));
    // unknown (non-block) prefixed tags are inline
    QCOMPARE(htmlToText(QStringLiteral("<p>a<x:span>b</x:span></p>")), QStringLiteral("ab"));
  }
  void emptyAndWhitespaceOnly() {
    QCOMPARE(htmlToText(QString()), QString());
    QCOMPARE(htmlToText(QStringLiteral("<p> </p>\n<div>\n</div>")), QString());
  }

  void decodeMarkupHandlesBomAndCharsets() {
    QCOMPARE(decodeMarkup(QByteArray("\xEF\xBB\xBF<p>caf\xC3\xA9</p>")), QStringLiteral("<p>caf\u00E9</p>"));
    QCOMPARE(decodeMarkup(QByteArray("<p>caf\xC3\xA9</p>")), QStringLiteral("<p>caf\u00E9</p>"));
    QCOMPARE(decodeMarkup(QByteArray("<?xml version=\"1.0\" encoding=\"iso-8859-1\"?><p>caf\xE9</p>")),
             QStringLiteral("<?xml version=\"1.0\" encoding=\"iso-8859-1\"?><p>caf\u00E9</p>"));
    QCOMPARE(decodeMarkup(QByteArray("<meta charset=\"windows-1252\"><p>\x93hi\x94</p>")),
             QStringLiteral("<meta charset=\"windows-1252\"><p>\u201Chi\u201D</p>"));
    // an alias, the euro sign, a Latin-1 letter and a byte Windows-1252 does not define
    QCOMPARE(decodeMarkup(QByteArray("<meta charset=\"CP1252\"><p>\x80 caf\xE9 \x81</p>")),
             QStringLiteral("<meta charset=\"CP1252\"><p>\u20AC caf\u00E9 \uFFFD</p>"));
    // other old encodings come from ICU, or from the system on macOS
    QCOMPARE(decodeMarkup(QByteArray("<meta charset=\"windows-1251\"><p>\xCF\xF0\xE8</p>")),
             QStringLiteral("<meta charset=\"windows-1251\"><p>\u041F\u0440\u0438</p>"));
    QCOMPARE(decodeMarkup(QByteArray("<meta charset=\"no-such-charset\"><p>caf\xC3\xA9</p>")),
             QStringLiteral("<meta charset=\"no-such-charset\"><p>caf\u00E9</p>"));
    QCOMPARE(decodeMarkup(QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?><p>ok \xE2\x82\xAC</p>")),
             QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?><p>ok \u20AC</p>"));
  }

  void chunkMergesSmallParagraphs() {
    const QString text = QStringLiteral("aa\n\nbb\n\ncc");
    const auto chunks = chunkText(text, 200, 2000);
    QCOMPARE(chunks.size(), 1);
    QCOMPARE(chunks[0].offset, 0);
    QCOMPARE(chunks[0].text, text);
  }
  void chunkOffsetsPointIntoChapterText() {
    const QString big1(250, QLatin1Char('x'));
    const QString big2(260, QLatin1Char('y'));
    const QString text = QStringLiteral("head\n\n") + big1 + QStringLiteral("\n\n") + big2 + QStringLiteral("\n\ntail");
    const auto chunks = chunkText(text, 200, 2000);
    QVERIFY(chunks.size() >= 2);
    for (const auto& c : chunks) {
      QCOMPARE(text.mid(static_cast<qsizetype>(c.offset), c.text.size()), c.text);
    }
    QCOMPARE(chunks.first().offset, 0);
    // All text is covered, in order.
    QString joined;
    for (const auto& c : chunks) {
      joined += c.text + QStringLiteral("\n\n");
    }
    joined.chop(2);
    QCOMPARE(joined, text);
  }
  void chunkSplitsHugeParagraphs() {
    QString para;
    for (int i = 0; i < 1000; ++i) {
      para += QStringLiteral("word%1 ").arg(i);
    }
    para = para.trimmed();
    const auto chunks = chunkText(para, 200, 500);
    QVERIFY(chunks.size() > 5);
    for (const auto& c : chunks) {
      QVERIFY(c.text.size() <= 500);
      QCOMPARE(para.mid(static_cast<qsizetype>(c.offset), c.text.size()), c.text);
    }
  }
  void chunkEmpty() {
    QVERIFY(chunkText(QString()).isEmpty());
  }

  // Words, for the shelf view's spine thickness.
  void countWordsCountsRunsOfLettersAndDigits() {
    QCOMPARE(zreader::countWords(QString()), qint64(0));
    QCOMPARE(zreader::countWords(QStringLiteral("   \n\t ")), qint64(0));
    QCOMPARE(zreader::countWords(QStringLiteral("one")), qint64(1));
    QCOMPARE(zreader::countWords(QStringLiteral("  one  two\nthree\tfour. ")), qint64(4));
    QCOMPARE(zreader::countWords(QStringLiteral("don't stop-gap rock\u2019n roll")), qint64(4));  // inner ' - and \u2019 join
    QCOMPARE(zreader::countWords(QStringLiteral("trailing- dash and 'quoted'")), qint64(4));      // outer ones do not
    QCOMPARE(zreader::countWords(QStringLiteral("3.14 is 2026")), qint64(4));
    QCOMPARE(zreader::countWords(QStringLiteral("caf\u00e9 na\u00efve \u65e5\u672c")), qint64(3));
    QCOMPARE(zreader::countWords(QStringLiteral("... --- !!!")), qint64(0));
  }
};

QTEST_GUILESS_MAIN(TstHtmlText)
#include "tst_htmltext.moc"
