#include "InfinityGeometry.hpp"

#include <QtTest>

#include <cmath>

using namespace zreader;

namespace {
double dist(const QPointF& a, const QPointF& b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
bool near(const QPointF& a, const QPointF& b, double eps = 1e-9) { return dist(a, b) < eps; }
}  // namespace

class TstInfinityGeometry : public QObject {
  Q_OBJECT
 private slots:
  // ---- the curve itself ----
  void unitCurveKeyPoints() {
    QVERIFY(near(InfinityGeometry::unitPoint(0), QPointF(1.0, 0.0)));            // right tip
    QVERIFY(near(InfinityGeometry::unitPoint(kPi), QPointF(-1.0, 0.0)));         // left tip
    QVERIFY(near(InfinityGeometry::unitPoint(kPi / 2), QPointF(0.0, 0.0)));      // crossing
    QVERIFY(near(InfinityGeometry::unitPoint(3 * kPi / 2), QPointF(0.0, 0.0)));  // crossing again
    QVERIFY(near(InfinityGeometry::unitPoint(2 * kPi), InfinityGeometry::unitPoint(0), 1e-12));
  }

  void unitCurveFillsTheTwoToOneBox() {
    double minX = 9, maxX = -9, minY = 9, maxY = -9;
    for (int i = 0; i < 100000; ++i) {
      const QPointF p = InfinityGeometry::unitPoint(2 * kPi * i / 100000);
      minX = std::min(minX, p.x());
      maxX = std::max(maxX, p.x());
      minY = std::min(minY, p.y());
      maxY = std::max(maxY, p.y());
    }
    QVERIFY(std::abs(minX + 1.0) < 1e-6 && std::abs(maxX - 1.0) < 1e-6);
    QVERIFY(std::abs(minY + 0.5) < 1e-6 && std::abs(maxY - 0.5) < 1e-6);
  }

  void unitCurveIsMirrorSymmetricAndPointSymmetric() {
    for (double t = 0.1; t < 6.2; t += 0.37) {
      const QPointF p = InfinityGeometry::unitPoint(t);
      const QPointF q = InfinityGeometry::unitPoint(t + kPi);  // mirrored about the y axis
      QVERIFY(near(q, QPointF(-p.x(), p.y())));
      const QPointF r = InfinityGeometry::unitPoint(kPi - t);  // rotated 180 degrees about the centre
      QVERIFY(near(r, QPointF(-p.x(), -p.y())));
    }
  }

  void unitCurveSatisfiesLemniscateEquation() {
    // (x^2 + y^2)^2 = x^2 - y^2 for the unstretched curve (y_unscaled = y * 0.35355 / 0.5).
    const double k = 0.35355339059327373 / 0.5;
    for (double t = 0.05; t < 6.28; t += 0.11) {
      const QPointF p = InfinityGeometry::unitPoint(t);
      const double x = p.x(), y = p.y() * k;
      QVERIFY(std::abs(std::pow(x * x + y * y, 2) - (x * x - y * y)) < 1e-9);
    }
  }

  // ---- fitting into a rectangle ----
  void fitsLargestCentredTwoToOneBox() {
    const InfinityGeometry wide(QRectF(0, 0, 100, 20));  // height-limited: box 40x20, centred
    QCOMPARE(wide.box(), QRectF(30, 0, 40, 20));
    const InfinityGeometry tall(QRectF(10, 10, 30, 100));  // width-limited: box 30x15, centred
    QCOMPARE(tall.box(), QRectF(10, 52.5, 30, 15));
    const InfinityGeometry exact(QRectF(5, 5, 48, 24));
    QCOMPARE(exact.box(), QRectF(5, 5, 48, 24));
  }

  void pathStaysInsideTheBoxAndTouchesIt() {
    const QRectF r(5, 7, 48, 24);
    const InfinityGeometry g(r);
    const QRectF bb = g.path().boundingRect();
    QVERIFY(bb.left() >= r.left() - 1e-6 && bb.right() <= r.right() + 1e-6);
    QVERIFY(bb.top() >= r.top() - 1e-6 && bb.bottom() <= r.bottom() + 1e-6);
    QVERIFY(std::abs(bb.width() - 48.0) < 0.01);
    QVERIFY(std::abs(bb.height() - 24.0) < 0.05);
    QVERIFY(near(bb.center(), r.center(), 0.01));
  }

