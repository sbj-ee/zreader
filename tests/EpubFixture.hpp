#pragma once

// Builds small ePub (zip) files for tests, so no binary fixtures are checked in.

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace zreader::testing {

// Writes a zip with libzip. "mimetype" is always written first and stored
// uncompressed, as the ePub spec requires.
class ZipBuilder {
 public:
  void add(const QString& name, const QByteArray& data) { files_.append({name, data}); }
  bool write(const QString& path) const;

 private:
  QList<QPair<QString, QByteArray>> files_;
};

// A tiny PNG (solid colour) for cover images.
QByteArray pngBytes(int w, int h, const QColor& color);

// EPUB 3: nested nav TOC, cover-image, two authors, percent-encoded href,
// entities, script/style, <br/>. Four chapters under OEBPS/. Returns the path.
//   chapter 1 contains the word "marmalade"; chapter 2 "zeppelin"; chapter 3 "quokka".
QString writeEpub3Full(const QString& dir, const QString& fileName = QStringLiteral("epub3-full.epub"));

// EPUB 2: toc.ncx (nested), <meta name="cover">, OPS/ directory, guide.
QString writeEpub2Ncx(const QString& dir, const QString& fileName = QStringLiteral("epub2-ncx.epub"));

// pdf2epub-style text-only book: no title, no creator, no cover, no nav/NCX;
// only an identifier and language. Spine of `pages` XHTML pages.
QString writePdf2EpubStyle(const QString& dir, const QString& fileName = QStringLiteral("scanned_manual_v2.epub"),
                           int pages = 3);

// A small valid ePub with the given title/author and a unique body text, used by
// library tests that need many distinct books. `author` may be empty (then there
// is no dc:creator); `title` may be empty (then there is no dc:title).
QString writeSimpleEpub(const QString& dir, const QString& fileName, const QString& title,
                        const QString& author, const QStringList& paragraphs,
                        bool withCover = false, const QString& extraMetadata = QString());
// `extraMetadata` is raw OPF <metadata> markup added as is (series meta, a description, more creators ...).

// A longer pdf2epub-style, text-only book for the reader: `chapters` XHTML chapters
// (each with a heading, `paragraphs` paragraphs of deterministic prose with
// inline markup, entities, accents, a <pre> block and a <br/>), an EPUB 3 nav
// with two levels, title and author. Chapter n contains the unique word "zeitgeist<n>".
QString writeLongBook(const QString& dir, const QString& fileName = QStringLiteral("long-book.epub"),
                      int chapters = 6, int paragraphs = 40,
                      const QString& title = QStringLiteral("The Long Book"),
                      const QString& author = QStringLiteral("Ada Writer"));

// Subscript/superscript/MathML fixture (3 chapters, no nav, no cover):
//  ch1.xhtml  #plain #chem #nested #edges #units #unicode #many #manyplain #tail paragraphs
//  ch2.xhtml  inline and block MathML (xmlns on <math>)
//  ch3.xhtml  links css/book.css which styles sub/sup itself (0.6em)
QString writeSubSupBook(const QString& dir, const QString& fileName = QStringLiteral("subsup.epub"));
// The Unicode super/subscript and math-symbol line used in ch1 #unicode.
extern const QString kSubSupUnicode;

}  // namespace zreader::testing
