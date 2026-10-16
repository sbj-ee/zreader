#include "ShelfView.hpp"

#include <QApplication>
#include <QDrag>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QLinearGradient>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace zreader {

namespace {

constexpr int kMarginBottom = 8;  // below the spine pixmap's base line: the contact shadow on the shelf top

QColor withAlpha(QColor c, double alphaFactor) {
  c.setAlphaF(std::clamp(c.alphaF() * alphaFactor, 0.0, 1.0));
  return c;
}

// A soft-edged shape made of a few nested translucent layers (a cheap blur: this is painted once per spine into a
// cached pixmap, never per frame).
void softShape(QPainter& p, const QRectF& r, const QColor& color, double blur, bool ellipse, double radius = 2) {
  const int layers = std::max(3, int(blur / 2));
  const double step = blur / 2.0 / layers;
  p.setPen(Qt::NoPen);
  for (int i = 0; i < layers; ++i) {
    const double grow = blur / 2.0 - step * i;
    const QRectF rr = r.adjusted(-grow, -grow, grow, grow);
    p.setBrush(withAlpha(color, 1.6 / layers));
    if (ellipse) {
      p.drawEllipse(rr);
    } else {
      p.drawRoundedRect(rr, radius + grow, radius + grow);
    }
  }
}

QPainterPath spinePath(const QRectF& r, double rt, double rb) {
  QPainterPath path;
  path.moveTo(r.left() + rt, r.top());
  path.lineTo(r.right() - rt, r.top());
  path.arcTo(QRectF(r.right() - 2 * rt, r.top(), 2 * rt, 2 * rt), 90, -90);
  path.lineTo(r.right(), r.bottom() - rb);
  path.arcTo(QRectF(r.right() - 2 * rb, r.bottom() - 2 * rb, 2 * rb, 2 * rb), 0, -90);
  path.lineTo(r.left() + rb, r.bottom());
  path.arcTo(QRectF(r.left(), r.bottom() - 2 * rb, 2 * rb, 2 * rb), 270, -90);
  path.lineTo(r.left(), r.top() + rt);
  path.arcTo(QRectF(r.left(), r.top(), 2 * rt, 2 * rt), 180, -90);
  path.closeSubpath();
  return path;
}

QPixmap grainTile(const ShelfTokens& t) {
  // Horizontal streaks: noise stretched 12:1 horizontally, dark and light grains mixed.
  QImage img(40, 14, QImage::Format_ARGB32_Premultiplied);
  QRandomGenerator rng(0x6EA1);
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const QColor base = rng.bounded(2) ? t.grainLight : t.grainDark;
      img.setPixelColor(x, y, QColor(base.red(), base.green(), base.blue(), 60 + int(rng.bounded(196))));
    }
  }
  return QPixmap::fromImage(img.scaled(img.width() * 12, img.height(), Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

QPixmap noiseTile() {
  QImage img(96, 96, QImage::Format_ARGB32_Premultiplied);
  QRandomGenerator rng(0x11A3);
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const bool light = rng.bounded(2) != 0;
      img.setPixelColor(x, y, light ? QColor(0xF0, 0xE4, 0xC8, 40 + int(rng.bounded(215)))
                                    : QColor(0x4A, 0x36, 0x20, 40 + int(rng.bounded(215))));
    }
  }
  return QPixmap::fromImage(img);
}

}  // namespace

SpineShelfView::SpineShelfView(QWidget* parent)
    : QAbstractItemView(parent), tokens_(&shelfTokens(QStringLiteral("light"))), hoverAnim_(new QVariantAnimation(this)) {
  setFrameShape(QFrame::NoFrame);
  setMouseTracking(true);
  setSelectionMode(ExtendedSelection);
  setSelectionBehavior(SelectItems);
  setVerticalScrollMode(ScrollPerPixel);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // Always on, so the width the rows wrap at never changes when the bar would appear.
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  setDragEnabled(true);
  setDragDropMode(DragOnly);
  setEditTriggers(NoEditTriggers);
  setAutoFillBackground(false);
  viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
  verticalScrollBar()->setSingleStep(40);
  hoverAnim_->setStartValue(0.0);
  hoverAnim_->setEndValue(1.0);
  hoverAnim_->setEasingCurve(QEasingCurve::OutQuad);
  hoverAnim_->setDuration(tokens_->hoverMs);
  connect(hoverAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    hoverAmount_ = v.toDouble();
    if (hoveredRow_ >= 0) {
      viewport()->update(viewportRect(positionOfRow(hoveredRow_)).adjusted(-24, -20, 24, 16));
    }
  });
}

