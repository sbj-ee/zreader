#include "EpubFixture.hpp"

#include <QBuffer>
#include <QColor>
#include <QDir>
#include <QRegularExpression>
#include <QImage>

#include <zip.h>

namespace zreader::testing {

bool ZipBuilder::write(const QString& path) const {
  int err = 0;
  zip_t* z = zip_open(path.toUtf8().constData(), ZIP_CREATE | ZIP_TRUNCATE, &err);
  if (!z) {
    return false;
  }
  // zip_source_buffer does not copy, so keep the buffers alive until zip_close.
  QList<QByteArray> keep;
  keep.reserve(files_.size() + 1);
  auto addOne = [&](const QString& name, const QByteArray& data, bool store) {
    keep.append(data);
    const QByteArray& ref = keep.last();
    zip_source_t* src = zip_source_buffer(z, ref.constData(), static_cast<zip_uint64_t>(ref.size()), 0);
    if (!src) {
      return false;
    }
    const zip_int64_t idx = zip_file_add(z, name.toUtf8().constData(), src, ZIP_FL_ENC_UTF_8);
    if (idx < 0) {
      zip_source_free(src);
      return false;
    }
    if (store) {
      zip_set_file_compression(z, static_cast<zip_uint64_t>(idx), ZIP_CM_STORE, 0);
    }
    return true;
  };
  bool ok = addOne(QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"), true);
  for (const auto& f : files_) {
    if (!ok) {
      break;
    }
    ok = addOne(f.first, f.second, false);
  }
  if (!ok) {
    zip_discard(z);
    return false;
  }
  return zip_close(z) == 0;
}

QByteArray pngBytes(int w, int h, const QColor& color) {
  QImage img(w, h, QImage::Format_RGB32);
  img.fill(color);
  QByteArray out;
  QBuffer buf(&out);
  buf.open(QIODevice::WriteOnly);
  img.save(&buf, "PNG");
  return out;
}

namespace {

const char* kContainer =
    "<?xml version=\"1.0\"?>\n"
    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
    "  <rootfiles><rootfile full-path=\"%1\" media-type=\"application/oebps-package+xml\"/></rootfiles>\n"
    "</container>\n";

QByteArray container(const QString& opfPath) {
  return QString::fromLatin1(kContainer).arg(opfPath).toUtf8();
}

QByteArray xhtml(const QString& title, const QString& body) {
  return QStringLiteral(
             "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
             "<!DOCTYPE html>\n"
             "<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">\n"
             "<head><title>%1</title><style>p { color: red; }</style></head>\n"
             "<body>%2</body></html>\n")
      .arg(title, body)
      .toUtf8();
}

QString xmlEscape(QString s) {
  s.replace('&', QLatin1String("&amp;"));
  s.replace('<', QLatin1String("&lt;"));
  s.replace('>', QLatin1String("&gt;"));
  return s;
}

}  // namespace

QString writeEpub3Full(const QString& dir, const QString& fileName) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("OEBPS/content.opf")));
  z.add(QStringLiteral("OEBPS/content.opf"), QByteArrayLiteral(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"bookid\">\n"
      "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:opf=\"http://www.idpf.org/2007/opf\">\n"
      "  <dc:identifier id=\"other\">urn:isbn:0000</dc:identifier>\n"
      "  <dc:identifier id=\"bookid\">urn:uuid:11111111-2222-3333-4444-555555555555</dc:identifier>\n"
      "  <dc:title>The Test Book: A Tale of Caf\xC3\xA9s</dc:title>\n"
      "  <dc:title id=\"sub\">Ignored second title</dc:title>\n"
      "  <dc:creator>Ada Lovelace</dc:creator>\n"
      "  <dc:creator>Charles Babbage</dc:creator>\n"
      "  <dc:language>en-GB</dc:language>\n"
      "  <dc:publisher>Analytical Press</dc:publisher>\n"
      "  <dc:date>1843-10-01</dc:date>\n"
      "  <dc:description>&lt;p&gt;Notes &amp;amp; sketches&lt;/p&gt;</dc:description>\n"
      "  <meta property=\"dcterms:modified\">2024-01-01T00:00:00Z</meta>\n"
      "</metadata>\n"
      "<manifest>\n"
      "  <item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>\n"
      "  <item id=\"cov\" href=\"images/cover.png\" media-type=\"image/png\" properties=\"cover-image\"/>\n"
      "  <item id=\"css\" href=\"css/style.css\" media-type=\"text/css\"/>\n"
      "  <item id=\"c1\" href=\"text/ch1.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
      "  <item id=\"c2\" href=\"text/chapter%20two.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
      "  <item id=\"c3\" href=\"text/ch3.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
      "  <item id=\"dangling\" href=\"text/missing.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
      "</manifest>\n"
      "<spine>\n"
      "  <itemref idref=\"c1\"/><itemref idref=\"c2\"/><itemref idref=\"nope\"/>\n"
      "  <itemref idref=\"c3\" linear=\"no\"/>\n"
      "</spine>\n"
      "</package>\n"));
  z.add(QStringLiteral("OEBPS/nav.xhtml"), QByteArrayLiteral(
      "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
      "<!DOCTYPE html>\n"
      "<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">\n"
      "<head><title>Contents</title></head><body>\n"
      "<nav epub:type=\"landmarks\"><ol><li><a href=\"text/ch1.xhtml\">Start here</a></li></ol></nav>\n"
      "<nav epub:type=\"toc\" id=\"toc\"><h1>Contents</h1>\n"
      "<ol>\n"
      "  <li><a href=\"text/ch1.xhtml\">Part&nbsp;One</a>\n"
      "    <ol>\n"
      "      <li><a href=\"text/ch1.xhtml#sec1\">First <em>section</em></a></li>\n"
      "      <li><a href=\"text/chapter%20two.xhtml\">Chapter Two</a></li>\n"
      "    </ol>\n"
      "  </li>\n"
      "  <li><span>Appendix group</span>\n"
      "    <ol><li><a href=\"text/ch3.xhtml\">Chapter Three</a></li></ol>\n"
      "  </li>\n"
      "</ol></nav>\n"
      "</body></html>\n"));
  z.add(QStringLiteral("OEBPS/css/style.css"), QByteArrayLiteral("body { margin: 1em; }\n"));
  z.add(QStringLiteral("OEBPS/images/cover.png"), pngBytes(60, 90, QColor(200, 30, 30)));
  z.add(QStringLiteral("OEBPS/text/ch1.xhtml"),
        xhtml(QStringLiteral("One"),
              QStringLiteral("<h1 id=\"sec1\">Chapter One</h1>\n"
                             "<p>The quick&nbsp;brown fox &mdash; with <b>bold</b> and <i>italic</i> text jumps over marmalade.</p>\n"
                             "<script>var secret = 'nevershown';</script>\n"
                             "<p>Line one<br/>Line two &amp; more &#233; &#x263A;.</p>\n"
                             "<!-- a hidden comment -->\n"
                             "<div>Loose div text</div>")));
  z.add(QStringLiteral("OEBPS/text/chapter two.xhtml"),
        xhtml(QStringLiteral("Two"), QStringLiteral("<h1>Chapter Two</h1><p>A zeppelin drifts over the harbour.</p>"
                                                    "<ul><li>first item</li><li>second item</li></ul>")));
  z.add(QStringLiteral("OEBPS/text/ch3.xhtml"),
        xhtml(QStringLiteral("Three"), QStringLiteral("<h1>Chapter Three</h1><p>The quokka smiles.</p>")));
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

