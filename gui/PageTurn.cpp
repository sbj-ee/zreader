#include "PageTurn.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace zreader {

namespace {

constexpr double kPi = 3.14159265358979323846;

QColor withAlpha(QColor c, double factor) {
  c.setAlphaF(std::clamp(c.alphaF() * factor, 0.0, 1.0));
  return c;
}

QColor clear(const QColor& c) {
  QColor t = c;
  t.setAlpha(0);
  return t;
}

// Keeps the part of the convex polygon where (p - m) . n <= 0 (keepNegative) or >= 0.
QPolygonF clipHalfPlane(const QPolygonF& poly, QPointF m, QPointF n, bool keepNegative) {
  QPolygonF out;
  const int count = int(poly.size());
  auto dist = [&](const QPointF& p) {
    const double d = (p.x() - m.x()) * n.x() + (p.y() - m.y()) * n.y();
    return keepNegative ? -d : d;
  };
  for (int i = 0; i < count; ++i) {
    const QPointF a = poly.at(i);
    const QPointF b = poly.at((i + 1) % count);
    const double da = dist(a), db = dist(b);
    if (da >= 0) {
      out << a;
    }
    if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
      const double t = da / (da - db);
      out << QPointF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t);
    }
  }
  return out;
}

QPolygonF reflect(const QPolygonF& poly, QPointF m, QPointF n) {
  QPolygonF out;
  for (const QPointF& p : poly) {
    const double d = (p.x() - m.x()) * n.x() + (p.y() - m.y()) * n.y();
    out << QPointF(p.x() - 2 * d * n.x(), p.y() - 2 * d * n.y());
  }
  return out;
}

// Liang-Barsky: the part of the infinite line through `a` with direction `d` that lies in `r`.
QLineF clipLine(QPointF a, QPointF d, const QRectF& r) {
  double t0 = -1e9, t1 = 1e9;
  auto clipT = [&](double p, double q) {
    if (std::abs(p) < 1e-12) {
      return q >= 0;
    }
    const double t = q / p;
    if (p < 0) {
      t0 = std::max(t0, t);
    } else {
      t1 = std::min(t1, t);
    }
    return true;
  };
  if (!clipT(-d.x(), a.x() - r.left()) || !clipT(d.x(), r.right() - a.x()) || !clipT(-d.y(), a.y() - r.top()) ||
      !clipT(d.y(), r.bottom() - a.y()) || t0 > t1) {
    return QLineF();
  }
  return QLineF(a + d * t0, a + d * t1);
}

void drawPix(QPainter& p, const QRectF& area, const QPixmap& pm) {
  if (!pm.isNull()) {
    p.drawPixmap(area, pm, QRectF(QPointF(0, 0), QSizeF(pm.size())));
  }
}