void SpineShelfView::setModel(QAbstractItemModel* model) {
  QAbstractItemView::setModel(model);
  books_ = qobject_cast<BookListModel*>(model);
  rebuild();
}

void SpineShelfView::setThemeId(const QString& themeId) {
  const ShelfTokens* t = &shelfTokens(themeId);
  if (t == tokens_) {
    return;
  }
  tokens_ = t;
  hoverAnim_->setDuration(tokens_->hoverMs);
  spines_.clear();
  backdrop_ = QPixmap();
  relayout();
  viewport()->update();
}

// ---- layout ----

void SpineShelfView::rebuild() {
  spines_.clear();
  order_.clear();
  posOf_.clear();
  hoveredRow_ = -1;
  hoverAmount_ = 0;
  hoverAnim_->stop();
  if (books_) {
    order_ = shelf::shelfOrder(books_->books());
    posOf_ = QVector<int>(int(order_.size()), 0);
    for (int pos = 0; pos < order_.size(); ++pos) {
      posOf_[order_[pos]] = pos;
    }
  }
  layoutWidth_ = -1;
  relayout();
  viewport()->update();
}

void SpineShelfView::relayout() {
  QList<QSize> sizes;
  sizes.reserve(order_.size());
  if (books_) {
    const auto& list = books_->books();
    for (int row : std::as_const(order_)) {
      const BookRecord& b = list[row];
      sizes.append(QSize(shelf::spineWidth(b, *tokens_), shelf::spineHeight(b, *tokens_)));
    }
  }
  layoutWidth_ = viewport()->width();
  layout_ = shelf::layoutSpines(sizes, layoutWidth_, *tokens_);
  updateGeometries();
}

void SpineShelfView::updateGeometries() {
  const int viewH = viewport()->height();
  QScrollBar* bar = verticalScrollBar();
  bar->setRange(0, std::max(0, layout_.contentHeight - viewH));
  bar->setPageStep(std::max(viewH - layout_.rowHeight / 3, 40));
  QAbstractItemView::updateGeometries();
}

int SpineShelfView::verticalOffset() const { return verticalScrollBar()->value(); }

int SpineShelfView::positionOfRow(int modelRow) const {
  return modelRow >= 0 && modelRow < posOf_.size() ? posOf_[modelRow] : -1;
}

int SpineShelfView::rowAtPosition(int position) const {
  return position >= 0 && position < order_.size() ? order_[position] : -1;
}

QRect SpineShelfView::viewportRect(int position) const {
  return contentRect(position).translated(0, -verticalScrollBar()->value());
}

QRect SpineShelfView::spineRect(int modelRow) const { return viewportRect(positionOfRow(modelRow)); }

int SpineShelfView::positionAt(const QPoint& pt) const {
  if (layout_.rowCount == 0) {
    return -1;
  }
  const int y = pt.y() + verticalScrollBar()->value();
  if (y < 0 || y >= layout_.contentHeight) {
    return -1;
  }
  const int row = y / layout_.rowHeight;
  const int a = layout_.rowStart.at(row);
  const int b = row + 1 < layout_.rowCount ? layout_.rowStart.at(row + 1) : int(order_.size());
  const QPoint c(pt.x(), y);
  for (int pos = a; pos < b; ++pos) {
    if (layout_.rects[pos].contains(c)) {
      return pos;
    }
  }
  return -1;
}

QModelIndex SpineShelfView::indexAt(const QPoint& point) const {
  const int pos = positionAt(point);
  return pos < 0 || !books_ ? QModelIndex() : books_->index(order_[pos], 0);
}