QString writeEpub2Ncx(const QString& dir, const QString& fileName) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("OPS/package.opf")));
  z.add(QStringLiteral("OPS/package.opf"), QByteArrayLiteral(
      "<?xml version=\"1.0\"?>\n"
      "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"uid\">\n"
      "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:opf=\"http://www.idpf.org/2007/opf\">\n"
      "  <dc:title>Old Style Book</dc:title>\n"
      "  <dc:creator opf:role=\"aut\">Grace Hopper</dc:creator>\n"
      "  <dc:identifier id=\"uid\">isbn-9780000000002</dc:identifier>\n"
      "  <dc:language>en</dc:language>\n"
      "  <meta name=\"cover\" content=\"cover-img\"/>\n"
      "</metadata>\n"
      "<manifest>\n"
      "  <item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>\n"
      "  <item id=\"cover-img\" href=\"img/front.png\" media-type=\"image/png\"/>\n"
      "  <item id=\"a\" href=\"a.html\" media-type=\"application/xhtml+xml\"/>\n"
      "  <item id=\"b\" href=\"sub/b.html\" media-type=\"application/xhtml+xml\"/>\n"
      "</manifest>\n"
      "<spine toc=\"ncx\"><itemref idref=\"a\"/><itemref idref=\"b\"/></spine>\n"
      "<guide><reference type=\"cover\" title=\"Cover\" href=\"a.html\"/></guide>\n"
      "</package>\n"));
  z.add(QStringLiteral("OPS/toc.ncx"), QByteArrayLiteral(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n"
      "<head><meta name=\"dtb:uid\" content=\"isbn-9780000000002\"/></head>\n"
      "<docTitle><text>Old Style Book</text></docTitle>\n"
      "<navMap>\n"
      "  <navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Alpha</text></navLabel><content src=\"a.html\"/>\n"
      "    <navPoint id=\"n2\" playOrder=\"2\"><navLabel><text>Alpha / deeper</text></navLabel><content src=\"a.html#deep\"/></navPoint>\n"
      "  </navPoint>\n"
      "  <navPoint id=\"n3\" playOrder=\"3\"><navLabel><text>Beta</text></navLabel><content src=\"sub/b.html\"/></navPoint>\n"
      "</navMap>\n"
      "<pageList><pageTarget id=\"p1\" value=\"1\"><navLabel><text>Page 1</text></navLabel><content src=\"a.html\"/></pageTarget></pageList>\n"
      "</ncx>\n"));
  z.add(QStringLiteral("OPS/img/front.png"), pngBytes(40, 60, QColor(20, 90, 200)));
  z.add(QStringLiteral("OPS/a.html"),
        QByteArrayLiteral("<html><head><title>A</title></head><body><h1>Alpha</h1><p id=\"deep\">Alpha text with an unclosed <b>tag.</p><p>Second para"
                          "</body></html>"));
  z.add(QStringLiteral("OPS/sub/b.html"),
        xhtml(QStringLiteral("B"), QStringLiteral("<p>Beta text &copy; 2020.</p>")));
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

