#pragma once

#include <QList>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>

namespace zreader {

inline constexpr double kPi = 3.14159265358979323846;

// Geometry and animation math for the busy indicator (see InfinitySpinner): a
// lemniscate of Bernoulli (the infinity symbol) fitted into a 2:1 box, and a
// moving segment along it. Pure maths on QPointF/QPainterPath, so it is tested
// without any widget or display.
class InfinityGeometry {
 public:
  // Point on the unit lemniscate of Bernoulli for parameter t (radians):
  //   x = cos t / (1 + sin^2 t),  y = sin t cos t / (1 + sin^2 t)
  // with y rescaled so the curve fills the box x in [-1, 1], y in [-0.5, 0.5].
  // t = 0 is the right tip, t = pi the left tip; t = pi/2 and 3pi/2 are the
  // crossing at the centre.
  static QPointF unitPoint(double t);

  // Fits the curve into `bounds`: the largest centred 2:1 box inside it. `samples`
  // is the number of polyline pieces used for arc-length parametrisation.
  explicit InfinityGeometry(const QRectF& bounds, int samples = 360);

  // The 2:1 box the curve fills (centred in the rectangle given to the constructor).
  QRectF box() const { return box_; }
  // Length of the whole closed curve (polyline approximation).
  double totalLength() const { return total_; }
  // The closed outline.
  QPainterPath path() const;
  // The point `f` of the way along the curve by arc length; f wraps modulo 1,
  // 0 is the right tip. Constant speed: equal steps in f are equal distances.
  QPointF pointAtFraction(double f) const;
  // The piece of curve that ends at `headFraction` and extends `lengthFraction`
  // of the total length backwards (both fractions wrap; length is clamped to
  // [0, 1]). A single open path, continuous across the seam.
  QPainterPath segmentPath(double headFraction, double lengthFraction) const;

 private:
  QRectF box_;
  QList<QPointF> pts_;   // samples + 1 points; the last equals the first
  QList<double> cum_;    // cumulative arc length at each point
  double total_ = 0.0;
  int samples_ = 0;
};

inline constexpr int kDefaultSpinnerPeriodMs = 1400;       // one lap of the segment
inline constexpr double kSegmentLengthFraction = 0.16;     // segment length / curve length

// Position of the segment head (0..1 around the curve) `elapsedMs` after the
// animation started, for a lap time of `periodMs`. Wraps; a non-positive
// period gives 0.
double spinnerPhaseAt(qint64 elapsedMs, int periodMs);
// `phase` advanced by `deltaMs`, wrapped into [0, 1).
double advanceSpinnerPhase(double phase, qint64 deltaMs, int periodMs);

}  // namespace zreader