QRect SpineShelfView::visualRect(const QModelIndex& index) const {
  if (!index.isValid() || index.parent().isValid()) {
    return {};
  }
  const int pos = positionOfRow(index.row());
  return pos < 0 ? QRect() : viewportRect(pos);
}

void SpineShelfView::scrollTo(const QModelIndex& index, ScrollHint hint) {
  const int pos = index.isValid() ? positionOfRow(index.row()) : -1;
  if (pos < 0) {
    return;
  }
  const int row = layout_.rowOf[pos];
  const int top = layout_.rowTop(row);
  const int bottom = top + layout_.rowHeight;
  const int viewH = viewport()->height();
  QScrollBar* bar = verticalScrollBar();
  switch (hint) {
    case PositionAtTop:
      bar->setValue(top);
      break;
    case PositionAtBottom:
      bar->setValue(bottom - viewH);
      break;
    case PositionAtCenter:
      bar->setValue(top + layout_.rowHeight / 2 - viewH / 2);
      break;
    default:
      if (top < bar->value()) {
        bar->setValue(top);
      } else if (bottom > bar->value() + viewH) {
        bar->setValue(bottom - viewH);
      }
  }
}

void SpineShelfView::resizeEvent(QResizeEvent* event) {
  QAbstractItemView::resizeEvent(event);
  if (viewport()->width() != layoutWidth_) {
    relayout();
  } else {
    updateGeometries();
  }
}

void SpineShelfView::scrollContentsBy(int, int) { viewport()->update(); }

void SpineShelfView::changeEvent(QEvent* event) {
  QAbstractItemView::changeEvent(event);
  if (event->type() == QEvent::ScreenChangeInternal) {
    spines_.clear();
    backdrop_ = QPixmap();
  }
}

// ---- model changes ----

void SpineShelfView::reset() {
  QAbstractItemView::reset();
  rebuild();
}

void SpineShelfView::dataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight, const QList<int>& roles) {
  QAbstractItemView::dataChanged(topLeft, bottomRight, roles);
  rebuild();
}

void SpineShelfView::rowsInserted(const QModelIndex& parent, int start, int end) {
  QAbstractItemView::rowsInserted(parent, start, end);
  rebuild();
}

void SpineShelfView::rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) {
  QAbstractItemView::rowsAboutToBeRemoved(parent, start, end);
  QMetaObject::invokeMethod(this, [this] { rebuild(); }, Qt::QueuedConnection);
}

// ---- navigation and selection ----

QModelIndex SpineShelfView::moveCursor(CursorAction action, Qt::KeyboardModifiers) {
  if (!books_ || order_.isEmpty()) {
    return {};
  }
  using shelf::Move;
  Move m;
  switch (action) {
    case MoveLeft:
    case MovePrevious:
      m = Move::Left;
      break;
    case MoveRight:
    case MoveNext:
      m = Move::Right;
      break;
    case MoveUp:
      m = Move::Up;
      break;
    case MoveDown:
      m = Move::Down;
      break;
    case MoveHome:
      m = Move::Home;
      break;
    case MoveEnd:
      m = Move::End;
      break;
    case MovePageUp:
      m = Move::PageUp;
      break;
    case MovePageDown:
      m = Move::PageDown;
      break;
    default:
      return {};
  }
  const int from = currentIndex().isValid() ? positionOfRow(currentIndex().row()) : -1;
  const int rows = std::max(1, viewport()->height() / std::max(layout_.rowHeight, 1));
  const int to = shelf::moveCursor(layout_, from, m, rows);
  return to < 0 ? QModelIndex() : books_->index(order_[to], 0);
}

