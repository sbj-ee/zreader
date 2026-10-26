#include "ShelfView.hpp"

#include <QApplication>
#include <QDrag>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QHideEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QScreen>
#include <QScrollBar>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace zreader {

namespace {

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
  if (rt > 0) {
    path.arcTo(QRectF(r.right() - 2 * rt, r.top(), 2 * rt, 2 * rt), 90, -90);
  }
  path.lineTo(r.right(), r.bottom() - rb);
  if (rb > 0) {
    path.arcTo(QRectF(r.right() - 2 * rb, r.bottom() - 2 * rb, 2 * rb, 2 * rb), 0, -90);
  }
  path.lineTo(r.left() + rb, r.bottom());
  if (rb > 0) {
    path.arcTo(QRectF(r.left(), r.bottom() - 2 * rb, 2 * rb, 2 * rb), 270, -90);
  }
  path.lineTo(r.left(), r.top() + rt);
  if (rt > 0) {
    path.arcTo(QRectF(r.left(), r.top(), 2 * rt, 2 * rt), 180, -90);
  }
  path.closeSubpath();
  return path;
}

// Fine grain for the leather: grey noise, multiplied in at 5 %.
const QPixmap& leatherGrain() {
  static const QPixmap tile = [] {
    QImage img(64, 64, QImage::Format_ARGB32_Premultiplied);
    QRandomGenerator rng(0x1EA7);
    for (int y = 0; y < img.height(); ++y) {
      for (int x = 0; x < img.width(); ++x) {
        const int v = 90 + int(rng.bounded(166));
        img.setPixelColor(x, y, QColor(v, v, v));
      }
    }
    return QPixmap::fromImage(img);
  }();
  return tile;
}

// Straight wood grain for the uprights: vertical streaks.
const QPixmap& uprightGrain() {
  static const QPixmap tile = [] {
    QImage img(28, 8, QImage::Format_ARGB32_Premultiplied);
    QRandomGenerator rng(0x6EA1);
    for (int x = 0; x < img.width(); ++x) {
      const bool light = rng.bounded(2) != 0;
      const int a = 40 + int(rng.bounded(215));
      for (int y = 0; y < img.height(); ++y) {
        img.setPixelColor(x, y, light ? QColor(0xA9, 0x74, 0x4A, a) : QColor(0x10, 0x08, 0x03, a));
      }
    }
    return QPixmap::fromImage(img.scaled(img.width(), 96, Qt::IgnoreAspectRatio, Qt::FastTransformation));
  }();
  return tile;
}

QFont fontFor(const ShelfTokens& t, int px, QFont::Weight weight) {
  QFont f;
  f.setFamilies(t.titleFonts);
  f.setStyleHint(t.monospace ? QFont::Monospace : QFont::Serif);
  f.setPixelSize(px);
  f.setWeight(weight);
  return f;
}

// Atlas: a dark bronze figure kneeling on one knee, a globe on his shoulders, on a plain pedestal. Drawn in a
// 92 x 132 box (1x), matte: a left-to-right gradient from highlight to shadow with a darker lower-right bevel, no
// polish streaks.
QPixmap makeAtlas(const ShelfTokens& t, qreal dpr, const QSize& size) {
  QPixmap pm(size * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  if (!t.props || t.bronze.alpha() == 0) {
    return pm;
  }
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.scale(double(size.width()) / 92.0, double(size.height()) / 132.0);

  // pedestal: a plain block with a slightly wider cap
  p.setPen(Qt::NoPen);
  p.setBrush(t.pedestal);
  p.drawRect(QRectF(10, 110, 72, 22));
  p.setBrush(t.pedestal.lighter(125));
  p.drawRect(QRectF(6, 105, 80, 5));
  p.setBrush(QColor(0, 0, 0, 70));
  p.drawRect(QRectF(6, 110, 80, 2));

  auto stroked = [](const QList<QPointF>& pts, double width) {
    QPainterPath path;
    path.moveTo(pts.first());
    for (int i = 1; i < pts.size(); ++i) {
      path.lineTo(pts[i]);
    }
    QPainterPathStroker s;
    s.setWidth(width);
    s.setCapStyle(Qt::RoundCap);
    s.setJoinStyle(Qt::RoundJoin);
    return s.createStroke(path);
  };
  QPainterPath body;
  // torso: broad shoulders tapering to the waist, hunched forward
  QPainterPath torso;
  torso.moveTo(27, 63);
  torso.quadTo(46, 56, 65, 63);
  torso.quadTo(62, 74, 57, 86);
  torso.lineTo(35, 86);
  torso.quadTo(30, 74, 27, 63);
  torso.closeSubpath();
  body = body.united(torso);
  body = body.united(stroked({{34, 90}, {58, 90}}, 11));              // hips
  body = body.united(stroked({{31, 64}, {18, 57}, {21, 41}}, 7.5));   // left arm, elbow out, hand on the globe
  body = body.united(stroked({{61, 64}, {74, 57}, {71, 41}}, 7.5));   // right arm
  body = body.united(stroked({{38, 90}, {21, 86}}, 12));              // the raised thigh
  body = body.united(stroked({{21, 86}, {21, 101}}, 9));              // its shin, foot flat
  body = body.united(stroked({{14, 103.5}, {28, 103.5}}, 5));
  body = body.united(stroked({{54, 90}, {63, 103}}, 12));             // the thigh down to the knee on the ground
  body = body.united(stroked({{63, 103}, {82, 102.5}}, 6.5));         // shin and foot along the ground
  QPainterPath head;
  head.addEllipse(QPointF(45, 55.5), 6.3, 6.8);
  body = body.united(head);
  body = body.united(stroked({{46, 59}, {46, 64}}, 6));               // neck

  // the globe, behind the figure; a soft shadow gives both a little room against the wall
  QPainterPath globe;
  globe.addEllipse(QPointF(46, 28), 24, 24);
  p.save();
  p.translate(3, 2);
  p.fillPath(globe, QColor(0, 0, 0, 55));
  p.fillPath(body, QColor(0, 0, 0, 70));
  p.restore();
  QRadialGradient gg(QPointF(36, 17), 38);
  gg.setColorAt(0.0, t.bronzeHighlight);
  gg.setColorAt(0.45, t.bronze);
  gg.setColorAt(1.0, t.bronzeShadow);
  p.fillPath(globe, gg);
  p.save();
  p.setClipPath(globe);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(withAlpha(t.bronzeShadow, 0.55), 0.9));
  p.drawEllipse(QPointF(46, 28), 24, 6.5);  // the equator
  p.drawEllipse(QPointF(46, 28), 9.5, 24);  // a meridian
  p.restore();

  // the figure: a dark body, then the lit gradient shifted up and left over it, leaving a bevel below and to the right
  p.fillPath(body, t.bronzeShadow);
  QLinearGradient shade(10, 0, 84, 0);
  shade.setColorAt(0.0, t.bronzeHighlight);
  shade.setColorAt(0.32, t.bronze);
  shade.setColorAt(0.70, t.bronze.darker(125));
  shade.setColorAt(1.0, t.bronzeShadow);
  p.save();
  p.setClipPath(body);
  p.translate(-1.3, -1.3);
  p.fillPath(body, shade);
  p.restore();
  p.setPen(QPen(withAlpha(t.bronzeShadow, 0.9), 0.7));
  p.setBrush(Qt::NoBrush);
  p.drawPath(body);
  p.end();
  return pm;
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
  // Always on, so the width the wall is laid out at never changes when the bar would appear.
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
      viewport()->update(hoverDirtyRect(positionOfRow(hoveredRow_)));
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
  hideTip();
  spines_.clear();
  dropCaches();
  relayout();
  viewport()->update();
}

