#pragma once

#include <QImage>
#include <QList>
#include <QSizeF>
#include <QString>

#include <memory>

class QPdfDocument;

namespace zreader {

// One entry of a PDF's outline (its own bookmarks tree), flattened in reading order.
struct PdfOutlineEntry {
  QString title;
  int level = 0;  // 0 = top level
  int page = 0;   // 0-based
  double y = -1;  // 0.4.1: target position as a fraction of the page height from the top; -1 = top/unknown
};

// A page's text as highlights are anchored in it: PDFium's text without the characters that are not part of the
// words ('\r', and the markers it puts at a hyphenated line end), and the way back to PDFium's character indices.
struct PdfPageText {
  QString text;
  QList<int> raw;    // raw[i] = PDFium's index of text[i]
  int rawSize = 0;   // the length of PDFium's own text
  int toRawStart(qint64 pos) const;
  int toRawEnd(qint64 end) const;   // `end` exclusive
  qint64 fromRaw(int index) const;  // the first position at or after PDFium's `index`
};

struct PdfMetadata {
  QString title;
  QString author;
  QString subject;
};

// One line of a page's anchor text and where it sits, as fractions of the page height from the top.
struct PdfLine {
  qsizetype start = 0;
  qsizetype end = 0;  // exclusive
  double top = 0;
  double bottom = 0;
};

// A PDF opened read-only through QtPdf (PDFium). No widgets: used by the importer (metadata, cover, text for the
// search index) and by the reader (rendering, outline, text and selections).
class PdfBook {
 public:
  ~PdfBook();
  PdfBook(const PdfBook&) = delete;
  PdfBook& operator=(const PdfBook&) = delete;

  // Null on failure; *error says why ("password-protected PDFs are not supported", "not a valid PDF ...").
  static std::unique_ptr<PdfBook> open(const QString& path, QString* error = nullptr);
  static bool looksLikePdf(const QString& path);  // by the %PDF- magic, not the file name

  int pageCount() const;
  PdfMetadata metadata() const;
  QSizeF pageSize(int page) const;  // points (1/72 in)
  QString pageText(int page) const;
  PdfPageText anchorText(int page) const;
  // The lines of `text`, which is anchorText(page), with their places on the page.
  QList<PdfLine> lines(int page, const PdfPageText& text) const;
  QList<PdfOutlineEntry> outline() const;
  // The page at `scale` pixels per point, the PDF's own colours (themes never recolour a page).
  QImage render(int page, double scale) const;
  // A cover for the library: page 1 fitted into maxSize.
  QImage coverImage(QSize maxSize = QSize(400, 600)) const;
  QPdfDocument* document() const { return doc_.get(); }

 private:
  PdfBook();
  std::unique_ptr<QPdfDocument> doc_;
};

}  // namespace zreader