QString writePdf2EpubStyle(const QString& dir, const QString& fileName, int pages) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("content.opf")));
  QString manifest;
  QString spine;
  for (int i = 1; i <= pages; ++i) {
    manifest += QStringLiteral("<item id=\"p%1\" href=\"page%1.xhtml\" media-type=\"application/xhtml+xml\"/>\n").arg(i);
    spine += QStringLiteral("<itemref idref=\"p%1\"/>").arg(i);
    z.add(QStringLiteral("page%1.xhtml").arg(i),
          xhtml(QStringLiteral("Page %1").arg(i),
                QStringLiteral("<p>Page %1 begins here with ragged text from a scanned PDF.</p>\n"
                               "<p>Hyphen-\nated words wrap across lines.</p>").arg(i)));
  }
  z.add(QStringLiteral("content.opf"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
                       "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
                       "  <dc:identifier id=\"id\">pdf2epub-0123456789</dc:identifier>\n"
                       "  <dc:language>en</dc:language>\n"
                       "</metadata>\n"
                       "<manifest>\n%1</manifest>\n<spine>%2</spine>\n</package>\n")
            .arg(manifest, spine)
            .toUtf8());
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

QString writeSimpleEpub(const QString& dir, const QString& fileName, const QString& title,
                        const QString& author, const QStringList& paragraphs, bool withCover,
                        const QString& extraMetadata) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("content.opf")));
  QString body;
  for (const QString& p : paragraphs) {
    body += QStringLiteral("<p>%1</p>\n").arg(xmlEscape(p));
  }
  z.add(QStringLiteral("ch1.xhtml"), xhtml(QStringLiteral("Chapter"), body));
  QString meta = QStringLiteral("<dc:identifier id=\"id\">simple-%1</dc:identifier>\n").arg(fileName);
  if (!title.isEmpty()) {
    meta += QStringLiteral("<dc:title>%1</dc:title>\n").arg(xmlEscape(title));
  }
  if (!author.isEmpty()) {
    meta += QStringLiteral("<dc:creator>%1</dc:creator>\n").arg(xmlEscape(author));
  }
  meta += extraMetadata;
  QString extra;
  if (withCover) {
    extra = QStringLiteral("<item id=\"cover\" href=\"cover.png\" media-type=\"image/png\" properties=\"cover-image\"/>\n");
    z.add(QStringLiteral("cover.png"), pngBytes(50, 80, QColor(10, 160, 60)));
  }
  z.add(QStringLiteral("content.opf"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
                       "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n%1</metadata>\n"
                       "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>\n%2</manifest>\n"
                       "<spine><itemref idref=\"c1\"/></spine>\n</package>\n")
            .arg(meta, extra)
            .toUtf8());
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

