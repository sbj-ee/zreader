#include "InfinitySpinner.hpp"

#include "InfinityGeometry.hpp"

#include <QEasingCurve>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

namespace zreader {

QColor zterminalGreen() {
  return QColor(0x00, 0xCD, 0x00);
}

QColor spinnerOutlineColor(SpinnerTheme theme) {
  switch (theme) {
    case SpinnerTheme::Light:
      return QColor(0x8A, 0x90, 0x99);
    case SpinnerTheme::Sepia:
      return QColor(0xA0, 0x8C, 0x6A);
    case SpinnerTheme::Dark:
      return QColor(0x6B, 0x72, 0x80);
  }
  return QColor(0x8A, 0x90, 0x99);
}

InfinitySpinner::InfinitySpinner(QWidget* parent) : QWidget(parent), outline_(spinnerOutlineColor(theme_)) {
  setAttribute(Qt::WA_TranslucentBackground, false);
  setAccessibleName(QStringLiteral("Busy"));
  anim_.setStartValue(0.0);
  anim_.setEndValue(1.0);
  anim_.setEasingCurve(QEasingCurve::Linear);
  anim_.setLoopCount(-1);
  anim_.setDuration(periodMs_);
  connect(&anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    phase_ = v.toDouble();
    update();
  });
}

void InfinitySpinner::start() {
  spinning_ = true;
  updateAnimationState();
  update();
}

void InfinitySpinner::stop() {
  spinning_ = false;
  anim_.stop();
  update();
}

void InfinitySpinner::updateAnimationState() {
  const bool shouldRun = spinning_ && isVisible();
  if (shouldRun) {
    if (anim_.state() == QAbstractAnimation::Paused) {
      anim_.resume();
    } else if (anim_.state() == QAbstractAnimation::Stopped) {
      // Continue from the current phase so a pause/resume does not jump.
      anim_.start();
      anim_.setCurrentTime(static_cast<int>(std::lround(phase_ * periodMs_)) % std::max(1, periodMs_));
    }
  } else if (spinning_ && anim_.state() == QAbstractAnimation::Running) {
    anim_.pause();  // hidden: stop ticking, keep the position
  }
}

void InfinitySpinner::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  updateAnimationState();
}

void InfinitySpinner::hideEvent(QHideEvent* event) {
  QWidget::hideEvent(event);
  updateAnimationState();
}

void InfinitySpinner::setScale(qreal scale) {
  scale_ = std::clamp<qreal>(scale, 0.25, 32.0);
  updateGeometry();
  update();
}

QSize InfinitySpinner::sizeHint() const {
  return QSize(static_cast<int>(std::lround(kBaseWidth * scale_)), static_cast<int>(std::lround(kBaseHeight * scale_)));
}

QSize InfinitySpinner::minimumSizeHint() const {
  return QSize(std::max(8, static_cast<int>(std::lround(kBaseWidth * scale_ / 2))),
               std::max(4, static_cast<int>(std::lround(kBaseHeight * scale_ / 2))));
}

void InfinitySpinner::setPeriodMs(int ms) {
  periodMs_ = std::clamp(ms, 200, 20000);
  const bool wasRunning = anim_.state() == QAbstractAnimation::Running;
  anim_.stop();
  anim_.setDuration(periodMs_);
  if (spinning_) {
    anim_.setCurrentTime(static_cast<int>(std::lround(phase_ * periodMs_)) % periodMs_);
    if (wasRunning) {
      anim_.start();
    }
    updateAnimationState();
  }
}

void InfinitySpinner::setTheme(SpinnerTheme theme) {
  theme_ = theme;
  outline_ = spinnerOutlineColor(theme);
  update();
}

void InfinitySpinner::setOutlineColor(const QColor& color) {
  outline_ = color;
  update();
}

void InfinitySpinner::setPhase(double phase) {
  phase_ = phase - std::floor(phase);
  update();
}

void InfinitySpinner::paintEvent(QPaintEvent*) {
  QPainter p(this);
  paintSpinner(&p, QRectF(rect()), phase_, outline_, spinning_);
}

void InfinitySpinner::paintSpinner(QPainter* painter, const QRectF& rect, double phase, const QColor& outline,
                                   bool withSegment) {
  const double pen = std::max(1.5, std::min(rect.height(), rect.width() / 2.0) * 0.09);
  // Leave room for the stroke and the glow so nothing is clipped at the edges.
  const QRectF inner = rect.adjusted(pen * 2.5, pen * 2.5, -pen * 2.5, -pen * 2.5);
  if (inner.width() <= 0 || inner.height() <= 0) {
    return;
  }
  const InfinityGeometry geo(inner);

  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  // Faint muted outline.
  QColor faint = outline;
  faint.setAlpha(110);
  QPen outlinePen(faint, pen * 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  painter->setPen(outlinePen);
  painter->setBrush(Qt::NoBrush);
  painter->drawPath(geo.path());

  if (withSegment) {
    // The segment: pieces from the tail to the head with rising opacity (a fading
    // tail), each drawn as a wide soft halo plus a bright core -- the glow.
    const QColor green = zterminalGreen();
    constexpr int kPieces = 14;
    const double headFrac = phase;
    const double len = kSegmentLengthFraction;
    for (int layer = 0; layer < 2; ++layer) {
      for (int i = 0; i < kPieces; ++i) {
        const double a = static_cast<double>(i + 1) / kPieces;  // 0 at the tail, 1 at the head
        const double pieceHead = headFrac - len * (1.0 - a) - 0.0;
        const double pieceLen = len / kPieces * 1.15;            // slight overlap hides seams
        QColor c = green;
        QPen segPen;
        segPen.setCapStyle(Qt::RoundCap);
        segPen.setJoinStyle(Qt::RoundJoin);
        if (layer == 0) {  // halo
          c.setAlphaF(0.20 * a);
          segPen.setWidthF(pen * 3.4);
        } else {           // core
          c.setAlphaF(std::min(1.0, a * 1.15));
          segPen.setWidthF(pen * 1.25);
        }
        segPen.setColor(c);
        painter->setPen(segPen);
        painter->drawPath(geo.segmentPath(pieceHead, pieceLen));
      }
    }
  }
  painter->restore();
}

}  // namespace zreader
