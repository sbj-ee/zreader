#include "PdfBook.hpp"

#include <QFile>
#include <QModelIndex>
#include <QPainter>
#include <QPdfBookmarkModel>
#include <QPdfDocument>
#include <QPdfSelection>

#include <algorithm>

namespace zreader {

PdfBook::PdfBook() : doc_(std::make_unique<QPdfDocument>()) {}
PdfBook::~PdfBook() = default;

bool PdfBook::looksLikePdf(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return false;
  }
  // The header may follow up to 1024 bytes of junk (PDF 1.7, 7.5.2 note).
  return f.read(1024).contains("%PDF-");
}

std::unique_ptr<PdfBook> PdfBook::open(const QString& path, QString* error) {
  auto fail = [&](const QString& msg) {
    if (error) {
      *error = msg;
    }
    return std::unique_ptr<PdfBook>();
  };
  if (!looksLikePdf(path)) {
    return fail(QStringLiteral("not a PDF file"));
  }
  std::unique_ptr<PdfBook> book(new PdfBook());
  const QPdfDocument::Error e = book->doc_->load(path);
  switch (e) {
    case QPdfDocument::Error::None:
      break;
    case QPdfDocument::Error::IncorrectPassword:
      return fail(QStringLiteral("password-protected PDFs are not supported"));
    case QPdfDocument::Error::UnsupportedSecurityScheme:
      return fail(QStringLiteral("this PDF uses an unsupported security scheme"));
    case QPdfDocument::Error::FileNotFound:
      return fail(QStringLiteral("file not found"));
    default:
      return fail(QStringLiteral("not a valid PDF (error %1)").arg(int(e)));
  }
  if (book->doc_->pageCount() <= 0) {
    return fail(QStringLiteral("the PDF has no pages"));
  }
  return book;
}

int PdfBook::pageCount() const { return doc_->pageCount(); }

PdfMetadata PdfBook::metadata() const {
  PdfMetadata m;
  m.title = doc_->metaData(QPdfDocument::MetaDataField::Title).toString().simplified();
  m.author = doc_->metaData(QPdfDocument::MetaDataField::Author).toString().simplified();
  m.subject = doc_->metaData(QPdfDocument::MetaDataField::Subject).toString().simplified();
  return m;
}

QSizeF PdfBook::pageSize(int page) const { return doc_->pagePointSize(page); }

QString PdfBook::pageText(int page) const {
  if (page < 0 || page >= pageCount()) {
    return {};
  }
  QString t = doc_->getAllText(page).text();
  t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  t.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  return t;
}

namespace {
void walk(const QPdfBookmarkModel& model, const QModelIndex& parent, int level, QList<PdfOutlineEntry>* out,
          QPdfDocument* doc) {
  const int rows = model.rowCount(parent);
  for (int r = 0; r < rows; ++r) {
    const QModelIndex i = model.index(r, 0, parent);
    PdfOutlineEntry e;
    e.title = i.data(int(QPdfBookmarkModel::Role::Title)).toString().simplified();
    e.level = level;
    e.page = std::max(0, i.data(int(QPdfBookmarkModel::Role::Page)).toInt());
    // 0.4.1: where on the page the entry points (QtPdf gives points from the top-left), so a click lands on the
    // heading or figure rather than the top of its page.
    if (const QVariant loc = i.data(int(QPdfBookmarkModel::Role::Location)); loc.isValid() && doc) {
      const double h = doc->pagePointSize(e.page).height();
      const double py = loc.toPointF().y();
      if (h > 0 && py > 0) {
        e.y = std::clamp(py / h, 0.0, 1.0);
      }
    }
    out->append(e);
    walk(model, i, level + 1, out, doc);
  }
}
}  // namespace

int PdfPageText::toRawStart(qint64 pos) const { return pos >= 0 && pos < raw.size() ? raw[pos] : rawSize; }

int PdfPageText::toRawEnd(qint64 end) const {
  return end > 0 && end <= raw.size() ? raw[end - 1] + 1 : (end <= 0 ? 0 : rawSize);
}

qint64 PdfPageText::fromRaw(int index) const { return std::lower_bound(raw.begin(), raw.end(), index) - raw.begin(); }

PdfPageText PdfBook::anchorText(int page) const {
  PdfPageText out;
  if (page < 0 || page >= pageCount()) {
    return out;
  }
  const QString all = doc_->getAllText(page).text();
  out.rawSize = int(all.size());
  out.text.reserve(all.size());
  out.raw.reserve(all.size());
  for (int i = 0; i < all.size(); ++i) {
    const char16_t c = all.at(i).unicode();
    if (c != u'\r' && c != 0x0002 && c != 0xFFFE) {
      out.text.append(all.at(i));
      out.raw.append(i);
    }
  }
  return out;
}

QList<PdfLine> PdfBook::lines(int page, const PdfPageText& text) const {
  QList<PdfLine> out;
  const double height = pageSize(page).height();
  if (height <= 0) {
    return out;
  }
  qsizetype start = 0;
  while (start < text.text.size()) {
    qsizetype end = text.text.indexOf(u'\n', start);
    end = end < 0 ? text.text.size() : end;
    if (end > start) {
      const int raw = text.toRawStart(start);
      const QRectF r = doc_->getSelectionAtIndex(page, raw, text.toRawEnd(end) - raw).boundingRectangle();
      if (!r.isEmpty()) {
        out.append({start, end, r.top() / height, r.bottom() / height});
      }
    }
    start = end + 1;
  }
  return out;
}

QList<PdfOutlineEntry> PdfBook::outline() const {
  QPdfBookmarkModel model;
  model.setDocument(doc_.get());
  QList<PdfOutlineEntry> out;
  walk(model, QModelIndex(), 0, &out, doc_.get());
  return out;
}

QImage PdfBook::render(int page, double scale) const {
  const QSizeF pts = pageSize(page);
  if (pts.isEmpty() || scale <= 0) {
    return {};
  }
  const QSize px(std::max(1, int(pts.width() * scale + 0.5)), std::max(1, int(pts.height() * scale + 0.5)));
  QImage img = doc_->render(page, px);
  if (img.isNull()) {
    return img;
  }
  // PDFium leaves an unpainted page transparent; a page is paper, so put it on white as every PDF viewer does.
  if (img.hasAlphaChannel()) {
    QImage out(img.size(), QImage::Format_RGB32);
    out.fill(Qt::white);
    QPainter p(&out);
    p.drawImage(0, 0, img);
    p.end();
    return out;
  }
  return img;
}

QImage PdfBook::coverImage(QSize maxSize) const {
  const QSizeF pts = pageSize(0);
  if (pts.isEmpty()) {
    return {};
  }
  const double scale = std::min(maxSize.width() / pts.width(), maxSize.height() / pts.height());
  return render(0, scale);
}

}  // namespace zreader