  void degenerateRectDoesNotCrash() {
    const InfinityGeometry g(QRectF(0, 0, 0, 0));
    QCOMPARE(g.totalLength(), 0.0);
    (void)g.path();
    (void)g.pointAtFraction(0.5);
    (void)g.segmentPath(0.3, 0.2);
  }

  void totalLengthMatchesFineIntegration() {
    const QRectF r(0, 0, 96, 48);
    const InfinityGeometry g(r);
    double len = 0;
    QPointF prev(0, 0);
    for (int i = 0; i <= 200000; ++i) {
      const QPointF u = InfinityGeometry::unitPoint(2 * kPi * i / 200000);
      const QPointF p(48 + u.x() * 48, 24 + u.y() * 48);
      if (i) len += dist(prev, p);
      prev = p;
    }
    QVERIFY2(std::abs(g.totalLength() - len) / len < 0.005, qPrintable(QString::number(g.totalLength())));
    // Scales linearly with size.
    const InfinityGeometry g2(QRectF(0, 0, 48, 24));
    QVERIFY(std::abs(g.totalLength() / g2.totalLength() - 2.0) < 1e-9);
  }

  // ---- arc-length parametrisation ----
  void startAndWrap() {
    const InfinityGeometry g(QRectF(0, 0, 48, 24));
    const QPointF rightTip(48, 12);
    QVERIFY(near(g.pointAtFraction(0), rightTip, 1e-6));
    QVERIFY(near(g.pointAtFraction(1.0), rightTip, 1e-6));
    QVERIFY(near(g.pointAtFraction(2.5), g.pointAtFraction(0.5), 1e-6));
    QVERIFY(near(g.pointAtFraction(-0.25), g.pointAtFraction(0.75), 1e-6));
    QVERIFY(near(g.pointAtFraction(0.5), QPointF(0, 12), 1e-3));  // left tip is half way round
    QVERIFY(near(g.pointAtFraction(0.25), QPointF(24, 12), 0.3));  // first pass through the crossing
  }

  void speedIsConstantAlongTheCurve() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    const int n = 200;
    const double expected = g.totalLength() / n;
    for (int i = 0; i < n; ++i) {
      const double d = dist(g.pointAtFraction(double(i) / n), g.pointAtFraction(double(i + 1) / n));
      // chords are never longer than the arc and, at this density, within a few percent of it
      QVERIFY2(d <= expected * 1.0001 && d > expected * 0.9, qPrintable(QString::number(d / expected)));
    }
  }

