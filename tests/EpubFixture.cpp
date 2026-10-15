#include "EpubFixture.hpp"

#include <QBuffer>
#include <QColor>
#include <QDir>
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
                        const QString& author, const QStringList& paragraphs, bool withCover) {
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

}  // namespace zreader::testing