void SpineShelfView::setPropsEnabled(bool on) {
  if (props_ == on) {
    return;
  }
  props_ = on;
  relayout();
  viewport()->update();
}

QRect SpineShelfView::propRect() const {
  if (layout_.propRect.isNull()) {
    return {};
  }
  return layout_.propRect.translated(0, -verticalScrollBar()->value());
}

QRect SpineShelfView::ladderRect() const {
  if (layout_.ladderRect.isNull()) {
    return {};
  }
  return layout_.ladderRect.translated(0, -verticalScrollBar()->value());
}

QPixmap SpineShelfView::atlasPixmap() const {
  const qreal dpr = devicePixelRatioF();
  // the statue is drawn at the size the layout gave it (a short shelf gets a smaller one, in the same proportions)
  const QSize want = layout_.propRect.isNull() ? QSize(tokens_->propWidth - 8, tokens_->propHeight) : layout_.propRect.size();
  if (atlas_.isNull() || cacheDpr_ != dpr || QSizeF(atlas_.size()) / atlas_.devicePixelRatio() != QSizeF(want)) {
    atlas_ = makeAtlas(*tokens_, dpr, want);
  }
  return atlas_;
}

void SpineShelfView::dropCaches() {
  wall_ = QPixmap();
  light_ = QPixmap();
  vignette_ = QPixmap();
  atlas_ = QPixmap();
  hoverBright_ = QPixmap();
  hoverBrightRow_ = -1;
  wallKey_ = vignetteKey_ = QSize();
}

// ---- layout ----