void SpineShelfView::setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags flags) {
  if (!books_ || !selectionModel() || layout_.rowCount == 0) {
    return;
  }
  const QRect r = rect.normalized();
  const int vs = verticalScrollBar()->value();
  const auto [r0, r1] = layout_.rowsIn(std::max(r.top() + vs, 0), r.bottom() + vs + 1);
  QItemSelection selection;
  for (int row = r0; row <= r1; ++row) {
    const int a = layout_.rowStart.at(row);
    const int b = row + 1 < layout_.rowCount ? layout_.rowStart.at(row + 1) : int(order_.size());
    for (int pos = a; pos < b; ++pos) {
      if (viewportRect(pos).intersects(r)) {
        const QModelIndex idx = books_->index(order_[pos], 0);
        selection.select(idx, idx);
      }
    }
  }
  selectionModel()->select(selection, flags);
}

QRegion SpineShelfView::visualRegionForSelection(const QItemSelection& selection) const {
  QRegion region;
  for (const QModelIndex& i : selection.indexes()) {
    region += visualRect(i).adjusted(-4, -8, 18, 10);
  }
  return region;
}

void SpineShelfView::startDrag(Qt::DropActions supported) {
  if (!books_) {
    return;
  }
  const QModelIndexList indexes = selectedIndexes();
  if (indexes.isEmpty()) {
    return;
  }
  auto* drag = new QDrag(this);
  drag->setMimeData(books_->mimeData(indexes));
  drag->setPixmap(spinePixmap(indexes.first().row()));
  drag->setHotSpot(QPoint(kMarginLeft + 8, 40));
  drag->exec(supported, Qt::CopyAction);
}

// ---- hover ----

void SpineShelfView::setHoveredRow(int modelRow) {
  if (modelRow == hoveredRow_) {
    return;
  }
  const int old = hoveredRow_;
  hoveredRow_ = modelRow;
  hoverAnim_->stop();
  hoverAmount_ = 0;
  auto dirty = [&](int row) {
    if (row >= 0) {
      viewport()->update(spineRect(row).adjusted(-24, -20, 24, 16));
    }
  };
  dirty(old);
  if (modelRow >= 0) {
    hoverAnim_->start();
    dirty(modelRow);
  }
}

void SpineShelfView::finishHoverAnimation() {
  if (hoveredRow_ >= 0) {
    hoverAnim_->stop();
    hoverAmount_ = 1.0;
    viewport()->update();
  }
}

void SpineShelfView::mouseMoveEvent(QMouseEvent* event) {
  const int pos = positionAt(event->position().toPoint());
  setHoveredRow(pos < 0 ? -1 : order_[pos]);
  QAbstractItemView::mouseMoveEvent(event);
}

void SpineShelfView::leaveEvent(QEvent* event) {
  setHoveredRow(-1);
  QAbstractItemView::leaveEvent(event);
}

QString SpineShelfView::toolTipFor(int modelRow) const {
  if (!books_ || modelRow < 0 || modelRow >= books_->bookCount()) {
    return {};
  }
  const BookRecord& b = books_->books()[modelRow];
  const double progress = books_->progressOfBook(b.id);
  QString state;
  switch (shelf::readState(progress)) {
    case shelf::ReadState::Unread:
      state = tr("Not started");
      break;
    case shelf::ReadState::Reading:
      state = tr("%1% read").arg(int(std::round(progress * 100)));
      break;
    case shelf::ReadState::Finished:
      state = tr("Finished");
      break;
  }
  QString html = QStringLiteral("<b>%1</b>").arg(b.title.toHtmlEscaped());
  if (!b.author.isEmpty()) {
    html += QStringLiteral("<br>%1").arg(b.author.toHtmlEscaped());
  }
  if (!b.series.isEmpty()) {
    const QString n = shelf::seriesLabel(b);
    html += QStringLiteral("<br>%1").arg((n.isEmpty() ? b.series : tr("%1, book %2").arg(b.series, n)).toHtmlEscaped());
  }
  html += QStringLiteral("<br>%1").arg(state.toHtmlEscaped());
  if (b.missing) {
    html += QStringLiteral("<br>%1").arg(tr("The file is missing").toHtmlEscaped());
  }
  return html;
}

