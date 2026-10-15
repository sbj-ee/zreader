#include "InfinityGeometry.hpp"

#include <algorithm>
#include <cmath>

namespace zreader {

namespace {
// Max of the Bernoulli lemniscate's y, 1 / (2 sqrt 2); used to fill the 2:1 box.
constexpr double kLemniscateMaxY = 0.35355339059327373;

double wrap01(double f) {
  double w = f - std::floor(f);
  return (w >= 1.0) ? 0.0 : w;
}
}  // namespace

QPointF InfinityGeometry::unitPoint(double t) {
  const double s = std::sin(t);
  const double c = std::cos(t);
  const double d = 1.0 + s * s;
  return QPointF(c / d, (s * c / d) / kLemniscateMaxY * 0.5);
}

InfinityGeometry::InfinityGeometry(const QRectF& bounds, int samples) : samples_(std::max(8, samples)) {
  const double w = std::max(0.0, std::min(bounds.width(), bounds.height() * 2.0));
  const double h = w / 2.0;
  box_ = QRectF(bounds.center().x() - w / 2.0, bounds.center().y() - h / 2.0, w, h);
  const QPointF c = box_.center();
  pts_.reserve(samples_ + 1);
  cum_.reserve(samples_ + 1);
  double len = 0.0;
  for (int i = 0; i <= samples_; ++i) {
    const QPointF u = unitPoint(2.0 * kPi * i / samples_);
    const QPointF p(c.x() + u.x() * (w / 2.0), c.y() + u.y() * h);
    if (i > 0) {
      len += std::hypot(p.x() - pts_.last().x(), p.y() - pts_.last().y());
    }
    pts_.append(p);
    cum_.append(len);
  }
  pts_.last() = pts_.first();  // close exactly (cos/sin of 2pi differ by rounding)
  total_ = len;
}

QPainterPath InfinityGeometry::path() const {
  QPainterPath p;
  p.moveTo(pts_.first());
  for (int i = 1; i < pts_.size(); ++i) {
    p.lineTo(pts_.at(i));
  }
  p.closeSubpath();
  return p;
}

QPointF InfinityGeometry::pointAtFraction(double f) const {
  if (total_ <= 0.0) {
    return pts_.first();
  }
  const double target = wrap01(f) * total_;
  const auto it = std::upper_bound(cum_.begin(), cum_.end(), target);
  int hi = static_cast<int>(it - cum_.begin());
  hi = std::clamp(hi, 1, static_cast<int>(cum_.size()) - 1);
  const int lo = hi - 1;
  const double span = cum_.at(hi) - cum_.at(lo);
  const double k = span > 0.0 ? (target - cum_.at(lo)) / span : 0.0;
  return pts_.at(lo) + (pts_.at(hi) - pts_.at(lo)) * k;
}

QPainterPath InfinityGeometry::segmentPath(double headFraction, double lengthFraction) const {
  const double len = std::clamp(lengthFraction, 0.0, 1.0);
  const double start = headFraction - len;
  const int steps = std::max(2, static_cast<int>(std::ceil(len * samples_)));
  QPainterPath p;
  p.moveTo(pointAtFraction(start));
  for (int i = 1; i <= steps; ++i) {
    p.lineTo(pointAtFraction(start + len * i / steps));
  }
  return p;
}

double spinnerPhaseAt(qint64 elapsedMs, int periodMs) {
  if (periodMs <= 0) {
    return 0.0;
  }
  return wrap01(static_cast<double>(elapsedMs) / static_cast<double>(periodMs));
}

double advanceSpinnerPhase(double phase, qint64 deltaMs, int periodMs) {
  if (periodMs <= 0) {
    return wrap01(phase);
  }
  return wrap01(phase + static_cast<double>(deltaMs) / static_cast<double>(periodMs));
}

}  // namespace zreader