QString writeLongBook(const QString& dir, const QString& fileName, int chapters, int paragraphs,
                      const QString& title, const QString& author) {
  static const QStringList words = {
      "signal", "resistor", "current", "voltage", "the", "of", "and", "a", "to", "in", "that", "is", "was",
      "with", "circuit", "frequency", "impedance", "capacitor", "inductor", "through", "between", "across",
      "because", "however", "therefore", "measured", "design", "amplifier", "gain", "noise", "filter",
      "caf\u00e9", "na\u00efve", "r\u00e9sum\u00e9", "\u2014", "theory", "practice", "result", "sum", "power"};
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("OEBPS/content.opf")));
  QString manifest = QStringLiteral("<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>\n");
  QString spine;
  QString nav;
  quint32 seed = 12345;
  auto next = [&seed]() {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
  };
  for (int c = 1; c <= chapters; ++c) {
    QString body = QStringLiteral("<h1>Chapter %1: On Matters of Signal %1</h1>\n").arg(c);
    for (int p = 0; p < paragraphs; ++p) {
      QString para;
      const int n = 40 + int(next() % 50);
      for (int w = 0; w < n; ++w) {
        QString word = words.at(int(next() % quint32(words.size())));
        if (w % 17 == 5) {
          word = QStringLiteral("<em>%1</em>").arg(word);
        } else if (w % 23 == 7) {
          word = QStringLiteral("<span class=\"x\">%1</span>").arg(word);
        }
        para += (w ? QStringLiteral(" ") : QString()) + word;
      }
      if (p == 3) {
        para += QStringLiteral(" Marker zeitgeist%1 &amp; more&#160;text&hellip;").arg(c);
      }
      body += QStringLiteral("<p>%1.</p>\n").arg(para);
      if (p == 7) {
        body += QStringLiteral("<pre>  R1 = 10k\n  C1 = 100n\n    f = 1/(2*pi*R1*C1)</pre>\n");
      }
      if (p == 9) {
        body += QStringLiteral("<p>Line one<br/>line two<br/>line three</p>\n");
      }
      if (p == 12) {
        body += QStringLiteral("<h2 id=\"s\">Section %1.2</h2>\n").arg(c);
      }
    }
    z.add(QStringLiteral("OEBPS/ch%1.xhtml").arg(c), xhtml(QStringLiteral("Chapter %1").arg(c), body));
    manifest += QStringLiteral("<item id=\"c%1\" href=\"ch%1.xhtml\" media-type=\"application/xhtml+xml\"/>\n").arg(c);
    spine += QStringLiteral("<itemref idref=\"c%1\"/>").arg(c);
    nav += QStringLiteral("<li><a href=\"ch%1.xhtml\">Chapter %1: On Matters of Signal %1</a><ol><li><a href=\"ch%1.xhtml#s\">Section %1.2</a></li></ol></li>\n").arg(c);
  }
  z.add(QStringLiteral("OEBPS/nav.xhtml"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<html xmlns=\"http://www.w3.org/1999/xhtml\" "
                       "xmlns:epub=\"http://www.idpf.org/2007/ops\"><head><title>Contents</title></head><body>"
                       "<nav epub:type=\"toc\"><ol>%1</ol></nav></body></html>").arg(nav).toUtf8());
  z.add(QStringLiteral("OEBPS/content.opf"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
                       "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
                       "<dc:identifier id=\"id\">long-%1</dc:identifier><dc:language>en</dc:language>\n"
                       "<dc:title>%2</dc:title><dc:creator>%3</dc:creator></metadata>\n"
                       "<manifest>\n%4</manifest>\n<spine>%5</spine>\n</package>\n")
            .arg(fileName, xmlEscape(title), xmlEscape(author), manifest, spine)
            .toUtf8());
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