bool SpineShelfView::viewportEvent(QEvent* event) {
  if (event->type() == QEvent::ToolTip) {
    auto* he = static_cast<QHelpEvent*>(event);
    const int pos = positionAt(he->pos());
    if (pos >= 0) {
      QToolTip::showText(he->globalPos(), toolTipFor(order_[pos]), viewport(), viewportRect(pos));
    } else {
      QToolTip::hideText();
      event->ignore();
    }
    return true;
  }
  return QAbstractItemView::viewportEvent(event);
}

// ---- painting ----

QPixmap SpineShelfView::backdrop() const {
  const qreal dpr = devicePixelRatioF();
  const int width = viewport()->width();
  if (!backdrop_.isNull() && backdropWidth_ == width && backdropDpr_ == dpr) {
    return backdrop_;
  }
  const ShelfTokens& t = *tokens_;
  const int rh = layout_.rowHeight > 0 ? layout_.rowHeight : shelf::rowHeight(t);
  const int surfaceTop = t.minGapAbove + t.heightMax - t.surfaceInset;
  const int lipTop = surfaceTop + t.topSurface;
  QPixmap pm(QSize(width, rh) * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);

  // back wall
  QLinearGradient wall(0, 0, 0, surfaceTop);
  wall.setColorAt(0, t.wallTop);
  wall.setColorAt(1, t.wallBottom);
  p.fillRect(QRect(0, 0, width, surfaceTop), wall);
  if (t.wallNoiseAlpha > 0) {
    p.setOpacity(t.wallNoiseAlpha);
    p.drawTiledPixmap(QRect(0, 0, width, surfaceTop), noiseTile());
    p.setOpacity(1);
  }
  // inner shadow beneath the shelf above, and the shadow that board casts
  QLinearGradient inner(0, 0, 0, t.wallInnerShadowHeight);
  inner.setColorAt(0, t.wallInnerShadow);
  inner.setColorAt(1, withAlpha(t.wallInnerShadow, 0));
  p.fillRect(QRect(0, 0, width, t.wallInnerShadowHeight), inner);
  QLinearGradient under(0, 0, 0, t.underShadowHeight);
  under.setColorAt(0, t.underShadow);
  under.setColorAt(1, withAlpha(t.underShadow, 0));
  p.fillRect(QRect(0, 0, width, t.underShadowHeight), under);

  // top surface, lighter toward the front
  QLinearGradient top(0, surfaceTop, 0, lipTop);
  top.setColorAt(0, t.shelfTopBack);
  top.setColorAt(1, t.shelfTopFront);
  p.fillRect(QRect(0, surfaceTop, width, t.topSurface), top);
  if (t.grainAlpha > 0) {
    p.setOpacity(t.grainAlpha);
    p.drawTiledPixmap(QRect(0, surfaceTop, width, t.topSurface), grainTile(t));
    p.setOpacity(1);
  }
  // front lip
  const QRectF lipRect(0, lipTop, width, t.lipHeight);
  if (t.lipGlow.alpha() > 0) {
    softShape(p, lipRect, t.lipGlow, 8, false, t.lipRadius);
  }
  QPainterPath lipPath;
  lipPath.addRoundedRect(lipRect, t.lipRadius, t.lipRadius);
  p.fillPath(lipPath, t.lip);
  if (t.grainAlpha > 0) {
    p.save();
    p.setClipPath(lipPath);
    p.setOpacity(t.grainAlpha);
    p.drawTiledPixmap(lipRect.toRect(), grainTile(t));
    p.restore();
  }
  p.fillRect(QRectF(0, lipTop, width, 1), t.lipTopEdge);
  p.fillRect(QRectF(0, lipTop + t.lipHeight - 1, width, 1), t.lipBottomEdge);
  p.end();

  backdrop_ = pm;
  backdropWidth_ = width;
  backdropDpr_ = dpr;
  return backdrop_;
}

