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

struct PdfMetadata {
  QString title;
  QString author;
  QString subject;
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