void SpineShelfView::rebuild() {
  spines_.clear();
  order_.clear();
  posOf_.clear();
  hoveredRow_ = -1;
  hoverAmount_ = 0;
  hoverAnim_->stop();
  hideTip();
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
  QList<shelf::SpineSpec> specs;
  specs.reserve(order_.size());
  QVector<qint64> ids;
  ids.reserve(order_.size());
  const int rowH = shelf::wallGeometry(viewport()->width(), viewport()->height(), *tokens_).rowHeight;
  if (books_) {
    const auto& list = books_->books();
    for (int row : std::as_const(order_)) {
      const BookRecord& b = list[row];
      shelf::SpineSpec s;
      s.size = QSize(shelf::spineWidth(b, *tokens_), shelf::spineHeight(b, *tokens_, rowH));
      s.gap = shelf::gapAfter(b.id, *tokens_);
      s.key = quint64(b.id);
      specs.append(s);
      ids.append(b.id);
    }
  }
  palette_ = shelf::paletteSequence(ids, int(tokens_->spines.size()));
  layoutWidth_ = viewport()->width();
  layoutHeight_ = viewport()->height();
  layout_ = shelf::layoutSpines(specs, layoutWidth_, layoutHeight_, *tokens_, props_);
  wall_ = QPixmap();
  light_ = QPixmap();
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

QRect SpineShelfView::hoverDirtyRect(int position) const {
  return viewportRect(position).adjusted(-24, -24 - tokens_->hoverLift, 44, 16);
}

int SpineShelfView::positionAt(const QPoint& pt) const {
  if (layout_.rowCount == 0) {
    return -1;
  }
  const int y = pt.y() + verticalScrollBar()->value();
  if (y < 0 || y >= layout_.rowCount * layout_.rowHeight) {
    return -1;
  }
  const int row = y / layout_.rowHeight;
  const int a = layout_.rowStart.at(row);
  const int b = row + 1 < layout_.rowCount ? layout_.rowStart.at(row + 1) : int(order_.size());
  const QPointF c(pt.x(), y);
  for (int pos = a; pos < b; ++pos) {
    const QRect r = layout_.rects[pos];
    const double lean = layout_.lean[pos];
    if (lean == 0.0) {
      if (r.contains(pt.x(), y)) {
        return pos;
      }
      continue;
    }
    // a leaning book: undo its tilt about the bottom-left corner, then test the upright rect
    const QPointF pivot(r.left(), r.bottom() + 1);
    QTransform tr;
    tr.translate(pivot.x(), pivot.y());
    tr.rotate(lean);
    tr.translate(-pivot.x(), -pivot.y());
    if (QRectF(r).contains(tr.map(c))) {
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
  const shelf::WallGeometry g = shelf::wallGeometry(viewport()->width(), viewport()->height(), *tokens_);
  if (viewport()->width() != layoutWidth_ || g.sectionRows != layout_.wall.sectionRows ||
      g.rowHeight != layout_.wall.rowHeight) {
    relayout();
  } else {
    layoutHeight_ = viewport()->height();
    updateGeometries();
  }
}

void SpineShelfView::scrollContentsBy(int, int) {
  hideTip();
  viewport()->update();
}

void SpineShelfView::changeEvent(QEvent* event) {
  QAbstractItemView::changeEvent(event);
  if (event->type() == QEvent::ScreenChangeInternal) {
    spines_.clear();
    dropCaches();
  }
}

void SpineShelfView::hideEvent(QHideEvent* event) {
  hideTip();
  QAbstractItemView::hideEvent(event);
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

// ---- shelf marks ----

QRect SpineShelfView::letterRect(int bay, int line) const {
  return layout_.letterRect(bay, line).translated(0, -verticalScrollBar()->value());
}

int SpineShelfView::letterAt(const QPoint& pt) const {
  if (layout_.lineCount == 0) {
    return -1;
  }
  const int y = pt.y() + verticalScrollBar()->value();
  if (y < 0 || y >= layout_.contentHeight) {
    return -1;
  }
  const int line = y / layout_.rowHeight;
  for (int bay = 0; bay < layout_.wall.bays; ++bay) {
    if (layout_.letterRect(bay, line).contains(pt.x(), y)) {
      return line;
    }
  }
  return -1;
}

void SpineShelfView::jumpToLine(int line) {
  if (line < 0 || line >= layout_.lineCount) {
    return;
  }
  QScrollBar* bar = verticalScrollBar();
  bar->setValue(std::clamp(layout_.rowTop(line), bar->minimum(), bar->maximum()));
  if (books_ && line < layout_.rowCount && selectionModel()) {
    const int pos = layout_.rowStart.at(line);
    selectionModel()->setCurrentIndex(books_->index(order_[pos], 0), QItemSelectionModel::NoUpdate);
  }
}

void SpineShelfView::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    const int line = letterAt(event->position().toPoint());
    if (line >= 0) {
      jumpToLine(line);
      event->accept();
      return;
    }
  }
  QAbstractItemView::mousePressEvent(event);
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
  if (modelRow != old) {
    hideTip();
  }
  auto dirty = [&](int row) {
    if (row >= 0) {
      viewport()->update(hoverDirtyRect(positionOfRow(row)));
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
  const QPoint pt = event->position().toPoint();
  const int pos = positionAt(pt);
  setHoveredRow(pos < 0 ? -1 : order_[pos]);
  if (letterAt(pt) >= 0) {
    viewport()->setCursor(Qt::PointingHandCursor);
  } else {
    viewport()->unsetCursor();
  }
  QAbstractItemView::mouseMoveEvent(event);
}

void SpineShelfView::leaveEvent(QEvent* event) {
  setHoveredRow(-1);
  viewport()->unsetCursor();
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
  if (b.hasFormat(QStringLiteral("pdf"))) {
    html += QStringLiteral("<br>%1").arg(b.hasFormat(QStringLiteral("epub")) ? tr("ePub and PDF") : tr("PDF"));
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

QWidget* SpineShelfView::tipCard() const { return tip_; }

void SpineShelfView::showTipFor(int modelRow, const QPoint& globalPos) {
  const QString html = toolTipFor(modelRow);
  if (html.isEmpty()) {
    hideTip();
    return;
  }
  const ShelfTokens& t = *tokens_;
  if (!tip_) {
    tip_ = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint);
    tip_->setAttribute(Qt::WA_ShowWithoutActivating);
    tip_->setAttribute(Qt::WA_TransparentForMouseEvents);
    tip_->setTextFormat(Qt::RichText);
  }
  auto css = [](const QColor& c) {
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alphaF(), 0, 'f', 2);
  };
  tip_->setStyleSheet(QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; padding: 6px 10px; }")
                          .arg(css(t.tipBackground), css(t.tipText), css(t.tipBorder)));
  tip_->setText(html);
  tip_->adjustSize();
  QPoint at = globalPos + QPoint(14, 18);
  if (const QScreen* screen = QGuiApplication::screenAt(globalPos)) {
    const QRect avail = screen->availableGeometry();
    at.setX(std::clamp(at.x(), avail.left(), std::max(avail.left(), avail.right() - tip_->width())));
    at.setY(std::clamp(at.y(), avail.top(), std::max(avail.top(), avail.bottom() - tip_->height())));
  }
  tip_->move(at);
  tip_->show();
  tip_->raise();
}

void SpineShelfView::hideTip() {
  if (tip_ && tip_->isVisible()) {
    tip_->hide();
  }
}

bool SpineShelfView::viewportEvent(QEvent* event) {
  if (event->type() == QEvent::ToolTip) {
    auto* he = static_cast<QHelpEvent*>(event);
    const int pos = positionAt(he->pos());
    if (pos >= 0) {
      showTipFor(order_[pos], he->globalPos());
    } else {
      hideTip();
    }
    event->accept();
    return true;
  }
  return QAbstractItemView::viewportEvent(event);
}

// ---- painting ----

// One section of the wall (every bay, sectionRows shelves): back panels, boards, and the uprights between and around.
const QPixmap& SpineShelfView::wallPixmap() const {
  const qreal dpr = devicePixelRatioF();
  const QSize key(viewport()->width(), sectionHeight());
  if (!wall_.isNull() && wallKey_ == key && cacheDpr_ == dpr) {
    return wall_;
  }
  cacheDpr_ = dpr;
  const ShelfTokens& t = *tokens_;
  const shelf::WallGeometry& wall = layout_.wall;
  QPixmap pm(key * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(t.appBackground);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, false);
  const int H = key.height();
  const int rh = layout_.rowHeight;
  const int clear = layout_.clearHeight;

  for (int bay = 0; bay < wall.bays; ++bay) {
    const int x = wall.bayLeft(bay);
    const int W = wall.bayWidth;
    QLinearGradient panel(0, 0, 0, H);
    panel.setColorAt(0, t.panelTop);
    panel.setColorAt(1, t.panelBottom);
    p.fillRect(QRect(x, 0, W, H), panel);
    for (int r = 0; r < wall.sectionRows; ++r) {
      const int top = r * rh;
      // under the board above: its shadow (10 px) and the wall's inner shadow (40 px)
      QLinearGradient inner(0, top, 0, top + t.panelInnerShadowHeight);
      inner.setColorAt(0, t.panelInnerShadow);
      inner.setColorAt(1, withAlpha(t.panelInnerShadow, 0));
      p.fillRect(QRect(x, top, W, t.panelInnerShadowHeight), inner);
      QLinearGradient cast(0, top, 0, top + t.boardShadow);
      cast.setColorAt(0, t.boardShadowColor);
      cast.setColorAt(1, withAlpha(t.boardShadowColor, 0));
      p.fillRect(QRect(x, top, W, t.boardShadow), cast);
      // the board: top surface, front edge
      const int surface = top + clear;
      const int front = surface + t.boardTop;
      if (t.boardGlow.alpha() > 0) {
        QLinearGradient up(0, surface - 8, 0, surface);
        up.setColorAt(0, withAlpha(t.boardGlow, 0));
        up.setColorAt(1, t.boardGlow);
        p.fillRect(QRect(x, surface - 8, W, 8), up);
        QLinearGradient down(0, front + t.boardFront, 0, front + t.boardFront + 8);
        down.setColorAt(0, t.boardGlow);
        down.setColorAt(1, withAlpha(t.boardGlow, 0));
        p.fillRect(QRect(x, front + t.boardFront, W, 8), down);
      }
      p.fillRect(QRect(x, surface, W, t.boardTop), t.boardTopSurface);
      p.fillRect(QRect(x, front, W, t.boardFront), t.boardFrontColor);
      if (t.wood) {
        p.fillRect(QRect(x, front, W, 1), t.boardHighlight);  // a 1 px highlight where the front edge starts
      } else {
        p.fillRect(QRect(x, surface, W, 1), t.boardHighlight);  // the slab's top edge
      }
      p.fillRect(QRect(x, front + t.boardFront - 1, W, 1), t.boardBottomEdge);
    }
  }
  // uprights, last, so they cover the ends of the boards
  for (int i = 0; i <= wall.bays; ++i) {
    const int x = wall.uprightLeft(i);
    const int uw = wall.uprightWidth;
    QLinearGradient face(0, 0, 0, H);
    face.setColorAt(0, t.uprightFace.lighter(int(t.uprightLighten)));
    face.setColorAt(1, t.uprightFace.darker(int(t.uprightDarken)));
    p.fillRect(QRect(x, 0, uw, H), face);
    if (t.uprightGrainAlpha > 0) {
      p.save();
      p.setOpacity(t.uprightGrainAlpha);
      p.drawTiledPixmap(QRect(x, 0, uw, H), uprightGrain());
      p.restore();
    }
    if (t.uprightHighlight.alpha() > 0) {
      p.fillRect(QRect(x, 0, 1, H), t.uprightHighlight);
    }
    if (t.uprightShadow.alpha() > 0) {
      p.fillRect(QRect(x + uw - 3, 0, 3, H), t.uprightShadow);
    }
    if (t.uprightEdge.alpha() > 0) {
      p.fillRect(QRect(x, 0, 1, H), t.uprightEdge);
      p.fillRect(QRect(x + uw - 1, 0, 1, H), t.uprightEdge);
    }
  }
  p.end();
  wall_ = pm;
  wallKey_ = key;
  return wall_;
}

// The top light of each bay: a warm radial glow from the top centre, drawn over the books.
const QPixmap& SpineShelfView::lightPixmap() const {
  const qreal dpr = devicePixelRatioF();
  const QSize key(viewport()->width(), sectionHeight());
  if (!light_.isNull() && light_.size() == key * dpr && cacheDpr_ == dpr) {
    return light_;
  }
  const ShelfTokens& t = *tokens_;
  const shelf::WallGeometry& wall = layout_.wall;
  QPixmap pm(key * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  const double ry = t.topLightFraction * key.height();
  const double rx = wall.bayWidth * 0.78;
  for (int bay = 0; bay < wall.bays; ++bay) {
    const double x = wall.bayLeft(bay);
    p.save();
    p.setClipRect(QRectF(x, 0, wall.bayWidth, key.height()));
    p.translate(x + wall.bayWidth / 2.0, 0);
    p.scale(rx / ry, 1.0);
    QRadialGradient g(QPointF(0, 0), ry);
    g.setColorAt(0.0, t.topLight);
    g.setColorAt(0.5, withAlpha(t.topLight, 0.42));
    g.setColorAt(1.0, withAlpha(t.topLight, 0));
    p.fillRect(QRectF(-ry, 0, 2 * ry, ry), g);
    p.restore();
  }
  p.end();
  light_ = pm;
  cacheDpr_ = dpr;
  return light_;
}

// The edges of the whole view, a little darker.
const QPixmap& SpineShelfView::vignettePixmap() const {
  const qreal dpr = devicePixelRatioF();
  const QSize key = viewport()->size();
  if (!vignette_.isNull() && vignetteKey_ == key && cacheDpr_ == dpr) {
    return vignette_;
  }
  QPixmap pm(key * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  const double radius = std::hypot(key.width(), key.height()) / 2.0;
  QRadialGradient g(QPointF(key.width() / 2.0, key.height() / 2.0), radius);
  g.setColorAt(0.0, QColor(0, 0, 0, 0));
  g.setColorAt(0.60, QColor(0, 0, 0, 0));
  g.setColorAt(1.0, QColor(0, 0, 0, int(tokens_->vignette * 255 + 0.5)));
  p.fillRect(QRect(QPoint(0, 0), key), g);
  p.end();
  vignette_ = pm;
  vignetteKey_ = key;
  cacheDpr_ = dpr;
  return vignette_;
}

QPixmap SpineShelfView::renderSpine(const BookRecord& book, double progress, int paletteIndex) const {
  const ShelfTokens& t = *tokens_;
  const int w = shelf::spineWidth(book, t);
  const int h = shelf::spineHeight(book, t, layout_.rowHeight);
  const qreal dpr = devicePixelRatioF();
  const QSize logical(w + kMarginLeft + kMarginRight, h + kMarginTop + t.shadowMarginBottom);
  QPixmap pm(logical * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::TextAntialiasing);

  const QColor fill = t.spines.value(paletteIndex, QColor(0x5A, 0x3A, 0x24));
  const bool vellum = paletteIndex == t.vellumIndex;
  const shelf::Wear wear = shelf::wearFor(book.id, t);
  const QRectF body(kMarginLeft, kMarginTop, w, h);
  const double baseY = body.bottom();

  // contact shadow where the book meets the shelf
  {
    QLinearGradient cs(0, baseY, 0, baseY + t.contactShadowPx);
    cs.setColorAt(0, t.contactShadow);
    cs.setColorAt(1, withAlpha(t.contactShadow, 0));
    p.fillRect(QRectF(body.left() + 1, baseY, w - 1, t.contactShadowPx), cs);
  }

  // the spine itself
  const QPainterPath path = spinePath(body, t.cornerTop, t.cornerBottom);
  QLinearGradient face(0, body.top(), 0, body.bottom());
  face.setColorAt(0, fill.lighter(int(t.lightenTop)));
  face.setColorAt(1, fill.darker(int(t.darkenBottom)));
  p.fillPath(path, face);
  p.save();
  p.setClipPath(path);
  if (t.wood) {
    // rubbed ends
    if (t.rubbedEnds.alpha() > 0) {
      QLinearGradient topEnd(0, body.top(), 0, body.top() + 4);
      topEnd.setColorAt(0, t.rubbedEnds);
      topEnd.setColorAt(1, withAlpha(t.rubbedEnds, 0));
      p.fillRect(QRectF(body.left(), body.top(), w, 4), topEnd);
      QLinearGradient botEnd(0, body.bottom() - 4, 0, body.bottom());
      botEnd.setColorAt(0, withAlpha(t.rubbedEnds, 0));
      botEnd.setColorAt(1, t.rubbedEnds);
      p.fillRect(QRectF(body.left(), body.bottom() - 4, w, 4), botEnd);
    }
    // raised bands: 1 px light over 1 px dark, irregularly spaced
    for (double f : wear.ridgeAt) {
      const double y = std::floor(body.top() + f * h);
      p.fillRect(QRectF(body.left(), y, w, 1), t.ridgeLight);
      p.fillRect(QRectF(body.left(), y + 1, w, 1), t.ridgeDark);
    }
    // a worn patch on about one book in three
    if (wear.patch && t.rubbedPatch.alpha() > 0) {
      p.save();
      p.translate(body.left() + wear.patchX * w, body.top() + wear.patchY * h);
      const double rx = std::max(3.0, wear.patchW * w / 2.0);
      const double ry = std::max(4.0, wear.patchH * h);
      p.scale(rx, ry);
      QRadialGradient g(QPointF(0, 0), 1.0);
      g.setColorAt(0, t.rubbedPatch);
      g.setColorAt(1, withAlpha(t.rubbedPatch, 0));
      p.fillRect(QRectF(-1, -1, 2, 2), g);
      p.restore();
    }
    // grain, multiplied in at 5 %
    if (t.grainAlpha > 0) {
      p.save();
      p.setCompositionMode(QPainter::CompositionMode_Multiply);
      p.setOpacity(t.grainAlpha * 2.0);
      p.drawTiledPixmap(body.toRect(), leatherGrain(), QPoint(int(wear.grainSeed % 64), int((wear.grainSeed >> 8) % 64)));
      p.restore();
    }
    // a faint warm wash over every spine
    if (t.warmWash.alpha() > 0) {
      p.save();
      p.setCompositionMode(QPainter::CompositionMode_Multiply);
      p.fillRect(body, t.warmWash);
      p.restore();
    }
    if (t.spineLeftHighlight.alpha() > 0) {
      p.fillRect(QRectF(body.left(), body.top(), t.spineLeftHighlightPx, h), t.spineLeftHighlight);
    }
  }
  if (t.spineRightShadow.alpha() > 0) {
    p.fillRect(QRectF(body.right() - t.spineRightShadowPx, body.top(), t.spineRightShadowPx, h), t.spineRightShadow);
  }
  // thin tooling: lines only, near the top and the bottom
  if (t.wood) {
    QColor goldLine = t.gold;
    goldLine.setAlphaF(t.goldBandAlpha);
    const int th = wear.bandThickness;
    auto band = [&](double fy) {
      const double y = std::floor(body.top() + fy * h);
      p.fillRect(QRectF(body.left(), y, w, th), goldLine);
      p.fillRect(QRectF(body.left(), y + th, w, 1), t.goldShadow);
    };
    band(0.10);
    if (wear.bandsTop > 1) {
      band(0.14);
    }
    band(0.88);
    if (wear.bandsBottom > 1) {
      band(0.84);
    }
  } else if (t.bandLine.alpha() > 0) {
    p.fillRect(QRectF(body.left(), std::floor(body.top() + 0.12 * h), w, 1), t.bandLine);
    p.fillRect(QRectF(body.left(), std::floor(body.top() + 0.88 * h), w, 1), t.bandLine);
  }
  p.restore();
  if (t.spineOutline.alpha() > 0) {
    p.setPen(QPen(t.spineOutline, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(spinePath(body.adjusted(0.5, 0.5, -0.5, -0.5), t.cornerTop, t.cornerBottom));
  }

  // ---- the stamped title, rotated 90 degrees so it reads top to bottom ----
  const QColor titleColor = vellum ? t.titleOnVellum : t.gold;
  QColor authorColor = t.authorColor;
  authorColor.setAlphaF(authorColor.alphaF() * t.authorOpacity);
  const int maxTitlePx = std::clamp(w - 4, t.titleMinPx, t.titlePx);
  auto stampFont = [&](int px, double spacingEm) {
    QFont f = fontFor(t, px, QFont::DemiBold);
    if (!t.titleUppercase) {
      f.setCapitalization(QFont::SmallCaps);
    }
    f.setLetterSpacing(QFont::AbsoluteSpacing, px * spacingEm);
    return f;
  };
  QFont af = fontFor(t, t.authorPx, QFont::Normal);
  if (!t.titleUppercase) {
    af.setCapitalization(QFont::SmallCaps);
  }
  af.setLetterSpacing(QFont::AbsoluteSpacing, t.authorPx * 0.06);
  const QFontMetricsF afm(af);

  const double cx = body.center().x();
  double zoneTop = body.top() + 0.17 * h;
  const double zoneBottom = body.top() + 0.83 * h;
  const QString number = shelf::seriesLabel(book);
  if (!number.isEmpty()) {
    QFont nf = fontFor(t, std::max(t.titleMinPx, maxTitlePx - 1), QFont::DemiBold);
    p.setFont(nf);
    p.setPen(titleColor);
    const QRectF nr(body.left(), zoneTop - 2, w, QFontMetricsF(nf).height());
    p.drawText(nr, Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine, number);
    zoneTop = nr.bottom() + 2;
  }
  const double zoneLen = std::max(0.0, zoneBottom - zoneTop);
  // The stamp drops a leading The/A/An (the tooltip card keeps the full title), then is fitted: smaller type and
  // tighter spacing first, two lines on a wide spine, an ellipsis only after that.
  QString title = shelf::stampTitle(book.title);
  if (t.titleUppercase) {
    title = title.toUpper();
  }
  QString author = book.author.trimmed();
  if (t.titleUppercase) {
    author = author.toUpper();
  }
  const double pad = wear.labelPanel ? 5.0 : 0.0;
  shelf::TitleFit fit;
  if (zoneLen > 10 && !title.isEmpty()) {
    fit = shelf::fitTitle(title, zoneLen - 2 * pad, w, maxTitlePx, t, [&](const QString& text, int px, double sp) {
      return QFontMetricsF(stampFont(px, sp)).horizontalAdvance(text);
    });
  }
  const QFont tf = stampFont(fit.px, fit.spacingEm);
  const QFontMetricsF tfm(tf);
  const double tLH = tfm.height() * 0.92;
  const double aLH = afm.height() * 0.92;
  // the author line only on a wide spine (more than 28 px), and only if its column fits beside the title's
  QString shownAuthor =
      shelf::showsAuthor(w, t) && !author.isEmpty() && zoneLen > 10 ? afm.elidedText(author, Qt::ElideRight, float(zoneLen - 2 * pad)) : QString();
  if (!shownAuthor.isEmpty() && fit.lines.size() * tLH + aLH + 1.0 > w - 4) {
    shownAuthor.clear();
  }
  const double authorLen = afm.horizontalAdvance(shownAuthor);
  const double colsW = fit.lines.size() * tLH + (shownAuthor.isEmpty() ? 0.0 : aLH + 1.0);
  const double colsLeft = cx - colsW / 2;
  const double authorX = colsLeft + aLH / 2;
  const double longest = std::max(fit.length, authorLen);
  const double textTop = zoneTop + (zoneLen - longest) / 2.0;
  if (wear.labelPanel && longest > 0) {
    const QRectF panel(body.left() + 2, textTop - 4, w - 4, longest + 8);
    p.setPen(QPen(t.labelBorder, 1));
    p.setBrush(t.labelPanel);
    p.drawRect(panel.adjusted(0.5, 0.5, -0.5, -0.5));
  }
  auto drawRotated = [&](const QString& text, const QFont& font, const QColor& color, double x, double y0, double len) {
    p.save();
    p.translate(0, y0);
    p.rotate(90);
    p.setFont(font);
    p.setPen(color);
    const double lh = QFontMetricsF(font).height();
    // rotated frame: u runs down the screen, v runs to the left; a column centred at screen x is at v = -x
    p.drawText(QRectF(0, -x - lh / 2, len + 2, lh), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
    p.restore();
  };
  // the first line is the rightmost column (the text runs top to bottom), the next one stands to its left
  for (int i = 0; i < fit.lines.size(); ++i) {
    drawRotated(fit.lines[i], tf, titleColor, colsLeft + colsW - tLH / 2 - i * tLH, textTop, longest);
  }
  if (!shownAuthor.isEmpty()) {
    drawRotated(shownAuthor, af, authorColor, authorX, textTop, longest);
  }

  // ---- format mark (0.4.0): a PDF wears "PDF" in the foot; a linked book "EPUB" over "PDF"; a plain ePub nothing ----
  if (book.hasFormat(QStringLiteral("pdf"))) {
    QFont mf = fontFor(t, t.formatMarkPx, QFont::DemiBold);
    mf.setLetterSpacing(QFont::AbsoluteSpacing, t.formatMarkPx * 0.08);
    p.setFont(mf);
    p.setPen(titleColor);
    const double lh = QFontMetricsF(mf).height();
    const bool linked = book.hasFormat(QStringLiteral("epub"));
    const double top = body.top() + 0.86 * h;
    if (linked) {
      p.drawText(QRectF(body.left(), top, w, lh), Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine,
                 QStringLiteral("EPUB"));
    }
    p.drawText(QRectF(body.left(), top + (linked ? lh : 0), w, lh), Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine,
               QStringLiteral("PDF"));
  }

  // ---- reading progress: a 3 px bar at the foot; a finished book also wears a 4 px band at the top ----
  const shelf::ReadState state = shelf::readState(progress);
  if (state != shelf::ReadState::Unread) {
    p.save();
    p.setClipPath(path);
    p.fillRect(QRectF(body.left(), body.bottom() - t.progressBar, w, t.progressBar), t.progressTrack);
    const double frac = state == shelf::ReadState::Finished ? 1.0 : progress;
    p.fillRect(QRectF(body.left(), body.bottom() - t.progressBar, std::max(1.0, w * frac), t.progressBar), t.progressFill);
    if (state == shelf::ReadState::Finished) {
      p.fillRect(QRectF(body.left(), body.top(), w, t.finishedBand), t.progressFill);
    }
    p.restore();
  }
  p.end();
  return pm;
}

QPixmap SpineShelfView::spinePixmap(int modelRow) const {
  if (!books_ || modelRow < 0 || modelRow >= books_->bookCount()) {
    return {};
  }
  const BookRecord& b = books_->books()[modelRow];
  const int pos = positionOfRow(modelRow);
  const int idx = palette_.value(pos, shelf::paletteIndex(b.id, int(tokens_->spines.size())));
  const qint64 key = (b.id << 14) | (qint64(idx) << 10) | qint64(std::min(layout_.rowHeight, 1023));
  if (QPixmap* hit = spines_.object(key)) {
    return *hit;
  }
  auto* pm = new QPixmap(renderSpine(b, books_->progressOfBook(b.id), idx));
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
  const double lean = layout_.lean.value(position);
  const double base = missing ? 0.45 : 1.0;
  const QPointF pivot(r.left(), r.bottom() + 1);
  p.save();
  p.setOpacity(base);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  p.setRenderHint(QPainter::Antialiasing);
  if (lean != 0.0) {  // leaning against the book before it: tilted about its bottom-left corner
    p.translate(pivot);
    p.rotate(-lean);
    p.translate(-pivot);
  }
  if (amount > 0) {
    // pulled toward the viewer: a little up and larger about its base, brightened, with a wider shadow
    const double lift = t.hoverLift * amount;
    const double scale = 1.0 + (t.hoverScale - 1.0) * amount;
    const QPointF foot(r.center().x(), r.bottom() + 1);
    p.save();
    QColor sh = t.hoverShadow;
    sh.setAlphaF(sh.alphaF() * amount);
    softShape(p, QRectF(r).adjusted(1, 3, 2, 3).translated(0, -lift / 2), sh, t.hoverShadowBlur, false, 2);
    p.restore();
    p.translate(foot.x(), foot.y() - lift);
    p.scale(scale, scale);
    p.translate(-foot.x(), -foot.y());
  }
  p.drawPixmap(r.topLeft() - spineOrigin(), pm);
  if (amount > 0) {
    if (hoverBrightRow_ != row || hoverBright_.isNull() || hoverBright_.size() != pm.size()) {
      QPixmap lit = pm;
      QPainter q(&lit);
      q.setCompositionMode(QPainter::CompositionMode_SourceAtop);
      q.fillRect(QRect(QPoint(0, 0), lit.size()), QColor(255, 238, 205, int(t.hoverBrighten * 255 + 0.5)));
      q.end();
      hoverBright_ = lit;
      hoverBrightRow_ = row;
    }
    p.setOpacity(base * amount);
    p.drawPixmap(r.topLeft() - spineOrigin(), hoverBright_);
    p.setOpacity(base);
    if (!t.wood) {  // zterminal: the hovered book gets the green outline
      p.setPen(QPen(t.selectionOutline, 1));
      p.setBrush(Qt::NoBrush);
      p.drawRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5));
    }
  }

  const QModelIndex idx = books_->index(row, 0);
  const bool selected = selectionModel() && selectionModel()->isSelected(idx);
  const bool current = idx == currentIndex();
  if (selected || (current && hasFocus())) {
    const QRectF outline = QRectF(r).adjusted(-0.5, -0.5, 0.5, 0.5);
    p.setOpacity(1.0);
    if (selected) {
      QColor tint = t.selectionOutline;
      tint.setAlpha(46);
      p.fillRect(QRectF(r), tint);
      p.setPen(QPen(t.selectionOutline, 1.5));
    } else {
      p.setPen(QPen(t.selectionOutline, 1, Qt::DotLine));
    }
    p.setBrush(Qt::NoBrush);
    p.drawRect(outline);
  }
  p.restore();
}

void SpineShelfView::paintLetters(QPainter& p, const QRect& dirty) {
  const ShelfTokens& t = *tokens_;
  const int vs = verticalScrollBar()->value();
  const int first = std::max(0, (vs + dirty.top()) / layout_.rowHeight);
  const int last = std::min(layout_.lineCount - 1, (vs + dirty.bottom()) / layout_.rowHeight);
  p.save();
  p.setFont(fontFor(t, t.letterPx, QFont::DemiBold));
  p.setPen(t.rowLetter);
  p.setRenderHint(QPainter::TextAntialiasing);
  for (int line = first; line <= last; ++line) {
    const QString letter = layout_.letterOfLine(line);
    for (int bay = 0; bay < layout_.wall.bays; ++bay) {
      p.drawText(letterRect(bay, line), Qt::AlignCenter, letter);
    }
  }
  p.restore();
}

void SpineShelfView::paintProp(QPainter& p) {
  const QRect r = propRect();
  if (r.isNull() || !r.intersects(viewport()->rect())) {
    return;
  }
  p.drawPixmap(r.topLeft(), atlasPixmap());
}

// The ladder: two dark wood rails and rungs every 28 px, leaning 12 degrees to the right on the last upright, its
// right rail on the board. Flat colour and a 1 px lighter edge on the rails: no carving.
void SpineShelfView::paintLadder(QPainter& p) {
  const QRect box = ladderRect();
  if (box.isNull() || !box.intersects(viewport()->rect())) {
    return;
  }
  const ShelfTokens& t = *tokens_;
  const int h = layout_.ladderBodyHeight;
  const int w = t.ladderWidth;
  p.save();
  p.setRenderHint(QPainter::Antialiasing);
  p.translate(QPointF(layout_.ladderFoot.x() + 1, layout_.ladderFoot.y() - verticalScrollBar()->value()));
  p.rotate(t.ladderLeanDeg);
  p.setPen(Qt::NoPen);
  p.setBrush(t.ladderRungColor);
  for (int y = t.ladderRungPitch; y < h - 4; y += t.ladderRungPitch) {
    p.drawRect(QRectF(-w + t.ladderRail, -y, w - 2 * t.ladderRail, 2));
  }
  p.setBrush(t.ladderRailColor);
  p.drawRect(QRectF(-w, -h, t.ladderRail, h));
  p.drawRect(QRectF(-t.ladderRail, -h, t.ladderRail, h));
  p.setBrush(QColor(255, 235, 190, 26));  // a faint highlight on each rail's left edge
  p.drawRect(QRectF(-w, -h, 1, h));
  p.drawRect(QRectF(-t.ladderRail, -h, 1, h));
  p.restore();
}

void SpineShelfView::paintEmpty(QPainter& p) {
  if (!order_.isEmpty()) {
    return;
  }
  const ShelfTokens& t = *tokens_;
  const QString text = tr("No books yet");
  const QString hint = tr("Drop .epub files here, or use File ▸ Import ePubs…");
  QFont f = fontFor(t, 16, QFont::DemiBold);
  QFont hf = fontFor(t, 12, QFont::Normal);
  p.save();
  const QFontMetricsF fm(f);
  const QFontMetricsF hm(hf);
  const int line = 0;  // the first shelf (the Atlas stands on a lower one, or beside it on a second bay)
  const double cy = layout_.rowTop(line) + layout_.clearHeight / 2.0 - verticalScrollBar()->value();
  const double textW = std::max(fm.horizontalAdvance(text), hm.horizontalAdvance(hint));
  // centred in a bay's opening (the second one when there are two, so the Atlas keeps the first), not over an upright
  const int bay = layout_.wall.bays >= 2 ? 1 : 0;
  const double cx = layout_.wall.bayLeft(bay) + layout_.wall.bayWidth / 2.0;
  const QRectF box(cx - textW / 2.0 - 18, cy - (fm.height() + hm.height()) / 2.0 - 10, textW + 36,
                   fm.height() + hm.height() + 22);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 110));
  p.drawRoundedRect(box, 3, 3);
  QColor c = t.emptyText;
  c.setAlpha(225);
  p.setFont(f);
  p.setPen(c);
  p.drawText(QRectF(box.left(), box.top() + 8, box.width(), fm.height()), Qt::AlignCenter, text);
  c.setAlpha(165);
  p.setFont(hf);
  p.setPen(c);
  p.drawText(QRectF(box.left(), box.top() + 10 + fm.height(), box.width(), hm.height()), Qt::AlignCenter, hint);
  p.restore();
}

void SpineShelfView::paintEvent(QPaintEvent* event) {
  QPainter p(viewport());
  const ShelfTokens& t = *tokens_;
  p.setClipRect(event->rect());
  p.fillRect(event->rect(), t.appBackground);
  const int vs = verticalScrollBar()->value();
  if (layout_.contentHeight - vs < viewport()->height()) {  // a few px of floor under the last board
    p.fillRect(QRect(0, layout_.contentHeight - vs, viewport()->width(), viewport()->height()), t.uprightFace);
  }
  const int rh = layout_.rowHeight;
  const int sectionH = sectionHeight();
  const QPixmap& wallPm = wallPixmap();
  const QPixmap& lightPm = lightPixmap();
  for (int s = 0; s < layout_.sections; ++s) {
    const int sy = s * sectionH - vs;
    if (sy + sectionH <= event->rect().top() || sy > event->rect().bottom()) {
      continue;
    }
    p.drawPixmap(0, sy, wallPm);
  }
  // the books on the visible shelves
  const int firstLine = std::max(0, (vs + event->rect().top()) / rh);
  const int lastLine = std::min((vs + event->rect().bottom()) / rh, layout_.rowCount - 1);
  int hoveredPos = -1;
  for (int line = firstLine; line <= lastLine; ++line) {
    const int a = layout_.rowStart.at(line);
    const int b = line + 1 < layout_.rowCount ? layout_.rowStart.at(line + 1) : int(order_.size());
    for (int pos = a; pos < b; ++pos) {
      if (order_[pos] == hoveredRow_ && hoverAmount_ > 0) {
        hoveredPos = pos;
        continue;
      }
      const QRect r = viewportRect(pos);
      const int reach = layout_.lean[pos] != 0.0 ? 20 : 0;
      if (!r.adjusted(-kMarginLeft - 4 - reach, -kMarginTop - 4, kMarginRight + 4, t.shadowMarginBottom).intersects(event->rect())) {
        continue;
      }
      paintSpine(p, pos, false);
    }
  }
  paintProp(p);
  paintLadder(p);
  // the warm light from above, over the books
  for (int s = 0; s < layout_.sections; ++s) {
    const int sy = s * sectionH - vs;
    if (sy + sectionH <= event->rect().top() || sy > event->rect().bottom()) {
      continue;
    }
    p.drawPixmap(0, sy, lightPm);
  }
  paintLetters(p, event->rect());
  if (hoveredPos >= 0) {
    paintSpine(p, hoveredPos, true);  // last, so the pulled-out book overlaps its neighbours
  }
  paintEmpty(p);
  p.drawPixmap(0, 0, vignettePixmap());
}

}  // namespace zreader