const QString kSubSupUnicode = QString::fromUtf8(
    "\u00B2 \u00B3 \u00B9 \u2070 \u2074 \u207B \u207A \u2080\u2081\u2082\u2083\u2084\u2085\u2086\u2087\u2088\u2089 "
    "\u208B \u1D62 \u2C7C and \u03A9 \u03BC \u00B0 \u00B1 \u00D7 \u2211 \u221A \u221E");

QString writeSubSupBook(const QString& dir, const QString& fileName) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"), container(QStringLiteral("OEBPS/content.opf")));
  QString many;
  for (int i = 1; i <= 36; ++i) {
    many += QStringLiteral("term<sub>%1</sub> x<sup>%2</sup> and y<sub>i</sub><sup>2</sup>, ").arg(i).arg(i % 5 + 2);
  }
  const QString ch1 = QStringLiteral(
      "<h1>Subscripts and superscripts</h1>\n"
      "<p id=\"plain\">The quick brown fox jumps over the lazy dog, then rests.</p>\n"
      "<p id=\"chem\">Water is H<sub>2</sub>O and carbon dioxide is CO<sub>2</sub>; sulphuric acid is H<sub>2</sub>SO<sub>4</sub>.</p>\n"
      "<p id=\"nested\">The variable x<sub>i</sub><sup>2</sup> and x<sub>j<sup>k</sup></sub> and 2<sup>n<sup>2</sup></sup> and "
      "e<sup>-x<sub>i</sub></sup> and y<sup>n</sup><sub>m</sub>.</p>\n"
      "<p id=\"stackcmp\">Lone a<sup>2</sup> b<sub>i</sub> then paired c<sub>i</sub><sup>2</sup> and d<sup>2</sup><sub>i</sub>.</p>\n"
      "<p id=\"edges\"><sup>1</sup>Starts with a superscript and ends with a subscript<sub>end</sub></p>\n"
      "<p id=\"units\">Acceleration 9.8&#160;m/s<sup>2</sup>, wavelength 500&#215;10<sup>&#8722;9</sup>&#160;m, "
      "capacitance 10&#8315;&#8313; F, area 3&#160;cm<sup>2</sup>, gain 20&#160;log<sub>10</sub>(V<sub>out</sub>/V<sub>in</sub>).</p>\n"
      "<p id=\"unicode\">Unicode: %1</p>\n"
      "<p id=\"many\">%2end.</p>\n"
      "<p id=\"manyplain\">%3end.</p>\n"
      "<p id=\"tail\">Closing paragraph with a final superscript<sup>*</sup></p>\n")
      .arg(kSubSupUnicode, many, QString(many).remove(QRegularExpression(QStringLiteral("</?su[bp]>"))));
  z.add(QStringLiteral("OEBPS/ch1.xhtml"), xhtml(QStringLiteral("Sub and sup"), ch1));
  z.add(QStringLiteral("OEBPS/ch2.xhtml"),
        xhtml(QStringLiteral("MathML"),
              QStringLiteral(
                  "<h1>MathML</h1>\n"
                  "<p id=\"inlinemath\">Inline: <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><msub><mi>x</mi><mi>i</mi></msub>"
                  "<mo>=</mo><msup><mi>a</mi><mn>2</mn></msup></math> in a sentence.</p>\n"
                  "<p id=\"blockmath\"><math xmlns=\"http://www.w3.org/1998/Math/MathML\" display=\"block\"><mrow><mi>x</mi><mo>=</mo>"
                  "<mfrac><mrow><mo>&#8722;</mo><mi>b</mi><mo>&#177;</mo><msqrt><msup><mi>b</mi><mn>2</mn></msup><mo>&#8722;</mo>"
                  "<mn>4</mn><mi>a</mi><mi>c</mi></msqrt></mrow><mrow><mn>2</mn><mi>a</mi></mrow></mfrac></mrow></math></p>\n"
                  "<p id=\"msubsup\">Scripts: <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><msubsup><mi>x</mi><mi>i</mi><mn>2</mn></msubsup></math> stacked.</p>\n"
                  "<p id=\"sum\"><math xmlns=\"http://www.w3.org/1998/Math/MathML\" display=\"block\"><mrow><munderover><mo>&#8721;</mo>"
                  "<mrow><mi>i</mi><mo>=</mo><mn>0</mn></mrow><mi>n</mi></munderover><msup><mi>x</mi><mn>2</mn></msup></mrow></math></p>\n"
                  "<p id=\"root\">Roots: <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><mroot><mi>x</mi><mn>3</mn></mroot></math> and "
                  "<math xmlns=\"http://www.w3.org/1998/Math/MathML\"><msqrt><mi>x</mi><mo>+</mo><mn>1</mn></msqrt></math>.</p>\n"
                  "<p id=\"over\">Limits: <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><munder><mi>lim</mi><mrow><mi>n</mi><mo>&#8594;</mo><mo>&#8734;</mo></mrow></munder>"
                  "<mover><mi>x</mi><mo>&#175;</mo></mover></math></p>\n"
                  "<p id=\"matrix\"><math xmlns=\"http://www.w3.org/1998/Math/MathML\" display=\"block\"><mrow><mo>(</mo><mtable>"
                  "<mtr><mtd><mn>1</mn></mtd><mtd><mn>0</mn></mtd></mtr><mtr><mtd><mn>0</mn></mtd><mtd><mn>1</mn></mtd></mtr></mtable><mo>)</mo></mrow></math></p>\n"
                  "<p id=\"pandoc\">As pandoc writes it: <math display=\"inline\" xmlns=\"http://www.w3.org/1998/Math/MathML\"><semantics><mrow><mi>Z</mi><mn>0</mn><mo>=</mo>"
                  "<msqrt><mrow><mi>L</mi><mo>/</mo><mi>C</mi></mrow></msqrt></mrow><annotation encoding=\"application/x-tex\">Z0 = \\sqrt{L/C}</annotation></semantics></math> inline, and:</p>\n"
                  "<p id=\"pandocblock\"><math display=\"block\" xmlns=\"http://www.w3.org/1998/Math/MathML\"><semantics><mrow><mi>F</mi><mo>=</mo><mfrac><mn>1</mn>"
                  "<mrow><mn>4</mn><mi>&#960;</mi><msub><mi>&#949;</mi><mn>0</mn></msub></mrow></mfrac><mspace width=\"0.167em\"></mspace><mfrac><mrow><msub><mi>q</mi><mn>1</mn></msub>"
                  "<msub><mi>q</mi><mn>2</mn></msub></mrow><msup><mi>r</mi><mn>2</mn></msup></mfrac></mrow><annotation encoding=\"application/x-tex\">F = \\frac{1}{4\\pi\\varepsilon_0}</annotation></semantics></math></p>\n"
                  "<p>After the equation.</p>")));
  z.add(QStringLiteral("OEBPS/css/book.css"),
        QByteArrayLiteral("sub { font-size: 0.6em; vertical-align: sub; line-height: 0; }\n"
                          "sup { font-size: 0.6em; vertical-align: super; line-height: 0; }\n"));
  z.add(QStringLiteral("OEBPS/ch3.xhtml"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!DOCTYPE html>\n"
                       "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>Styled</title>"
                       "<link rel=\"stylesheet\" type=\"text/css\" href=\"css/book.css\"/></head>\n"
                       "<body><h1>Publisher styled</h1><p id=\"pub\">The book styles its own H<sub>2</sub>O and E=mc<sup>2</sup> and x<sub>i</sub><sup>2</sup>.</p></body></html>\n")
            .toUtf8());
  z.add(QStringLiteral("OEBPS/content.opf"),
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
                       "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
                       "<dc:identifier id=\"id\">subsup-%1</dc:identifier><dc:language>en</dc:language>\n"
                       "<dc:title>Sub, Sup and Math</dc:title><dc:creator>Test Fixture</dc:creator></metadata>\n"
                       "<manifest>\n"
                       "<item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
                       "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\" properties=\"mathml\"/>\n"
                       "<item id=\"c3\" href=\"ch3.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
                       "<item id=\"css\" href=\"css/book.css\" media-type=\"text/css\"/>\n"
                       "</manifest>\n<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/><itemref idref=\"c3\"/></spine>\n</package>\n")
            .arg(fileName)
            .toUtf8());
  const QString path = QDir(dir).filePath(fileName);
  return z.write(path) ? path : QString();
}

}  // namespace zreader::testing