  void pointsLieOnThePath() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    const QPainterPath p = g.path();
    for (int i = 0; i < 50; ++i) {
      const QPointF q = g.pointAtFraction(i / 50.0);
      // distance to the polyline: check against the exact curve instead
      double best = 1e9;
      for (int k = 0; k < 4000; ++k) {
        const QPointF u = InfinityGeometry::unitPoint(2 * kPi * k / 4000);
        best = std::min(best, dist(q, QPointF(48 + u.x() * 48, 24 + u.y() * 48)));
      }
      QVERIFY(best < 0.1);
    }
    QVERIFY(!p.isEmpty());
  }

  // ---- the moving segment ----
  void segmentHasTheRequestedLength() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    for (double head : {0.0, 0.2, 0.5, 0.93}) {
      for (double len : {0.05, kSegmentLengthFraction, 0.5}) {
        const QPainterPath s = g.segmentPath(head, len);
        QVERIFY2(std::abs(s.length() - len * g.totalLength()) / (len * g.totalLength()) < 0.02,
                 qPrintable(QStringLiteral("head=%1 len=%2 got=%3").arg(head).arg(len).arg(s.length())));
      }
    }
  }

  void segmentEndsAtTheHeadAndStartsBehindIt() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    const QPainterPath s = g.segmentPath(0.3, 0.16);
    QVERIFY(near(s.pointAtPercent(1.0), g.pointAtFraction(0.3), 1e-6));
    QVERIFY(near(s.pointAtPercent(0.0), g.pointAtFraction(0.3 - 0.16), 1e-6));
    QVERIFY(s.elementCount() > 10);
  }

  void segmentIsContinuousAcrossTheSeam() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    const QPainterPath s = g.segmentPath(0.05, 0.2);  // spans fraction 0.85 .. 1.05
    QVERIFY(near(s.pointAtPercent(1.0), g.pointAtFraction(0.05), 1e-6));
    QVERIFY(near(s.pointAtPercent(0.0), g.pointAtFraction(0.85), 1e-6));
    const double step = 0.2 * g.totalLength() / (s.elementCount() - 1);
    for (int i = 1; i < s.elementCount(); ++i) {
      QVERIFY2(dist(s.elementAt(i), s.elementAt(i - 1)) < step * 1.5, "gap in the segment path");
    }
  }

  void segmentLengthIsClampedAndHeadWraps() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    QVERIFY(std::abs(g.segmentPath(0.4, 7.0).length() - g.totalLength()) / g.totalLength() < 0.02);
    QVERIFY(g.segmentPath(0.4, -1.0).length() < 1e-6);
    QVERIFY(near(g.segmentPath(1.4, 0.1).pointAtPercent(1.0), g.segmentPath(0.4, 0.1).pointAtPercent(1.0), 1e-6));
  }

  // ---- animation math ----
  void phaseAtElapsedTime() {
    QCOMPARE(spinnerPhaseAt(0, 1400), 0.0);
    QCOMPARE(spinnerPhaseAt(700, 1400), 0.5);
    QCOMPARE(spinnerPhaseAt(350, 1400), 0.25);
    QCOMPARE(spinnerPhaseAt(1400, 1400), 0.0);  // wraps at one lap
    QVERIFY(std::abs(spinnerPhaseAt(1400 * 3 + 350, 1400) - 0.25) < 1e-12);
    QVERIFY(std::abs(spinnerPhaseAt(-350, 1400) - 0.75) < 1e-12);
    QCOMPARE(spinnerPhaseAt(500, 0), 0.0);
    QCOMPARE(spinnerPhaseAt(500, -5), 0.0);
    QCOMPARE(kDefaultSpinnerPeriodMs, 1400);
  }

  void phaseIsMonotonicWithinALapAndAlwaysInRange() {
    double prev = -1;
    for (int ms = 0; ms < 1400; ms += 7) {
      const double p = spinnerPhaseAt(ms, 1400);
      QVERIFY(p >= 0.0 && p < 1.0);
      QVERIFY(p > prev);
      prev = p;
    }
  }

  void advancingThePhase() {
    QVERIFY(std::abs(advanceSpinnerPhase(0.9, 140, 1400) - 0.0) < 1e-12);       // 0.9 + 0.1 wraps to 0
    QVERIFY(std::abs(advanceSpinnerPhase(0.25, 350, 1400) - 0.5) < 1e-12);
    QVERIFY(std::abs(advanceSpinnerPhase(0.25, 1400 * 5 + 350, 1400) - 0.5) < 1e-9);
    QVERIFY(std::abs(advanceSpinnerPhase(0.1, -280, 1400) - 0.9) < 1e-12);       // backwards wraps too
    QCOMPARE(advanceSpinnerPhase(1.25, 0, 0), 0.25);
    // 88 ticks of 16 ms (about 60 fps) is one lap plus 8 ms: back at the start, within a tick.
    double p = 0;
    for (int i = 0; i < 88; ++i) p = advanceSpinnerPhase(p, 16, 1400);
    QVERIFY(p < 0.02 || p > 0.98);
  }

  void headMovesAtConstantSpeedOverTime() {
    const InfinityGeometry g(QRectF(0, 0, 96, 48));
    QPointF prev = g.pointAtFraction(spinnerPhaseAt(0, 1400));
    const double expected = g.totalLength() / 1400.0 * 16;  // px per 16 ms
    for (int ms = 16; ms < 1400; ms += 16) {
      const QPointF cur = g.pointAtFraction(spinnerPhaseAt(ms, 1400));
      QVERIFY(dist(prev, cur) <= expected * 1.001);
      QVERIFY(dist(prev, cur) > expected * 0.85);
      prev = cur;
    }
  }
};

QTEST_GUILESS_MAIN(TstInfinityGeometry)
#include "tst_infinity_geometry.moc"