void paintCurl(QPainter& p, const QRectF& area, const QPixmap& a, const QPixmap& b, double e, bool spread,
               const PageTurnTokens& t) {
  drawPix(p, area, a);
  if (e <= 0.0) {
    return;
  }
  if (e >= 1.0) {
    drawPix(p, area, b);
    return;
  }
  const QRectF page = spread ? QRectF(area.center().x(), area.top(), area.width() / 2.0, area.height()) : area;
  const CurlGeometry g = curlGeometry(page, e, t.lift);
  if (!g.folded) {
    return;
  }
  const double bell = std::sin(kPi * e);
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  // The next page, in the part that has lifted away.
  QPainterPath revealed;
  revealed.addPolygon(g.revealed);
  revealed.closeSubpath();
  p.save();
  p.setClipPath(revealed);
  drawPix(p, area, b);
  // Shadow cast by the lifting page onto the page beneath; it shrinks as the turn completes.
  const double castLen = std::max(1.0, t.edgeShadowPx * (1.0 - e));
  QLinearGradient cast(g.mid, g.mid + g.normal * castLen);
  cast.setColorAt(0.0, t.edgeShadow);
  cast.setColorAt(1.0, clear(t.edgeShadow));
  p.fillRect(area, cast);
  p.restore();

  // Page-stack lines on the outer edges, and the gutter shadow, fade in and out with the turn.
  p.save();
  p.setRenderHint(QPainter::Antialiasing, false);
  p.setOpacity(bell);
  const int lines = std::clamp(t.stackLines, 0, 6);
  for (int i = 0; i < lines; ++i) {
    p.setPen(QPen(i % 2 == 0 ? t.stackLineA : t.stackLineB, 1));
    const double x = area.right() - 0.5 - i;
    p.drawLine(QPointF(x, area.top() + i + 1), QPointF(x, area.bottom() - i));
    if (spread) {
      const double xl = area.left() + 0.5 + i;
      p.drawLine(QPointF(xl, area.top() + i + 1), QPointF(xl, area.bottom() - i));
    }
  }
  if (spread) {
    const double cx = area.center().x();
    QLinearGradient left(cx, 0, cx - t.gutterPx, 0);
    left.setColorAt(0.0, t.gutterShadow);
    left.setColorAt(1.0, clear(t.gutterShadow));
    p.fillRect(QRectF(cx - t.gutterPx, area.top(), t.gutterPx, area.height()), left);
    QLinearGradient right(cx, 0, cx + t.gutterPx, 0);
    right.setColorAt(0.0, t.gutterShadow);
    right.setColorAt(1.0, clear(t.gutterShadow));
    p.fillRect(QRectF(cx, area.top(), t.gutterPx, area.height()), right);
  }
  p.restore();

  // The back of the lifted page: paper tone, its own text showing through mirrored, then the shading.
  QPainterPath flap;
  flap.addPolygon(g.flap);
  flap.closeSubpath();
  QPainterPath bounds;
  bounds.addRect(area);
  flap = flap.intersected(bounds);
  p.save();
  p.setClipPath(flap);
  p.fillPath(flap, t.back);
  const QPointF nrm = g.normal;
  const double mdot = g.mid.x() * nrm.x() + g.mid.y() * nrm.y();
  QTransform mirror(1 - 2 * nrm.x() * nrm.x(), -2 * nrm.x() * nrm.y(), -2 * nrm.x() * nrm.y(),
                    1 - 2 * nrm.y() * nrm.y(), 2 * mdot * nrm.x(), 2 * mdot * nrm.y());
  p.save();
  p.setTransform(mirror, true);
  p.setOpacity(t.ghostOpacity);
  drawPix(p, area, a);
  p.restore();
  // Near the end of a two-page turn the back face becomes the next left-hand page, so nothing pops.
  if (spread) {
    const double k = std::clamp((e - 0.8) / 0.2, 0.0, 1.0);
    if (k > 0.0) {
      p.setOpacity(k);
      drawPix(p, area, b);
      p.setOpacity(1.0);
    }
  }
  // Shading across the curl band: lit crest at the fold, then the paper tone, then the shadow on the trailing side.
  const double crest = std::clamp(0.5 * t.curlRadiusFrac * page.width() / std::max(1, t.bandPx), 0.1, 0.35);
  QLinearGradient shade(g.mid, g.mid - nrm * t.bandPx);
  shade.setColorAt(0.0, t.crestHighlight);
  shade.setColorAt(crest, clear(t.crestHighlight));
  shade.setColorAt(0.75, t.curlShadow);
  shade.setColorAt(1.0, clear(t.curlShadow));
  p.fillRect(area, shade);
  p.restore();

  // The hairline along the turning edge.
  if (!g.fold.isNull()) {
    p.setPen(QPen(t.hairline, 1));
    p.drawLine(g.fold);
  }
  p.restore();
}

void paintSlide(QPainter& p, const QRectF& area, const QPixmap& a, const QPixmap& b, double e, int direction,
                const PageTurnTokens& t) {
  const double w = area.width();
  const double sign = direction >= 0 ? -1.0 : 1.0;  // forward: the current page leaves to the left
  p.save();
  p.setClipRect(area);
  drawPix(p, area.translated(sign * w * e, 0), a);
  drawPix(p, area.translated(-sign * w * (1.0 - e), 0), b);
  // A soft edge on the incoming page where the two meet.
  const double edge = direction >= 0 ? area.right() - w * e : area.left() + w * e;
  const double len = 24.0;
  const double dirx = direction >= 0 ? 1.0 : -1.0;
  QLinearGradient g(edge, 0, edge + dirx * len, 0);
  g.setColorAt(0.0, withAlpha(t.edgeShadow, 0.5));
  g.setColorAt(1.0, clear(t.edgeShadow));
  p.fillRect(QRectF(std::min(edge, edge + dirx * len), area.top(), len, area.height()), g);
  p.restore();
}

}  // namespace

// ---- vocabulary ----

QString turnStyleId(TurnStyle s) {
  switch (s) {
    case TurnStyle::Slide:
      return QStringLiteral("slide");
    case TurnStyle::Fade:
      return QStringLiteral("fade");
    case TurnStyle::None:
      return QStringLiteral("none");
    case TurnStyle::Curl:
      break;
  }
  return QStringLiteral("curl");
}