QPixmap SpineShelfView::renderSpine(const BookRecord& book, double progress) const {
  const ShelfTokens& t = *tokens_;
  const int w = shelf::spineWidth(book, t);
  const int h = shelf::spineHeight(book, t);
  const qreal dpr = devicePixelRatioF();
  const QSize logical(w + kMarginLeft + t.shadowMarginRight, h + kMarginTop + kMarginBottom);
  QPixmap pm(logical * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::TextAntialiasing);

  const int idx = shelf::paletteIndex(book.id, int(t.spines.size()));
  const QColor fill = t.spines.value(idx, QColor(0x5A, 0x3A, 0x24));
  const bool darkText = t.spineTextDark.value(idx, false);
  const QRectF body(kMarginLeft, kMarginTop, w, h);
  const double baseY = body.bottom();

  // cast shadow on the back wall (above the shelf surface only)
  p.save();
  p.setClipRect(QRectF(0, 0, logical.width(), baseY));
  softShape(p, body.translated(t.castShadowDx, 0), t.castShadow, t.castShadowBlur, false, 2);
  p.restore();
  // contact shadow on the shelf top, in front of the book
  softShape(p, QRectF(body.left(), baseY - 2, w, 6), t.contactShadow, 6, true);

  // the spine itself
  const QPainterPath path = spinePath(body, t.cornerTop, t.cornerBottom);
  QLinearGradient face(0, body.top(), 0, body.bottom());
  face.setColorAt(0, fill.lighter(int(t.lightenTop)));
  face.setColorAt(1, fill.darker(int(t.darkenBottom)));
  p.fillPath(path, face);
  p.save();
  p.setClipPath(path);
  if (t.spineLeftHighlight.alpha() > 0) {
    p.fillRect(QRectF(body.left(), body.top(), t.spineLeftHighlightPx, h), t.spineLeftHighlight);
  }
  p.fillRect(QRectF(body.right() - t.spineRightShadowPx, body.top(), t.spineRightShadowPx, h), t.spineRightShadow);
  // thin brass bands on one book in four
  if (shelf::hasBrass(book.id, t)) {
    p.fillRect(QRectF(body.left(), body.top() + 8, w, t.brassBand), t.brass);
    p.fillRect(QRectF(body.left(), body.bottom() - 16, w, t.brassBand), t.brass);
  }
  p.restore();
  if (t.spineOutline.alpha() > 0) {
    p.setPen(QPen(t.spineOutline, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(spinePath(body.adjusted(0.5, 0.5, -0.5, -0.5), t.cornerTop, t.cornerBottom));
  }

  // ---- text, rotated 90 degrees so it reads top to bottom ----
  const QColor titleColor = darkText ? t.textOnLight : t.textOnDark;
  QColor authorColor = darkText ? t.authorOnLight : t.authorOnDark;
  authorColor.setAlphaF(authorColor.alphaF() * t.authorOpacity);
  QFont tf;
  tf.setFamilies(t.titleFonts);
  tf.setStyleHint(t.monospace ? QFont::Monospace : QFont::Serif);
  tf.setPixelSize(std::max(t.titlePx, t.titleMinPx));
  tf.setWeight(QFont::DemiBold);
  tf.setLetterSpacing(QFont::AbsoluteSpacing, tf.pixelSize() * 0.02);
  QFont af = tf;
  af.setPixelSize(t.authorPx);
  af.setWeight(QFont::Normal);
  af.setLetterSpacing(QFont::AbsoluteSpacing, af.pixelSize() * 0.08);
  const QFontMetricsF tfm(tf);
  const QFontMetricsF afm(af);

  const double cx = body.center().x();
  double textTop = body.top() + 14;
  const QString number = shelf::seriesLabel(book);
  if (!number.isEmpty()) {
    QFont nf = tf;
    nf.setPixelSize(std::max(t.titleMinPx, t.titlePx - 1));
    nf.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    p.setFont(nf);
    p.setPen(titleColor);
    const QRectF nr(body.left(), body.top() + 12, w, QFontMetricsF(nf).height());
    p.drawText(nr, Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine, number);
    textTop = nr.bottom() + 6;
  }
  const double textBottom = body.bottom() - 22;
  QString author = book.author.trimmed();
  if (t.authorUppercase) {
    author = author.toUpper();
  }
  double authorLen = 0;
  if (!author.isEmpty()) {
    author = afm.elidedText(author, Qt::ElideRight, float((textBottom - textTop) * 0.42));
    authorLen = afm.horizontalAdvance(author);
  }
  const double authorTop = textBottom - authorLen;
  const double titleBottom = authorLen > 0 ? authorTop - 10 : textBottom;
  const double titleLen = std::max(0.0, titleBottom - textTop);

  QString title = book.title.simplified();
  if (t.titleUppercase) {
    title = title.toUpper();
  }
  QStringList lines;
  if (!title.isEmpty() && titleLen > 8) {
    if (tfm.horizontalAdvance(title) <= titleLen || w < 34) {
      lines << tfm.elidedText(title, Qt::ElideRight, float(titleLen));
    } else {
      // two lines for a wide spine: fill the first by words, elide the rest on the second
      const QStringList words = title.split(QLatin1Char(' '), Qt::SkipEmptyParts);
      QString first;
      int used = 0;
      for (; used < words.size(); ++used) {
        const QString trial = first.isEmpty() ? words[used] : first + QLatin1Char(' ') + words[used];
        if (tfm.horizontalAdvance(trial) > titleLen && !first.isEmpty()) {
          break;
        }
        first = trial;
      }
      lines << tfm.elidedText(first, Qt::ElideRight, float(titleLen));
      if (used < words.size()) {
        lines << tfm.elidedText(words.mid(used).join(QLatin1Char(' ')), Qt::ElideRight, float(titleLen));
      }
    }
  }
  auto drawRotated = [&](const QString& text, const QFont& font, const QColor& color, double x, double y0, double len) {
    p.save();
    p.translate(0, y0);
    p.rotate(90);
    p.setFont(font);
    p.setPen(color);
    const double lh = QFontMetricsF(font).height();
    // rotated frame: u runs down the screen, v runs to the left; a column centred at screen x is at v = -x
    p.drawText(QRectF(0, -x - lh / 2, len, lh), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
    p.restore();
  };
  const double spacing = tfm.height() * 0.92;
  for (int i = 0; i < lines.size(); ++i) {
    // first line on the right: after a quarter turn the next line of text lies to the left
    const double x = lines.size() == 1 ? cx : cx + spacing / 2 - i * spacing;
    drawRotated(lines[i], tf, titleColor, x, textTop, titleLen);
  }
  if (!author.isEmpty()) {
    drawRotated(author, af, authorColor, cx, authorTop, authorLen + 2);
  }

  // ---- reading progress at the bottom edge ----
  switch (shelf::readState(progress)) {
    case shelf::ReadState::Unread:
      break;
    case shelf::ReadState::Reading: {
      p.save();
      p.setClipPath(path);
      p.fillRect(QRectF(body.left(), body.bottom() - t.progressBar, w, t.progressBar), t.progressTrack);
      p.fillRect(QRectF(body.left(), body.bottom() - t.progressBar, std::max(1.0, w * progress), t.progressBar),
                 t.progressFill);
      p.restore();
      break;
    }
    case shelf::ReadState::Finished: {
      p.save();
      p.setClipPath(path);
      p.fillRect(QRectF(body.left(), body.bottom() - t.progressBar, w, t.progressBar), t.progressFill);
      p.restore();
      p.setPen(Qt::NoPen);
      p.setBrush(t.progressFill);
      p.drawEllipse(QPointF(cx, body.bottom() - 9), 2.5, 2.5);  // a small dot: the book is done
      break;
    }
  }
  p.end();
  return pm;
}

QPixmap SpineShelfView::spinePixmap(int modelRow) const {
  if (!books_ || modelRow < 0 || modelRow >= books_->bookCount()) {
    return {};
  }
  const BookRecord& b = books_->books()[modelRow];
  const qint64 key = b.id;
  if (QPixmap* hit = spines_.object(key)) {
    return *hit;
  }
  auto* pm = new QPixmap(renderSpine(b, books_->progressOfBook(b.id)));
  spines_.insert(key, pm);
  return *pm;
}

void SpineShelfView::paintSpine(QPainter& p, int position, bool lifted) {
  const int row = order_[position];
  const QRect r = viewportRect(position);
  const QPixmap pm = spinePixmap(row);
  const bool missing = books_->books()[row].missing;
  const ShelfTokens& t = *tokens_;
  const double amount = lifted ? hoverAmount_ : 0.0;
  p.save();
  p.setOpacity(missing ? 0.45 : 1.0);
  if (amount > 0) {
    // pulled toward the viewer: up by 6 px, 3% larger about its base, with a wider, softer shadow
    const double lift = t.hoverLift * amount;
    const double scale = 1.0 + (t.hoverScale - 1.0) * amount;
    const QPointF base(r.center().x(), r.bottom());
    p.save();
    QColor sh = t.hoverShadow;
    sh.setAlphaF(sh.alphaF() * amount);
    softShape(p, QRectF(r.left() - 1, r.bottom() - 2, r.width() + 2, 7), sh, t.hoverShadowBlur, true);
    p.restore();
    p.translate(base.x(), base.y() - lift);
    p.scale(scale, scale);
    p.translate(-base.x(), -base.y());
  }
  p.drawPixmap(r.topLeft() - spineOrigin(), pm);
  p.restore();

  const QModelIndex idx = books_->index(row, 0);
  const bool selected = selectionModel() && selectionModel()->isSelected(idx);
  const bool current = idx == currentIndex();
  if (selected || (current && hasFocus())) {
    p.save();
    QRectF outline = QRectF(r).adjusted(-1.5, -1.5, 1.5, 1.5);
    if (amount > 0) {
      outline.translate(0, -t.hoverLift * amount);
    }
    p.setRenderHint(QPainter::Antialiasing);
    if (selected) {
      QColor tint = t.selectionOutline;
      tint.setAlpha(46);
      p.fillRect(QRectF(r).translated(0, amount > 0 ? -t.hoverLift * amount : 0), tint);
      QColor ring = t.selectionRing;
      ring.setAlpha(230);
      p.setPen(QPen(ring, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(outline.adjusted(-1.5, -1.5, 1.5, 1.5), 3, 3);
      p.setPen(QPen(t.selectionOutline, 2));
    } else {
      p.setPen(QPen(t.selectionOutline, 1, Qt::DotLine));
    }
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(outline, 2, 2);
    p.restore();
  }
}

void SpineShelfView::paintEvent(QPaintEvent* event) {
  QPainter p(viewport());
  const ShelfTokens& t = *tokens_;
  p.fillRect(event->rect(), t.appBackground);
  const int vs = verticalScrollBar()->value();
  const int viewH = viewport()->height();
  const int rh = layout_.rowHeight > 0 ? layout_.rowHeight : shelf::rowHeight(t);
  const QPixmap bg = backdrop();
  const int firstRow = std::max(0, (vs + event->rect().top()) / rh);
  const int lastRow = (vs + event->rect().bottom()) / rh;
  int hoveredPos = -1;
  for (int row = firstRow; row <= lastRow; ++row) {
    p.drawPixmap(0, row * rh - vs, bg);
  }
  for (int row = firstRow; row <= std::min(lastRow, layout_.rowCount - 1); ++row) {
    const int a = layout_.rowStart.at(row);
    const int b = row + 1 < layout_.rowCount ? layout_.rowStart.at(row + 1) : int(order_.size());
    for (int pos = a; pos < b; ++pos) {
      if (order_[pos] == hoveredRow_ && hoverAmount_ > 0) {
        hoveredPos = pos;
        continue;
      }
      const QRect r = viewportRect(pos);
      if (!r.adjusted(-kMarginLeft - 4, -kMarginTop - 4, t.shadowMarginRight, kMarginBottom).intersects(event->rect())) {
        continue;
      }
      paintSpine(p, pos, false);
    }
  }
  if (hoveredPos >= 0) {
    paintSpine(p, hoveredPos, true);  // last, so the pulled-out book overlaps its neighbours
  }
  Q_UNUSED(viewH);
}

}  // namespace zreader
