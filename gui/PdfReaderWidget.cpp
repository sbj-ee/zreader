#include "PdfReaderWidget.hpp"
#include "SpeechActions.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFileDialog>
#include <QHelpEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QToolTip>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPdfDocument>
#include <QPdfLink>
#include <QPdfSearchModel>
#include <QPdfSelection>
#include <QScrollBar>
#include <QSplitter>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "AnnotationExport.hpp"
#include "Anchor.hpp"
#include "NoteDialog.hpp"
#include "ReaderTheme.hpp"
#include "ReturnActivates.hpp"
#include "StyleTokens.hpp"
#include "TocMatch.hpp"

namespace zreader {
namespace {
constexpr int kOutlineIndexRole = Qt::UserRole + 9;  // index into outline_ (0.4.1)
}  // namespace

namespace {
constexpr double kMinZoom = 0.25;
constexpr double kMaxZoom = 6.0;
constexpr double kZoomStep = 1.2;

bool dialogsOn() { return !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS"); }

QString colorTitle(const QString& name) { return name.left(1).toUpper() + name.mid(1); }

QIcon swatchIcon(const QString& name) {
  QPixmap pm(14, 14);
  pm.fill(ReaderTheme::swatch(name));
  return QIcon(pm);
}

QPolygonF scaled(const QPolygonF& poly, double s, QPointF origin) {
  QPolygonF out;
  out.reserve(poly.size());
  for (const QPointF& p : poly) {
    out << origin + p * s;
  }
  return out;
}
}  // namespace

// ---------------------------------------------------------------- PdfPageView

PdfPageView::PdfPageView(QWidget* parent) : QAbstractScrollArea(parent) {
  setFocusPolicy(Qt::StrongFocus);
  setFrameShape(QFrame::NoFrame);
  viewport()->setCursor(Qt::IBeamCursor);
  // Always shown, so fit-width does not change the width it fits to (and flicker a horizontal bar on and off).
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  verticalScrollBar()->setSingleStep(40);
  horizontalScrollBar()->setSingleStep(40);
}

void PdfPageView::setBook(const PdfBook* book) {
  book_ = book;
  searchText_.clear();
  if (searchModel_) {
    searchModel_->setDocument(nullptr);
  }
  cache_.clear();
  matchCache_.clear();
  lineCache_.clear();
  marks_.clear();
  markCache_.clear();
  spokenPage_ = -1;
  spokenBounds_.clear();
  currentMatchPage_ = -1;
  currentMatch_.clear();
  clearSelection();
  anchorPage_ = 0;
  anchorY_ = 0.0;
  relayout(false);
  verticalScrollBar()->setValue(0);
  viewport()->update();
}

void PdfPageView::setThemeId(const QString& themeId) {
  themeId_ = themeId;
  viewport()->update();
}

void PdfPageView::setFit(Fit fit) {
  fit_ = fit;
  relayout();
  emit zoomChanged(zoom_);
}

void PdfPageView::setZoom(double zoom) {
  fit_ = Fit::Custom;
  zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
  relayout();
  emit zoomChanged(zoom_);
}

void PdfPageView::zoomBy(double factor) { setZoom(zoom_ * factor); }

double PdfPageView::fitZoom() const {
  if (!book_ || book_->pageCount() == 0) {
    return 1.0;
  }
  const PdfTokens& t = pdfTokens(themeId_);
  double maxW = 0, maxH = 0;
  for (int i = 0; i < book_->pageCount(); ++i) {
    const QSizeF s = book_->pageSize(i);
    maxW = std::max(maxW, s.width());
    maxH = std::max(maxH, s.height());
  }
  const double px = 96.0 / 72.0;
  const double vw = std::max(100, viewport()->width() - 2 * t.sideMargin - 1);
  const double vh = std::max(100, viewport()->height() - 2 * t.pageGap);
  double z = vw / (maxW * px);
  if (fit_ == Fit::Page) {
    z = std::min(z, vh / (maxH * px));
  }
  return std::clamp(z, kMinZoom, kMaxZoom);
}

void PdfPageView::relayout(bool keepPosition) {
  const int page = anchorPage_;
  const double pageY = anchorY_;
  pageRects_.clear();
  if (!book_) {
    contentSize_ = {};
    updateScrollBars();
    return;
  }
  if (fit_ != Fit::Custom) {
    zoom_ = fitZoom();
  }
  const PdfTokens& t = pdfTokens(themeId_);
  double maxW = 0;
  QList<QSizeF> sizes;
  for (int i = 0; i < book_->pageCount(); ++i) {
    sizes << book_->pageSize(i) * scale();
    maxW = std::max(maxW, sizes.last().width());
  }
  const double width = std::max<double>(viewport()->width(), std::ceil(maxW) + 2 * t.sideMargin);
  double y = t.pageGap;
  for (const QSizeF& s : std::as_const(sizes)) {
    pageRects_ << QRectF(std::floor((width - s.width()) / 2), y, s.width(), s.height());
    y += s.height() + t.pageGap;
  }
  contentSize_ = QSizeF(width, y);
  updateScrollBars();
  if (keepPosition) {
    goToPage(page, pageY);
  }
  viewport()->update();
}

void PdfPageView::updateScrollBars() {
  const QSize vp = viewport()->size();
  verticalScrollBar()->setPageStep(vp.height());
  horizontalScrollBar()->setPageStep(vp.width());
  verticalScrollBar()->setRange(0, std::max(0, int(std::ceil(contentSize_.height())) - vp.height()));
  horizontalScrollBar()->setRange(0, std::max(0, int(std::floor(contentSize_.width())) - vp.width()));
}

QRectF PdfPageView::pageRect(int page) const {
  return page >= 0 && page < pageRects_.size() ? pageRects_[page] : QRectF();
}

int PdfPageView::currentPage() const {
  const double top = verticalScrollBar()->value() + 1;
  for (int i = 0; i < pageRects_.size(); ++i) {
    if (pageRects_[i].bottom() + pdfTokens(themeId_).pageGap / 2.0 > top) {
      return i;
    }
  }
  return std::max(0, int(pageRects_.size()) - 1);
}

double PdfPageView::currentPageY() const {
  const QRectF r = pageRect(currentPage());
  if (r.isEmpty()) {
    return 0.0;
  }
  return std::clamp((verticalScrollBar()->value() - r.top()) / r.height(), 0.0, 1.0);
}

double PdfPageView::progress() const {
  if (pageRects_.isEmpty()) {
    return 0.0;
  }
  if (verticalScrollBar()->value() >= verticalScrollBar()->maximum() && verticalScrollBar()->maximum() > 0) {
    return 1.0;
  }
  return std::clamp((currentPage() + currentPageY()) / pageRects_.size(), 0.0, 1.0);
}

void PdfPageView::goToPage(int page, double pageY) {
  anchorPage_ = std::max(0, page);
  anchorY_ = std::clamp(pageY, 0.0, 1.0);
  if (pageRects_.isEmpty()) {
    return;
  }
  const QRectF r = pageRect(std::min(anchorPage_, int(pageRects_.size()) - 1));
  restoring_ = true;
  const int target = pageY > 0 ? int(std::round(r.top() + pageY * r.height()))
                               : int(r.top() - pdfTokens(themeId_).pageGap / 2);
  verticalScrollBar()->setValue(std::max(0, target));
  restoring_ = false;
  viewport()->update();
  emit positionChanged();
}

void PdfPageView::updateAnchor() {
  if (!restoring_ && !pageRects_.isEmpty()) {
    anchorPage_ = currentPage();
    anchorY_ = currentPageY();
  }
}

void PdfPageView::scrollContentsBy(int, int) {
  updateAnchor();
  viewport()->update();
  emit positionChanged();
}

void PdfPageView::resizeEvent(QResizeEvent* event) {
  QAbstractScrollArea::resizeEvent(event);
  relayout();
  if (fit_ != Fit::Custom) {
    emit zoomChanged(zoom_);
  }
}

QImage PdfPageView::pageImage(int page) {
  const double dpr = devicePixelRatioF();
  const qint64 key = qint64(page) * 1000000 + qint64(std::lround(scale() * dpr * 1000));
  if (QImage* img = cache_.object(key)) {
    return *img;
  }
  QImage img = book_->render(page, scale() * dpr);
  img.setDevicePixelRatio(dpr);
  const QImage copy = img;
  cache_.insert(key, new QImage(std::move(img)), std::max<qint64>(1, copy.sizeInBytes()));
  return copy;
}

const QList<QPolygonF>& PdfPageView::matchesOn(int page) const {
  auto it = matchCache_.find(page);
  if (it != matchCache_.end()) {
    return *it;
  }
  QList<QPolygonF> polys;
  if (book_ && !searchText_.isEmpty() && searchModel_) {
    for (const QPdfLink& link : searchModel_->resultsOnPage(page)) {
      QPolygonF poly;
      for (const QRectF& r : link.rectangles()) {
        poly = poly.united(QPolygonF(r));
      }
      if (!poly.isEmpty()) {
        polys << poly;
      }
    }
  }
  return *matchCache_.insert(page, polys);
}

const QList<QRectF>& PdfPageView::lineBoxes(int page) const {
  auto it = lineCache_.find(page);
  if (it != lineCache_.end()) {
    return *it;
  }
  QList<QRectF> boxes;
  if (book_) {
    const QString text = book_->document()->getAllText(page).text();  // raw: indices match PDFium's
    qsizetype start = 0;
    while (start < text.size()) {
      qsizetype end = start;
      while (end < text.size() && text[end] != QLatin1Char('\n') && text[end] != QLatin1Char('\r')) {
        ++end;
      }
      if (end > start) {
        const QRectF r = book_->document()->getSelectionAtIndex(page, int(start), int(end - start)).boundingRectangle();
        if (!r.isEmpty()) {
          boxes << r;
        }
      }
      start = end + 1;
    }
  }
  return *lineCache_.insert(page, boxes);
}

// PDFium selects only between points that are on (or very near) characters; a drag that starts in a margin or
// between lines is moved onto the nearest line: to its start when it begins there, to its end when it ends there.
QPointF PdfPageView::snapToText(int page, QPointF pt, bool isEnd) const {
  const QList<QRectF>& lines = lineBoxes(page);
  if (lines.isEmpty()) {
    return pt;
  }
  const QRectF* target = nullptr;
  for (const QRectF& r : lines) {
    if (pt.y() >= r.top() && pt.y() <= r.bottom()) {
      target = &r;
      break;
    }
  }
  bool before = false, after = false;
  if (!target) {
    // between lines: an end point takes the line above it, a start point the line below it
    const QRectF* above = nullptr;
    const QRectF* below = nullptr;
    for (const QRectF& r : lines) {
      if (r.bottom() < pt.y() && (!above || r.bottom() > above->bottom())) {
        above = &r;
      }
      if (r.top() > pt.y() && (!below || r.top() < below->top())) {
        below = &r;
      }
    }
    if (isEnd) {
      target = above ? above : below;
      after = above != nullptr;
      before = !after;
    } else {
      target = below ? below : above;
      before = below != nullptr;
      after = !before;
    }
  }
  const double y = target->center().y();
  double x = std::clamp(pt.x(), target->left() + 0.5, target->right() - 0.5);
  if (before) {
    x = target->left() + 0.5;
  } else if (after) {
    x = target->right() - 0.5;
  }
  return {x, y};
}

void PdfPageView::setSearchText(const QString& text) {
  searchText_ = text.trimmed();
  if (!searchModel_) {
    searchModel_ = new QPdfSearchModel(this);
  }
  searchModel_->setDocument(book_ && !searchText_.isEmpty() ? book_->document() : nullptr);
  searchModel_->setSearchString(searchText_);
  matchCache_.clear();
  currentMatchPage_ = -1;
  currentMatch_.clear();
  viewport()->update();
}

bool PdfPageView::showMatch(int page, int nth) {
  const QList<QPolygonF>& m = matchesOn(page);
  if (m.isEmpty()) {
    goToPage(page);
    return false;
  }
  currentMatchPage_ = page;
  currentMatch_ = m.value(std::clamp(nth, 0, int(m.size()) - 1));
  const QRectF r = pageRect(page);
  const QRectF hit = scaled(currentMatch_, scale(), r.topLeft()).boundingRect();
  // the hit a third of the way down, but the top of its page in view when the hit is near the top of the page
  const int target = int(std::max(hit.top() - viewport()->height() / 3.0, r.top() - pdfTokens(themeId_).pageGap / 2.0));
  verticalScrollBar()->setValue(std::max(0, target));
  if (hit.left() < horizontalScrollBar()->value() || hit.right() > horizontalScrollBar()->value() + viewport()->width()) {
    horizontalScrollBar()->setValue(int(hit.center().x() - viewport()->width() / 2));
  }
  viewport()->update();
  return true;
}

void PdfPageView::paintEvent(QPaintEvent*) {
  QPainter p(viewport());
  const PdfTokens& t = pdfTokens(themeId_);
  p.fillRect(viewport()->rect(), t.surround);
  if (!book_) {
    return;
  }
  const QPointF offset(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
  const QRectF visible(-offset, QSizeF(viewport()->size()));
  for (int i = 0; i < pageRects_.size(); ++i) {
    const QRectF r = pageRects_[i];
    if (r.bottom() < visible.top() - t.shadowPx) {
      continue;
    }
    if (r.top() > visible.bottom()) {
      break;
    }
    const QRectF vr = r.translated(offset);
    // The shadow: a few soft offsets under the page.
    for (int k = t.shadowPx; k > 0; k -= 2) {
      QColor c = t.pageShadow;
      c.setAlphaF(c.alphaF() * (1.0 - double(k) / (t.shadowPx + 1)) * 0.6);
      p.fillRect(vr.adjusted(-k / 2.0, 0, k / 2.0, k), c);
    }
    p.drawImage(vr.topLeft(), pageImage(i));  // the page exactly as the PDF draws it
    p.setPen(QPen(t.pageBorder, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(vr.adjusted(-0.5, -0.5, 0.5, 0.5));
    p.setPen(Qt::NoPen);
    for (const PdfMark& m : std::as_const(marks_)) {
      if (m.page != i) {
        continue;
      }
      // Multiplied, like a marker pen: the text under it stays as dark as the page draws it.
      QColor fill = ReaderTheme::swatch(m.color);
      fill.setAlphaF(0.42);
      p.setCompositionMode(QPainter::CompositionMode_Multiply);
      p.setBrush(fill);
      const QList<QPolygonF> polys = markPolygons(m.id);
      for (const QPolygonF& poly : polys) {
        p.drawPolygon(scaled(poly, scale(), vr.topLeft()));
      }
      p.setCompositionMode(QPainter::CompositionMode_SourceOver);
      if (!m.note.isEmpty()) {
        p.setPen(QPen(ReaderTheme::swatch(m.color).darker(160), 1.5, Qt::DotLine));
        for (const QPolygonF& poly : polys) {
          const QRectF b = scaled(poly, scale(), vr.topLeft()).boundingRect();
          p.drawLine(b.bottomLeft(), b.bottomRight());
        }
        p.setPen(Qt::NoPen);
      }
    }
    if (i == spokenPage_) {
      // The page keeps its own colours, so the tint is the light theme's in every theme.
      QColor fill = readerThemeById(QStringLiteral("light")).accent;
      fill.setAlphaF(0.28F);
      p.setBrush(fill);
      for (const QPolygonF& poly : std::as_const(spokenBounds_)) {
        const QPolygonF drawn = scaled(poly, scale(), vr.topLeft());
        p.drawPolygon(drawn);
        const QRectF b = drawn.boundingRect();
        p.fillRect(QRectF(b.left(), b.bottom(), b.width(), 2), readerThemeById(QStringLiteral("light")).accent);
      }
    }
    if (!searchText_.isEmpty()) {
      p.setBrush(t.searchHit);
      for (const QPolygonF& poly : matchesOn(i)) {
        p.drawPolygon(scaled(poly, scale(), vr.topLeft()));
      }
      if (i == currentMatchPage_ && !currentMatch_.isEmpty()) {
        p.setBrush(t.currentHit);
        p.drawPolygon(scaled(currentMatch_, scale(), vr.topLeft()));
      }
    }
    if (i == selPage_) {
      p.setBrush(t.selection);
      for (const QPolygonF& poly : std::as_const(selBounds_)) {
        p.drawPolygon(scaled(poly, scale(), vr.topLeft()));
      }
    }
  }
}

void PdfPageView::setSpoken(int page, int rawStart, int rawEnd) {
  spokenPage_ = -1;
  spokenBounds_.clear();
  if (book_ && page >= 0 && page < pageRects_.size() && rawEnd > rawStart) {
    spokenPage_ = page;
    spokenBounds_ = book_->document()->getSelectionAtIndex(page, rawStart, rawEnd - rawStart).bounds();
  }
  const QRectF r = spokenRect();
  if (!r.isEmpty()) {
    const double top = verticalScrollBar()->value();
    if (r.top() < top || r.bottom() > top + viewport()->height()) {
      verticalScrollBar()->setValue(std::max(0, int(r.top() - viewport()->height() * 0.15)));
    }
    const double left = horizontalScrollBar()->value();
    if (r.left() < left || r.right() > left + viewport()->width()) {
      horizontalScrollBar()->setValue(int(r.left() - 8));
    }
  }
  viewport()->update();
}

QRectF PdfPageView::spokenRect() const {
  QRectF out;
  for (const QPolygonF& poly : spokenBounds_) {
    out = out.united(scaled(poly, scale(), pageRect(spokenPage_).topLeft()).boundingRect());
  }
  return out;
}

int PdfPageView::pageAt(QPointF content) const {
  for (int i = 0; i < pageRects_.size(); ++i) {
    if (pageRects_[i].contains(content)) {
      return i;
    }
  }
  return -1;
}

QPointF PdfPageView::toPagePoint(int page, QPointF content) const {
  const QRectF r = pageRect(page);
  QPointF p = (content - r.topLeft()) / scale();
  const QSizeF s = r.size() / scale();
  return {std::clamp(p.x(), 0.0, s.width()), std::clamp(p.y(), 0.0, s.height())};
}

void PdfPageView::clearSelection() {
  const bool had = !selectedText_.isEmpty();
  selPage_ = -1;
  selBounds_.clear();
  selectedText_.clear();
  viewport()->update();
  if (had) {
    emit selectionChanged(false);
  }
}

void PdfPageView::mousePressEvent(QMouseEvent* event) {
  setFocus();
  if (event->button() != Qt::LeftButton || !book_) {
    return;
  }
  clearSelection();
  const QPointF content = event->position() + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
  const int page = pageAt(content);
  if (page < 0) {
    return;
  }
  selecting_ = true;
  selPage_ = page;
  selStart_ = selEnd_ = toPagePoint(page, content);
}

void PdfPageView::mouseMoveEvent(QMouseEvent* event) {
  if (!selecting_ || !book_) {
    return;
  }
  const QPointF content = event->position() + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
  selEnd_ = toPagePoint(selPage_, content);  // a selection stays on the page it started on
  const QPdfSelection sel =
      book_->document()->getSelection(selPage_, snapToText(selPage_, selStart_, false), snapToText(selPage_, selEnd_, true));
  selBounds_ = sel.bounds();
  selectedText_ = sel.text();
  selStartIndex_ = sel.startIndex();
  selEndIndex_ = sel.startIndex() + int(selectedText_.size());
  selectedText_.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  viewport()->update();
}

void PdfPageView::mouseReleaseEvent(QMouseEvent* event) {
  if (selecting_) {
    mouseMoveEvent(event);
    selecting_ = false;
    emit selectionChanged(!selectedText_.isEmpty());
  }
}

void PdfPageView::setMarks(const QList<PdfMark>& marks) {
  marks_ = marks;
  markCache_.clear();
  viewport()->update();
}

QList<QPolygonF> PdfPageView::markPolygons(qint64 id) const {
  const auto it = markCache_.constFind(id);
  if (it != markCache_.constEnd()) {
    return *it;
  }
  for (const PdfMark& m : marks_) {
    if (m.id == id && book_) {
      return *markCache_.insert(
          id, book_->document()->getSelectionAtIndex(m.page, m.rawStart, m.rawEnd - m.rawStart).bounds());
    }
  }
  return {};
}

qint64 PdfPageView::markAt(const QPoint& viewportPos) const {
  const QPointF content = QPointF(viewportPos) + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
  const int page = pageAt(content);
  if (page < 0) {
    return 0;
  }
  const QPointF pt = toPagePoint(page, content);
  qint64 best = 0;
  int bestLength = 0;
  for (const PdfMark& m : marks_) {
    if (m.page != page || (best != 0 && m.rawEnd - m.rawStart >= bestLength)) {
      continue;  // of two that overlap, the shorter one is the one pointed at
    }
    for (const QPolygonF& poly : markPolygons(m.id)) {
      if (poly.boundingRect().contains(pt)) {
        best = m.id;
        bestLength = m.rawEnd - m.rawStart;
        break;
      }
    }
  }
  return best;
}

void PdfPageView::goToMark(qint64 id) {
  for (const PdfMark& m : std::as_const(marks_)) {
    if (m.id != id) {
      continue;
    }
    const QList<QPolygonF> polys = markPolygons(id);
    const QRectF r = pageRect(m.page);
    if (polys.isEmpty() || r.isEmpty()) {
      goToPage(m.page);
      return;
    }
    const QRectF hit = scaled(polys.first(), scale(), r.topLeft()).boundingRect();
    verticalScrollBar()->setValue(std::max(0, int(hit.top() - viewport()->height() / 3.0)));
    if (hit.left() < horizontalScrollBar()->value() || hit.left() > horizontalScrollBar()->value() + viewport()->width()) {
      horizontalScrollBar()->setValue(int(hit.left()) - pdfTokens(themeId_).sideMargin);
    }
    return;
  }
}

bool PdfPageView::viewportEvent(QEvent* event) {
  if (event->type() == QEvent::ToolTip) {
    auto* help = static_cast<QHelpEvent*>(event);
    const qint64 id = markAt(help->pos());
    for (const PdfMark& m : std::as_const(marks_)) {
      if (m.id == id && !m.note.isEmpty()) {
        QToolTip::showText(help->globalPos(), m.note, viewport());
        return true;
      }
    }
    QToolTip::hideText();
    return true;
  }
  return QAbstractScrollArea::viewportEvent(event);
}

void PdfPageView::contextMenuEvent(QContextMenuEvent* event) { emit contextMenuRequested(event->pos()); }

void PdfPageView::wheelEvent(QWheelEvent* event) {
  if (event->modifiers() & Qt::ControlModifier) {
    const int steps = event->angleDelta().y() / 120;
    if (steps != 0) {
      zoomBy(std::pow(kZoomStep, steps));
    }
    event->accept();
    return;
  }
  QAbstractScrollArea::wheelEvent(event);
}

void PdfPageView::keyPressEvent(QKeyEvent* event) {
  QScrollBar* v = verticalScrollBar();
  switch (event->key()) {
    case Qt::Key_Space:
      v->setValue(v->value() + ((event->modifiers() & Qt::ShiftModifier) ? -1 : 1) * (v->pageStep() - 40));
      return;
    case Qt::Key_PageDown:
    case Qt::Key_Right:
      if (event->key() == Qt::Key_Right && horizontalScrollBar()->maximum() > 0) {
        break;
      }
      goToPage(std::min(currentPage() + 1, pageCount() - 1));
      return;
    case Qt::Key_PageUp:
    case Qt::Key_Left:
      if (event->key() == Qt::Key_Left && horizontalScrollBar()->maximum() > 0) {
        break;
      }
      goToPage(currentPageY() > 0.02 ? currentPage() : std::max(0, currentPage() - 1));
      return;
    case Qt::Key_Home:
      goToPage(0);
      return;
    case Qt::Key_End:
      v->setValue(v->maximum());
      return;
    default:
      break;
  }
  QAbstractScrollArea::keyPressEvent(event);
}

// ---------------------------------------------------------------- PdfReaderWidget

PdfReaderWidget::PdfReaderWidget(Library* library, QWidget* parent) : QWidget(parent), library_(library) {
  buildUi();
  saveTimer_.setSingleShot(true);
  saveTimer_.setInterval(800);
  connect(&saveTimer_, &QTimer::timeout, this, &PdfReaderWidget::saveState);
}

PdfReaderWidget::~PdfReaderWidget() {
  // Closing scrolls the view back to the top. When the whole window is going away, nobody must be told: the main
  // window is already half destroyed (a PDF left open and scrolled crashed on quit).
  view_->disconnect(this);
  closeBook();
}

void PdfReaderWidget::buildUi() {
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  toolbar_ = new QToolBar(tr("PDF"), this);
  toolbar_->setObjectName(QStringLiteral("pdfToolbar"));
  toolbar_->setIconSize(QSize(18, 18));
  const auto add = [this](const QString& text, const QKeySequence& key, auto slot, const char* icon = nullptr) {
    QAction* a = toolbar_->addAction(icon ? QIcon::fromTheme(QLatin1String(icon)) : QIcon(), text);
    a->setShortcut(key);
    a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    a->setToolTip(key.isEmpty() ? text : QStringLiteral("%1 (%2)").arg(text, key.toString(QKeySequence::NativeText)));
    connect(a, &QAction::triggered, this, slot);
    addAction(a);  // on the toolbar alone, the shortcut would only work while the toolbar had the focus
    return a;
  };
  // 0.4.3: labelled like the ePub reader's Library button; Esc (and Alt+Left) go back. With text selected, Esc clears
  // the selection first, as before.
  libraryAction_ = add(tr("Library"), QKeySequence(Qt::ALT | Qt::Key_Left), [this] {
    if (view_->selectedText().isEmpty()) {
      emit backRequested();
    } else {
      view_->clearSelection();
    }
  }, "go-previous");
  libraryAction_->setShortcuts({QKeySequence(Qt::Key_Escape), QKeySequence(Qt::ALT | Qt::Key_Left)});
  libraryAction_->setToolTip(tr("Back to the library (Esc)"));
  if (auto* b = qobject_cast<QToolButton*>(toolbar_->widgetForAction(libraryAction_))) {
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  }
  contentsAction_ = add(tr("Contents"), QKeySequence(Qt::CTRL | Qt::Key_T), [this](bool on) { showContents(on); });
  contentsAction_->setCheckable(true);
  bookmarkAction_ = add(tr("Bookmark"), QKeySequence(Qt::CTRL | Qt::Key_D), [this] { toggleBookmark(); });
  bookmarkAction_->setCheckable(true);
  highlightAction_ = add(tr("Highlight"), QKeySequence(Qt::CTRL | Qt::Key_H), [this] {
    if (highlightSelection() == 0) {
      emit statusMessage(tr("Select some text first."));
    }
  });
  auto* colors = new QMenu(this);
  for (const QString& name : annotationColors()) {
    colors->addAction(swatchIcon(name), colorTitle(name), this, [this, name] {
      if (highlightSelection(name) == 0) {
        emit statusMessage(tr("Select some text first."));
      }
    });
  }
  highlightAction_->setMenu(colors);
  if (auto* b = qobject_cast<QToolButton*>(toolbar_->widgetForAction(highlightAction_))) {
    b->setPopupMode(QToolButton::MenuButtonPopup);
  }
  noteAction_ = add(tr("Add note"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { addNoteToSelection(); });
  highlightsAction_ = add(tr("Highlights"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H), [this] {
    if (side_->isVisible() && side_->currentWidget() == highlightsPage_) {
      showContents(false);
    } else {
      side_->setCurrentWidget(highlightsPage_);
      showContents(true);
    }
  });
  add(tr("All annotations"), QKeySequence(), [this] { emit allAnnotationsRequested(); });
  toolbar_->addSeparator();
  buildSpeechActions();
  toolbar_->addAction(speechActions_->read);
  toolbar_->addAction(speechActions_->stop);
  if (auto* b = qobject_cast<QToolButton*>(toolbar_->widgetForAction(speechActions_->read))) {
    // On the button, not on the action: `read` is in this menu, and a menu inside itself makes Qt recurse until it
    // crashes when the desktop has a global menu bar.
    b->setMenu(speechActions_->menu);
    b->setPopupMode(QToolButton::MenuButtonPopup);
  }
  add(tr("Zoom out"), QKeySequence::ZoomOut, [this] { view_->zoomBy(1.0 / kZoomStep); }, "zoom-out");
  zoomLabel_ = new QLabel(QStringLiteral("100%"), toolbar_);
  zoomLabel_->setMinimumWidth(48);
  zoomLabel_->setAlignment(Qt::AlignCenter);
  toolbar_->addWidget(zoomLabel_);
  add(tr("Zoom in"), QKeySequence::ZoomIn, [this] { view_->zoomBy(kZoomStep); }, "zoom-in");
  fitWidthAction_ = add(tr("Fit width"), QKeySequence(Qt::CTRL | Qt::Key_2), [this] { view_->setFit(PdfPageView::Fit::Width); });
  fitPageAction_ = add(tr("Fit page"), QKeySequence(Qt::CTRL | Qt::Key_0), [this] { view_->setFit(PdfPageView::Fit::Page); });
  fitWidthAction_->setCheckable(true);
  fitPageAction_->setCheckable(true);
  add(tr("Copy"), QKeySequence::Copy, [this] { copySelection(); });
  auto* spacer = new QWidget(toolbar_);
  spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  toolbar_->addWidget(spacer);
  searchBox_ = new QLineEdit(toolbar_);
  searchBox_->setPlaceholderText(tr("Search this PDF"));
  searchBox_->setClearButtonEnabled(true);
  searchBox_->setMaximumWidth(260);
  toolbar_->addWidget(searchBox_);
  connect(searchBox_, &QLineEdit::returnPressed, this, [this] { search(searchBox_->text()); });
  QAction* find = new QAction(this);
  find->setShortcut(QKeySequence::Find);
  find->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  connect(find, &QAction::triggered, this, [this] {
    searchBox_->setFocus();
    searchBox_->selectAll();
  });
  addAction(find);
  layout->addWidget(toolbar_);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  side_ = new QTabWidget(splitter_);
  side_->setDocumentMode(true);
  toc_ = new QTreeWidget(side_);
  toc_->setHeaderHidden(true);
  toc_->setColumnCount(2);
  toc_->header()->setStretchLastSection(false);
  toc_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  toc_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  bookmarks_ = new QListWidget(side_);
  hits_ = new QListWidget(side_);
  hits_->setWordWrap(true);
  side_->addTab(toc_, tr("Contents"));
  side_->addTab(bookmarks_, tr("Bookmarks"));
  side_->addTab(hits_, tr("Search"));
  highlightsPage_ = new QWidget(side_);
  auto* hl = new QVBoxLayout(highlightsPage_);
  hl->setContentsMargins(0, 0, 0, 0);
  highlightFilter_ = new QLineEdit(highlightsPage_);
  highlightFilter_->setPlaceholderText(tr("Filter highlights and notes"));
  highlightFilter_->setClearButtonEnabled(true);
  highlights_ = new QListWidget(highlightsPage_);
  highlights_->setWordWrap(true);
  highlights_->setContextMenuPolicy(Qt::CustomContextMenu);
  auto* exportButton = new QPushButton(tr("Export…"), highlightsPage_);
  exportButton->setToolTip(tr("Save this book's highlights, notes and bookmarks as Markdown or HTML"));
  hl->addWidget(highlightFilter_);
  hl->addWidget(highlights_, 1);
  hl->addWidget(exportButton);
  side_->addTab(highlightsPage_, tr("Highlights"));
  connect(highlightFilter_, &QLineEdit::textChanged, this, [this] { filterHighlights(); });
  connect(highlights_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem* it) { showAnnotation(it->data(Qt::UserRole).toLongLong()); });
  connect(highlights_, &QListWidget::itemActivated, this,
          [this](QListWidgetItem* it) { showAnnotation(it->data(Qt::UserRole).toLongLong()); });
  connect(highlights_, &QListWidget::customContextMenuRequested, this, &PdfReaderWidget::highlightListMenu);
  connect(exportButton, &QPushButton::clicked, this, &PdfReaderWidget::exportAnnotations);
  view_ = new PdfPageView(splitter_);
  splitter_->addWidget(side_);
  splitter_->addWidget(view_);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes({330, 830});  // room for all four tabs
  side_->hide();
  layout->addWidget(splitter_, 1);
  setFocusProxy(view_);
  connect(view_, &PdfPageView::contextMenuRequested, this, [this](const QPoint& pos) {
    std::unique_ptr<QMenu> menu(buildContextMenu(pos));
    if (!menu->isEmpty()) {
      menu->exec(view_->viewport()->mapToGlobal(pos));
    }
  });

  returnActivates(toc_);
  returnActivates(highlights_);
  connect(toc_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it) { goToOutlineItem(it); });
  connect(toc_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) { goToOutlineItem(it); });
  connect(bookmarks_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem* it) {
            stopReading();
            view_->goToPage(it->data(Qt::UserRole).toInt(), it->data(Qt::UserRole + 1).toDouble());
          });
  connect(hits_, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
    stopReading();
    view_->showMatch(it->data(Qt::UserRole).toInt());
  });
  connect(view_, &PdfPageView::positionChanged, this, [this] {
    syncActions();
    syncContents();
    emit positionChanged();
    saveTimer_.start();
  });
  connect(view_, &PdfPageView::zoomChanged, this, [this](double z) {
    zoomLabel_->setText(QStringLiteral("%1%").arg(std::lround(z * 100)));
    syncActions();
    saveTimer_.start();
  });
}

bool PdfReaderWidget::openBook(qint64 bookId, QString* error) {
  closeBook();
  const std::optional<BookFile> file = library_->bookFile(bookId, QStringLiteral("pdf"));
  if (!file) {
    if (error) {
      *error = tr("This book has no PDF.");
    }
    return false;
  }
  QString why;
  std::unique_ptr<PdfBook> book = PdfBook::open(file->filePath, &why);
  if (!book) {
    if (error) {
      *error = tr("Could not open the PDF: %1").arg(why);
    }
    return false;
  }
  book_ = std::move(book);
  bookId_ = bookId;
  const std::optional<BookRecord> rec = library_->book(bookId);
  title_ = rec ? rec->title : QFileInfo(file->filePath).completeBaseName();
  const std::optional<PdfState> st = library_->pdfState(bookId);
  if (st) {
    if (st->fit == QLatin1String("page")) {
      view_->setFit(PdfPageView::Fit::Page);
    } else if (st->fit == QLatin1String("custom")) {
      view_->setZoom(st->zoom);
    } else {
      view_->setFit(PdfPageView::Fit::Width);
    }
  } else {
    view_->setFit(PdfPageView::Fit::Width);
  }
  view_->setBook(book_.get());
  view_->goToPage(st ? st->page : 0, st ? st->pageY : 0.0);
  searchBox_->clear();
  hits_->clear();
  view_->setSearchText(QString());
  fillContents();
  fillBookmarks();
  highlightFilter_->clear();
  refreshHighlights();
  syncActions();
  view_->setFocus();
  emit positionChanged();
  return true;
}

void PdfReaderWidget::closeBook() {
  if (!book_) {
    return;
  }
  stopReading();
  saveTimer_.stop();
  saveState();
  view_->setBook(nullptr);
  book_.reset();
  bookId_ = 0;
  title_.clear();
  outline_.clear();
  toc_->clear();
  bookmarks_->clear();
  hits_->clear();
  highlights_->clear();
}

void PdfReaderWidget::saveState() {
  if (!book_ || !library_) {
    return;
  }
  PdfState s;
  s.bookId = bookId_;
  s.page = view_->currentPage();
  s.pageY = view_->currentPageY();
  s.zoom = view_->zoom();
  s.fit = view_->fit() == PdfPageView::Fit::Page ? QStringLiteral("page")
          : view_->fit() == PdfPageView::Fit::Custom ? QStringLiteral("custom")
                                                      : QStringLiteral("width");
  s.progress = view_->progress();
  s.finished = s.progress >= 0.999;
  s.updatedAt = QDateTime::currentSecsSinceEpoch();
  library_->savePdfState(s);
}

QString PdfReaderWidget::positionText() const {
  if (!book_) {
    return {};
  }
  return tr("Page %1 of %2 · %3%")
      .arg(view_->currentPage() + 1)
      .arg(book_->pageCount())
      .arg(std::lround(view_->progress() * 100));
}

void PdfReaderWidget::setThemeId(const QString& themeId) { view_->setThemeId(themeId); }

void PdfReaderWidget::fillContents() {
  toc_->clear();
  QList<QTreeWidgetItem*> parents;
  outline_ = book_->outline();
  for (int i = 0; i < outline_.size(); ++i) {
    const PdfOutlineEntry& e = outline_.at(i);
    auto* item = new QTreeWidgetItem({e.title, QString::number(e.page + 1)});
    item->setData(0, Qt::UserRole, e.page);
    item->setData(0, kOutlineIndexRole, i);
    item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
    parents.resize(std::min<qsizetype>(parents.size(), e.level));
    if (parents.isEmpty()) {
      toc_->addTopLevelItem(item);
    } else {
      parents.last()->addChild(item);
    }
    parents << item;
  }
  toc_->expandToDepth(0);
  if (toc_->topLevelItemCount() == 0) {
    auto* none = new QTreeWidgetItem({tr("This PDF has no outline.")});
    none->setFlags(Qt::NoItemFlags);
    toc_->addTopLevelItem(none);
  }
}

// 0.4.1: an outline entry goes to its position on the page (a figure or a heading low on the page is shown, not
// only the top of its page), a little above it so the heading or caption line is not cut.
void PdfReaderWidget::goToOutlineItem(QTreeWidgetItem* it) {
  stopReading();
  const QVariant idx = it ? it->data(0, kOutlineIndexRole) : QVariant();
  if (!idx.isValid() || idx.toInt() < 0 || idx.toInt() >= outline_.size()) {
    if (it) {
      view_->goToPage(it->data(0, Qt::UserRole).toInt());
    }
    return;
  }
  const PdfOutlineEntry& e = outline_.at(idx.toInt());
  view_->goToPage(e.page, e.y > 0.03 ? e.y - 0.02 : 0.0);
}

// 0.4.1: Contents follows the page shown, choosing the deepest outline entry on the latest page at or before it, and
// keeping the entry the user clicked while it still matches (a click on a section never falls back to its chapter).
void PdfReaderWidget::syncContents() {
  if (!book_ || outline_.isEmpty()) {
    return;
  }
  QTreeWidgetItem* current = toc_->currentItem();
  const QVariant cur = current ? current->data(0, kOutlineIndexRole) : QVariant();
  // "Reached" = in the top third of the view, as readers judge "the section I'm in".
  const int page = view_->currentPage();
  const QRectF pr = view_->pageRect(page);
  const double look = pr.height() > 0 ? view_->viewport()->height() / 3.0 / pr.height() : 0.0;
  const int best = bestPdfOutlineIndex(outline_, page, cur.isValid() ? cur.toInt() : -1, view_->currentPageY() + look);
  if (best < 0) {
    return;
  }
  for (QTreeWidgetItemIterator it(toc_); *it; ++it) {
    const QVariant idx = (*it)->data(0, kOutlineIndexRole);
    if (idx.isValid() && idx.toInt() == best) {
      if (*it != current) {
        QSignalBlocker block(toc_);
        toc_->setCurrentItem(*it);
      }
      toc_->scrollToItem(*it);
      return;
    }
  }
}

int PdfReaderWidget::tocEntryCount() const {
  int n = 0;
  for (QTreeWidgetItemIterator it(toc_); *it; ++it) {
    n += ((*it)->flags() & Qt::ItemIsEnabled) ? 1 : 0;
  }
  return n;
}

void PdfReaderWidget::fillBookmarks() {
  bookmarks_->clear();
  for (const Bookmark& b : library_->pdfBookmarks(bookId_)) {
    const int page = pdfPageFromHref(b.spineHref);
    auto* item = new QListWidgetItem(b.label.isEmpty() ? tr("Page %1").arg(page + 1) : b.label, bookmarks_);
    item->setData(Qt::UserRole, page);
    item->setData(Qt::UserRole + 1, double(b.charOffset) / 1000.0);
    item->setData(Qt::UserRole + 2, b.id);
    item->setToolTip(b.snippet);
  }
}

bool PdfReaderWidget::currentPageBookmarked() const {
  const int page = view_->currentPage();
  for (int i = 0; i < bookmarks_->count(); ++i) {
    if (bookmarks_->item(i)->data(Qt::UserRole).toInt() == page) {
      return true;
    }
  }
  return false;
}

void PdfReaderWidget::toggleBookmark() {
  if (!book_) {
    return;
  }
  const int page = view_->currentPage();
  for (int i = 0; i < bookmarks_->count(); ++i) {
    if (bookmarks_->item(i)->data(Qt::UserRole).toInt() == page) {
      library_->removeBookmark(bookmarks_->item(i)->data(Qt::UserRole + 2).toLongLong());
      fillBookmarks();
      syncActions();
      emit statusMessage(tr("Bookmark on page %1 removed.").arg(page + 1));
      return;
    }
  }
  Bookmark b;
  b.bookId = bookId_;
  b.spineHref = pdfPageHref(page);
  b.charOffset = std::lround(view_->currentPageY() * 1000);
  b.snippet = book_->pageText(page).simplified().left(160);
  b.label = tr("Page %1").arg(page + 1);
  b.createdAt = QDateTime::currentSecsSinceEpoch();
  library_->addBookmark(b);
  fillBookmarks();
  syncActions();
  emit statusMessage(tr("Bookmarked page %1.").arg(page + 1));
}

void PdfReaderWidget::search(const QString& query) {
  hits_->clear();
  const QString q = query.trimmed();
  searchBox_->setText(q);
  view_->setSearchText(q);
  if (!book_ || q.isEmpty()) {
    return;
  }
  stopReading();
  const QList<TextHit> hits = library_->searchInPdf(bookId_, q);
  for (const TextHit& h : hits) {
    QString snip = h.snippet;
    snip.replace(kHitStart, QChar(0x00AB)).replace(kHitEnd, QChar(0x00BB));
    auto* item = new QListWidgetItem(tr("Page %1 — %2").arg(h.spineIndex + 1).arg(snip.simplified()), hits_);
    item->setData(Qt::UserRole, h.spineIndex);
  }
  side_->setCurrentWidget(hits_);
  showContents(true);
  if (hits.isEmpty()) {
    emit statusMessage(tr("No matches for \"%1\".").arg(q));
    return;
  }
  hits_->setCurrentRow(0);
  view_->showMatch(hits.first().spineIndex);
  emit statusMessage(tr("%n passage(s) match \"%1\".", nullptr, int(hits.size())).arg(q));
}

int PdfReaderWidget::searchHitCount() const { return hits_->count(); }

void PdfReaderWidget::copySelection() const {
  if (!view_->selectedText().isEmpty()) {
    QApplication::clipboard()->setText(view_->selectedText());
  } else if (searchBox_->hasFocus()) {
    searchBox_->copy();
  }
}

void PdfReaderWidget::showContents(bool on) {
  side_->setVisible(on);
  contentsAction_->setChecked(on);
}

void PdfReaderWidget::syncActions() {
  bookmarkAction_->setChecked(currentPageBookmarked());
  fitWidthAction_->setChecked(view_->fit() == PdfPageView::Fit::Width);
  fitPageAction_->setChecked(view_->fit() == PdfPageView::Fit::Page);
}

void PdfReaderWidget::refreshBookmarks() {
  if (book_) {
    fillBookmarks();
    syncActions();
  }
}

// Each highlight is found on its page by its stored positions, else by its quote (core/Anchor), and the corrected
// range saved. One whose passage is gone stays in the list, marked, and is not drawn.
void PdfReaderWidget::refreshHighlights() {
  highlights_->clear();
  if (!book_) {
    view_->setMarks({});
    return;
  }
  QList<PdfMark> marks;
  QHash<int, PdfPageText> pages;
  for (const Annotation& a : library_->pdfAnnotations(bookId_)) {
    const int page = pdfPageFromHref(a.spineHref);
    if (!pages.contains(page)) {
      pages.insert(page, book_->anchorText(page));
    }
    const PdfPageText& text = pages[page];
    const AnchorResult at = reanchor(text.text, {a.start, a.end, a.quote, a.prefix, a.suffix});
    QString line = tr("Page %1 — “%2”").arg(page + 1).arg(a.quote.simplified().left(160));
    if (!a.note.isEmpty()) {
      line += QLatin1Char('\n') + tr("Note: %1").arg(a.note.simplified().left(200));
    }
    if (at.fit == AnchorFit::Orphaned) {
      line += QLatin1Char('\n') + tr("(no longer in the text)");
    } else {
      if (at.fit == AnchorFit::Moved) {
        const TextAnchor now = makeAnchor(text.text, at.start, at.end);
        library_->moveAnnotation(a.id, now.start, now.end, now.quote, now.prefix, now.suffix);
      }
      marks << PdfMark{a.id, page, text.toRawStart(at.start), text.toRawEnd(at.end), a.color, a.note};
    }
    auto* item = new QListWidgetItem(swatchIcon(a.color), line, highlights_);
    item->setData(Qt::UserRole, a.id);
  }
  view_->setMarks(marks);
  filterHighlights();
}

void PdfReaderWidget::filterHighlights() {
  const QString f = highlightFilter_->text().trimmed();
  for (int i = 0; i < highlights_->count(); ++i) {
    highlights_->item(i)->setHidden(!highlights_->item(i)->text().contains(f, Qt::CaseInsensitive));
  }
}

qint64 PdfReaderWidget::highlightSelection(const QString& color, const QString& note) {
  const int page = view_->selectionPage();
  if (!book_ || page < 0 || view_->selectedText().isEmpty()) {
    return 0;
  }
  const PdfPageText text = book_->anchorText(page);
  const TextAnchor anchor =
      makeAnchor(text.text, text.fromRaw(view_->selectionStart()), text.fromRaw(view_->selectionEnd()));
  if (anchor.quote.trimmed().isEmpty()) {
    return 0;
  }
  lastColor_ = color.isEmpty() ? lastColor_ : color;
  qint64 id = 0;
  for (const Annotation& ex : library_->annotations(bookId_, pdfPageHref(page))) {
    if (ex.start == anchor.start && ex.end == anchor.end) {
      if (library_->updateAnnotation(ex.id, lastColor_, note.isEmpty() ? ex.note : note)) {
        id = ex.id;
      }
      break;
    }
  }
  if (id == 0) {
    Annotation a;
    a.bookId = bookId_;
    a.spineHref = pdfPageHref(page);
    a.spineIndex = page;
    a.start = anchor.start;
    a.end = anchor.end;
    a.quote = anchor.quote;
    a.prefix = anchor.prefix;
    a.suffix = anchor.suffix;
    a.color = lastColor_;
    a.note = note;
    id = library_->addAnnotation(a);
  }
  if (id <= 0) {
    emit statusMessage(tr("Could not save the highlight."));
    return 0;
  }
  view_->clearSelection();
  refreshHighlights();
  emit statusMessage(note.isEmpty() ? tr("Highlighted.") : tr("Note added."));
  return id;
}

void PdfReaderWidget::addNoteToSelection() {
  if (view_->selectedText().isEmpty()) {
    emit statusMessage(tr("Select some text first."));
    return;
  }
  if (!dialogsOn()) {
    return;
  }
  NoteDialog dlg(tr("Add note"), view_->selectedText(), QString(), lastColor_, this);
  if (dlg.exec() == QDialog::Accepted) {
    highlightSelection(dlg.color(), dlg.note());
  }
}

void PdfReaderWidget::editAnnotationNote(qint64 id) {
  const auto a = library_->annotation(id);
  if (!a || !dialogsOn()) {
    return;
  }
  NoteDialog dlg(a->note.isEmpty() ? tr("Add note") : tr("Edit note"), a->quote, a->note, a->color, this);
  if (dlg.exec() == QDialog::Accepted && library_->updateAnnotation(id, dlg.color(), dlg.note())) {
    refreshHighlights();
  }
}

void PdfReaderWidget::setAnnotationColor(qint64 id, const QString& color) {
  const auto a = library_->annotation(id);
  if (a && annotationColors().contains(color) && library_->updateAnnotation(id, color, a->note)) {
    lastColor_ = color;
    refreshHighlights();
  }
}

void PdfReaderWidget::removeAnnotation(qint64 id) {
  if (library_->removeAnnotation(id)) {
    refreshHighlights();
    emit statusMessage(tr("Highlight removed."));
  }
}

void PdfReaderWidget::showAnnotation(qint64 id) {
  if (const auto a = library_->annotation(id)) {
    stopReading();
    view_->goToPage(pdfPageFromHref(a->spineHref));
    view_->goToMark(id);  // stays at the top of the page when the passage is gone
  }
}

void PdfReaderWidget::addMarkActions(QMenu* menu, qint64 id) {
  const auto a = library_->annotation(id);
  if (!a) {
    return;
  }
  menu->addAction(a->note.isEmpty() ? tr("Add note…") : tr("Edit note…"), this, [this, id] { editAnnotationNote(id); });
  QMenu* colors = menu->addMenu(tr("Colour"));
  for (const QString& name : annotationColors()) {
    QAction* act = colors->addAction(swatchIcon(name), colorTitle(name), this,
                                     [this, id, name] { setAnnotationColor(id, name); });
    act->setCheckable(true);
    act->setChecked(name == a->color);
  }
  menu->addAction(tr("Remove highlight"), this, [this, id] { removeAnnotation(id); });
}

QMenu* PdfReaderWidget::buildContextMenu(const QPoint& viewportPos) {
  auto* menu = new QMenu(this);
  const qint64 id = view_->markAt(viewportPos);
  if (!view_->selectedText().isEmpty()) {
    menu->addAction(tr("Copy"), this, [this] { copySelection(); });
    menu->addAction(tr("Highlight"), this, [this] { highlightSelection(); });
    QMenu* colors = menu->addMenu(tr("Highlight as"));
    for (const QString& name : annotationColors()) {
      colors->addAction(swatchIcon(name), colorTitle(name), this, [this, name] { highlightSelection(name); });
    }
    menu->addAction(tr("Add note to selection…"), this, [this] { addNoteToSelection(); });
  }
  if (id > 0) {
    if (!menu->isEmpty()) {
      menu->addSeparator();
    }
    addMarkActions(menu, id);
  }
  return menu;
}

void PdfReaderWidget::highlightListMenu(const QPoint& pos) {
  if (const QListWidgetItem* it = highlights_->itemAt(pos)) {
    QMenu menu(this);
    addMarkActions(&menu, it->data(Qt::UserRole).toLongLong());
    menu.exec(highlights_->viewport()->mapToGlobal(pos));
  }
}

void PdfReaderWidget::exportAnnotations() {
  if (!book_ || !dialogsOn()) {
    return;
  }
  QString base = title_;
  base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));
  const QString path = QFileDialog::getSaveFileName(this, tr("Export annotations"), base + QStringLiteral(".md"),
                                                    tr("Markdown (*.md);;HTML (*.html)"));
  if (path.isEmpty()) {
    return;
  }
  QString error;
  if (!exportBookAnnotationsToFile(*library_, bookId_, path, &error)) {
    QMessageBox::warning(this, tr("Export"), tr("Could not export: %1").arg(error));
  }
}

void PdfReaderWidget::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape) {
    if (view_->selectedText().isEmpty()) {
      emit backRequested();
    } else {
      view_->clearSelection();
    }
    return;
  }
  QWidget::keyPressEvent(event);
}

}  // namespace zreader