TurnStyle turnStyleFromId(const QString& id, TurnStyle fallback) {
  const QString k = id.trimmed().toLower();
  if (k == QLatin1String("curl")) {
    return TurnStyle::Curl;
  }
  if (k == QLatin1String("slide")) {
    return TurnStyle::Slide;
  }
  if (k == QLatin1String("fade")) {
    return TurnStyle::Fade;
  }
  if (k == QLatin1String("none")) {
    return TurnStyle::None;
  }
  return fallback;
}

QString turnSpeedId(TurnSpeed s) {
  switch (s) {
    case TurnSpeed::Slow:
      return QStringLiteral("slow");
    case TurnSpeed::Fast:
      return QStringLiteral("fast");
    case TurnSpeed::Normal:
      break;
  }
  return QStringLiteral("normal");
}

TurnSpeed turnSpeedFromId(const QString& id, TurnSpeed fallback) {
  const QString k = id.trimmed().toLower();
  if (k == QLatin1String("slow")) {
    return TurnSpeed::Slow;
  }
  if (k == QLatin1String("normal")) {
    return TurnSpeed::Normal;
  }
  if (k == QLatin1String("fast")) {
    return TurnSpeed::Fast;
  }
  return fallback;
}

double turnSpeedFactor(TurnSpeed s) {
  switch (s) {
    case TurnSpeed::Slow:
      return 1.5;
    case TurnSpeed::Fast:
      return 0.65;
    case TurnSpeed::Normal:
      break;
  }
  return 1.0;
}

TurnPlan planTurn(TurnStyle style, TurnSpeed speed, bool reducedMotion, const PageTurnTokens& t) {
  TurnPlan plan;
  if (style == TurnStyle::None) {
    plan.style = TurnStyle::None;
    plan.durationMs = 0;
    return plan;
  }
  if (reducedMotion) {
    plan.style = TurnStyle::Fade;
    plan.durationMs = t.reducedMotionMs;
    plan.reduced = true;
    return plan;
  }
  plan.style = style;
  const int base = style == TurnStyle::Fade ? t.fadeStyleMs : t.durationMs;
  plan.durationMs = int(std::lround(base * turnSpeedFactor(speed)));
  return plan;
}

QEasingCurve pageTurnEasing(const PageTurnTokens& t) {
  QEasingCurve curve(QEasingCurve::BezierSpline);
  curve.addCubicBezierSegment(QPointF(t.bezierX1, t.bezierY1), QPointF(t.bezierX2, t.bezierY2), QPointF(1.0, 1.0));
  return curve;
}

// ---- geometry ----

CurlGeometry curlGeometry(const QRectF& page, double e, double lift) {
  CurlGeometry g;
  g.corner0 = page.bottomRight();
  QPolygonF rect;
  rect << page.topLeft() << page.topRight() << page.bottomRight() << page.bottomLeft();
  if (e <= 1e-4) {
    g.corner = g.corner0;
    g.flat = rect;
    return g;
  }
  e = std::min(e, 1.0);
  g.corner = QPointF(page.right() - e * 2.0 * page.width(), page.bottom() - lift * page.height() * std::sin(kPi * e));
  const QPointF d = g.corner0 - g.corner;
  const double len = std::hypot(d.x(), d.y());
  g.normal = QPointF(d.x() / len, d.y() / len);
  g.mid = (g.corner0 + g.corner) / 2.0;
  g.folded = true;
  g.flat = clipHalfPlane(rect, g.mid, g.normal, true);
  g.revealed = clipHalfPlane(rect, g.mid, g.normal, false);
  g.flap = reflect(g.revealed, g.mid, g.normal);
  g.fold = clipLine(g.mid, QPointF(-g.normal.y(), g.normal.x()), page);
  return g;
}

// ---- painting ----

void paintTurnFrame(QPainter& painter, const QRectF& area, const QPixmap& from, const QPixmap& to, double e,
                    int direction, TurnStyle style, bool spread, const PageTurnTokens& tokens) {
  e = std::clamp(e, 0.0, 1.0);
  if (e <= 0.0 || style == TurnStyle::None) {
    drawPix(painter, area, e >= 1.0 ? to : from);
    return;
  }
  if (e >= 1.0) {
    drawPix(painter, area, to);
    return;
  }
  switch (style) {
    case TurnStyle::Fade:
      drawPix(painter, area, from);
      painter.save();
      painter.setOpacity(e);
      drawPix(painter, area, to);
      painter.restore();
      return;
    case TurnStyle::Slide:
      paintSlide(painter, area, from, to, e, direction, tokens);
      return;
    case TurnStyle::Curl:
    case TurnStyle::None:
      break;
  }
  // Going back is the forward turn played the other way: the previous page is the one that turns.
  if (direction >= 0) {
    paintCurl(painter, area, from, to, e, spread, tokens);
  } else {
    paintCurl(painter, area, to, from, 1.0 - e, spread, tokens);
  }
}

// ---- the overlay ----

PageTurnOverlay::PageTurnOverlay(QWidget* parent) : QWidget(parent), tokens_(&pageTurnTokens("light")) {
  setAttribute(Qt::WA_TransparentForMouseEvents, true);
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setFocusPolicy(Qt::NoFocus);
  hide();
  connect(&anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    progress_ = v.toDouble();
    update();
  });
  connect(&anim_, &QVariantAnimation::finished, this, [this] {
    if (state_ == State::Playing) {
      progress_ = 1.0;
      finish(true);
    } else if (state_ == State::Settling) {
      const bool commit = progress_ >= 0.5;
      finish(commit);
    }
  });
}

void PageTurnOverlay::setThemeId(const QString& themeId) { tokens_ = &pageTurnTokens(themeId); }

void PageTurnOverlay::begin(const QPixmap& from, int direction, const TurnPlan& plan, bool spread, bool interactive) {
  anim_.stop();
  from_ = from;
  to_ = QPixmap();
  direction_ = direction >= 0 ? 1 : -1;
  plan_ = plan;
  spread_ = spread;
  interactive_ = interactive;
  releasePending_ = false;
  progress_ = 0.0;
  state_ = State::Waiting;
  raise();
  show();
  update();
}

void PageTurnOverlay::setTarget(const QPixmap& to) {
  if (state_ != State::Waiting) {
    return;
  }
  to_ = to;
  if (interactive_) {
    state_ = State::Dragging;
    if (releasePending_) {
      startSettle(willCommit());
    }
    update();
    return;
  }
  startPlay();
}

void PageTurnOverlay::startPlay() {
  state_ = State::Playing;
  anim_.stop();
  anim_.setEasingCurve(pageTurnEasing(*tokens_));
  anim_.setDuration(std::max(1, plan_.durationMs));
  anim_.setStartValue(0.0);
  anim_.setEndValue(1.0);
  anim_.start();
  update();
}

void PageTurnOverlay::setDragProgress(double e) {
  if (state_ != State::Waiting && state_ != State::Dragging) {
    return;
  }
  progress_ = std::clamp(e, 0.0, 1.0);
  update();
}

void PageTurnOverlay::release() {
  if (state_ == State::Waiting && interactive_) {
    releasePending_ = true;  // settle as soon as the picture of the next page is there
    return;
  }
  if (state_ != State::Dragging) {
    return;
  }
  startSettle(willCommit());
}

void PageTurnOverlay::startSettle(bool commit) {
  state_ = State::Settling;
  anim_.stop();
  anim_.setEasingCurve(QEasingCurve(commit ? QEasingCurve::OutCubic : QEasingCurve::OutQuad));
  const double from = progress_;
  const double to = commit ? 1.0 : 0.0;
  const int ms = commit ? std::max(tokens_->minSettleMs, int(std::lround(plan_.durationMs * (1.0 - from))))
                        : tokens_->snapBackMs;
  anim_.setDuration(std::max(1, ms));
  anim_.setStartValue(from);
  anim_.setEndValue(to);
  anim_.start();
}

void PageTurnOverlay::finish(bool commit) {
  anim_.stop();
  if (commit) {
    state_ = State::Idle;
    hide();
    from_ = QPixmap();
    to_ = QPixmap();
  } else {
    state_ = State::Settling;  // stays up until dismiss(); progress is 0, so it shows the old page
    progress_ = 0.0;
    update();
  }
  emit settled(commit);
}

void PageTurnOverlay::abort() {
  anim_.stop();
  state_ = State::Idle;
  hide();
  from_ = QPixmap();
  to_ = QPixmap();
}

void PageTurnOverlay::dismiss() { abort(); }

void PageTurnOverlay::showFrame(const QPixmap& from, const QPixmap& to, double e, int direction, TurnStyle style,
                                bool spread) {
  anim_.stop();
  from_ = from;
  to_ = to;
  direction_ = direction >= 0 ? 1 : -1;
  plan_.style = style;
  spread_ = spread;
  progress_ = std::clamp(e, 0.0, 1.0);
  state_ = State::Dragging;
  interactive_ = true;
  raise();
  show();
  update();
}

void PageTurnOverlay::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const QRectF area(rect());
  p.fillRect(area, tokens_->front);
  if (state_ == State::Waiting || to_.isNull()) {
    drawPix(p, area, from_);
    return;
  }
  paintTurnFrame(p, area, from_, to_, progress_, direction_, plan_.style, spread_, *tokens_);
}

}  // namespace zreader
