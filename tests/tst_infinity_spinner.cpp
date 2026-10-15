#include "InfinityGeometry.hpp"
#include "InfinitySpinner.hpp"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QtTest>

#include <cmath>

using namespace zreader;

namespace {

// A pixel counts as "green segment" when it is clearly green and not grey/white.
bool isGreen(QRgb px) {
  return qGreen(px) > 150 && qRed(px) < 140 && qBlue(px) < 140 && qGreen(px) - qRed(px) > 60;
}

struct GreenStats {
  int count = 0;
  QPointF centroid;
  bool hasCore = false;  // a pixel within a small tolerance of zterminal green
};

GreenStats greenStats(const QImage& img) {
  GreenStats s;
  double sx = 0, sy = 0;
  const QColor g = zterminalGreen();
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const QRgb px = img.pixel(x, y);
      if (isGreen(px)) {
        ++s.count;
        sx += x;
        sy += y;
        if (std::abs(qRed(px) - g.red()) < 14 && std::abs(qGreen(px) - g.green()) < 14 &&
            std::abs(qBlue(px) - g.blue()) < 14) {
          s.hasCore = true;
        }
      }
    }
  }
  if (s.count) {
    s.centroid = QPointF(sx / s.count, sy / s.count);
  }
  return s;
}

double dist(const QPointF& a, const QPointF& b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

void setBackground(QWidget* w, const QColor& c) {
  QPalette pal = w->palette();
  pal.setColor(QPalette::Window, c);
  w->setPalette(pal);
  w->setAutoFillBackground(true);
}

QImage frame(InfinitySpinner& sp, double phase) {
  sp.setPhase(phase);
  return sp.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

}  // namespace

class TstInfinitySpinner : public QObject {
  Q_OBJECT
 private slots:
  // ---- colours ----
  void zterminalGreenIsTheAnsiGreenOfItsDefaultScheme() {
    QCOMPARE(zterminalGreen().name(), QStringLiteral("#00cd00"));  // qRgb(0, 205, 0) in core/ColorScheme.cpp
  }
  void outlineColoursAreMutedAndDifferPerTheme() {
    const QColor l = spinnerOutlineColor(SpinnerTheme::Light);
    const QColor s = spinnerOutlineColor(SpinnerTheme::Sepia);
    const QColor d = spinnerOutlineColor(SpinnerTheme::Dark);
    QVERIFY(l != s && s != d && l != d);
    for (const QColor& c : {l, s, d}) {
      QVERIFY(c.saturationF() < 0.45);  // muted, never competing with the green
      QVERIFY(c.hue() != zterminalGreen().hue() || c.saturationF() < 0.2);
    }
  }

  // ---- widget basics ----
  void sizeHintAndScale() {
    InfinitySpinner sp;
    QCOMPARE(sp.sizeHint(), QSize(48, 24));
    QCOMPARE(sp.scale(), 1.0);
    sp.setScale(2.0);
    QCOMPARE(sp.sizeHint(), QSize(96, 48));
    sp.setScale(0.5);
    QCOMPARE(sp.sizeHint(), QSize(24, 12));
    sp.setScale(1000);  // clamped
    QVERIFY(sp.sizeHint().width() <= 48 * 32);
    sp.setScale(1.0);
    QVERIFY(sp.minimumSizeHint().width() <= sp.sizeHint().width());
    QVERIFY(sp.minimumSizeHint().height() <= sp.sizeHint().height());
    QVERIFY(sp.minimumSizeHint().isValid());
  }

  void startStopState() {
    InfinitySpinner sp;
    QVERIFY(!sp.isSpinning());
    QVERIFY(!sp.isAnimating());
    sp.start();
    QVERIFY(sp.isSpinning());
    QVERIFY(!sp.isAnimating());  // not visible yet: no ticking
    sp.show();
    QVERIFY(sp.isAnimating());
    sp.stop();
    QVERIFY(!sp.isSpinning());
    QVERIFY(!sp.isAnimating());
    sp.start();  // can be restarted
    QVERIFY(sp.isAnimating());
  }

  void periodIsClampedAndApplied() {
    InfinitySpinner sp;
    QCOMPARE(sp.periodMs(), kDefaultSpinnerPeriodMs);
    sp.setPeriodMs(5);
    QCOMPARE(sp.periodMs(), 200);
    sp.setPeriodMs(1'000'000);
    QCOMPARE(sp.periodMs(), 20000);
    sp.setPeriodMs(800);
    QCOMPARE(sp.periodMs(), 800);
  }

  void themeAndOutlineOverride() {
    InfinitySpinner sp;
    QCOMPARE(sp.outlineColor(), spinnerOutlineColor(SpinnerTheme::Light));
    sp.setTheme(SpinnerTheme::Dark);
    QCOMPARE(sp.theme(), SpinnerTheme::Dark);
    QCOMPARE(sp.outlineColor(), spinnerOutlineColor(SpinnerTheme::Dark));
    sp.setOutlineColor(QColor(Qt::red));
    QCOMPARE(sp.outlineColor(), QColor(Qt::red));
  }

  void setPhaseWraps() {
    InfinitySpinner sp;
    sp.setPhase(1.25);
    QVERIFY(std::abs(sp.phase() - 0.25) < 1e-12);
    sp.setPhase(-0.25);
    QVERIFY(std::abs(sp.phase() - 0.75) < 1e-12);
  }

  // ---- animation over real time ----
  void phaseAdvancesWhileSpinningAndFreezesWhenStopped() {
    InfinitySpinner sp;
    sp.setPeriodMs(600);
    sp.show();
    sp.start();
    const double p0 = sp.phase();
    QTest::qWait(150);
    const double p1 = sp.phase();
    QVERIFY2(std::abs(p1 - p0) > 0.05, qPrintable(QStringLiteral("%1 -> %2").arg(p0).arg(p1)));
    sp.stop();
    const double frozen = sp.phase();
    QTest::qWait(120);
    QCOMPARE(sp.phase(), frozen);
  }

  void pausesWhileHiddenAndResumes() {
    InfinitySpinner sp;
    sp.setPeriodMs(600);
    sp.show();
    sp.start();
    QTest::qWait(60);
    sp.hide();
    QVERIFY(sp.isSpinning());     // still "busy", but not ticking
    QVERIFY(!sp.isAnimating());
    const double paused = sp.phase();
    QTest::qWait(150);
    QCOMPARE(sp.phase(), paused);  // no ticks while hidden
    sp.show();
    QVERIFY(sp.isAnimating());
    QTest::qWait(150);
    QVERIFY(std::abs(sp.phase() - paused) > 0.05);  // resumed (and carried on from where it paused)
  }

  void startedWhileHiddenBeginsOnShow() {
    InfinitySpinner sp;
    sp.start();
    QTest::qWait(60);
    QCOMPARE(sp.phase(), 0.0);  // nothing ticked while hidden
    sp.show();
    QVERIFY(sp.isAnimating());
  }

  // ---- offscreen rendering ----
  void stoppedSpinnerPaintsOnlyTheOutline() {
    InfinitySpinner sp;
    sp.setScale(3.0);
    sp.resize(sp.sizeHint());
    setBackground(&sp, Qt::white);
    const QImage img = frame(sp, 0.3);
    QCOMPARE(greenStats(img).count, 0);
    // ...but the faint outline is there: some non-white pixels.
    int nonWhite = 0;
    for (int y = 0; y < img.height(); ++y)
      for (int x = 0; x < img.width(); ++x)
        if (img.pixel(x, y) != qRgb(255, 255, 255)) ++nonWhite;
    QVERIFY(nonWhite > 100);
  }

  void greenSegmentMovesBetweenFrames() {
    InfinitySpinner sp;
    sp.setScale(3.0);
    sp.resize(sp.sizeHint());
    setBackground(&sp, Qt::white);
    sp.start();  // the segment is painted while spinning
    QList<GreenStats> stats;
    for (double phase : {0.0, 0.25, 0.5, 0.75}) {
      stats << greenStats(frame(sp, phase));
    }
    sp.stop();
    for (const GreenStats& s : std::as_const(stats)) {
      QVERIFY2(s.count > 40, qPrintable(QString::number(s.count)));
      QVERIFY(s.hasCore);  // the bright core is zterminal's green
      QVERIFY(s.count < 1500);  // a small segment, not the whole outline
    }
    for (int i = 0; i < stats.size(); ++i) {
      for (int j = i + 1; j < stats.size(); ++j) {
        QVERIFY2(dist(stats[i].centroid, stats[j].centroid) > 8.0,
                 qPrintable(QStringLiteral("frames %1/%2 centroid distance %3")
                                .arg(i).arg(j).arg(dist(stats[i].centroid, stats[j].centroid))));
      }
    }
  }

  void headIsAtTheExpectedPlaceOnTheCurve() {
    InfinitySpinner sp;
    sp.setScale(4.0);  // 192 x 96
    sp.resize(sp.sizeHint());
    setBackground(&sp, Qt::white);
    sp.start();
    // phase 0: the head is at the right tip, the tail lies behind it (lower right lobe's
    // upper side): so the green centroid is on the right half of the widget.
    const GreenStats right = greenStats(frame(sp, 0.0));
    // phase 0.5: head at the left tip, so the centroid is on the left half.
    const GreenStats left = greenStats(frame(sp, 0.5));
    sp.stop();
    QVERIFY(right.centroid.x() > sp.width() * 0.6);
    QVERIFY(left.centroid.x() < sp.width() * 0.4);
  }

  void consecutiveTicksMoveALittle() {
    InfinitySpinner sp;
    sp.setScale(3.0);
    sp.resize(sp.sizeHint());
    setBackground(&sp, Qt::white);
    sp.start();
    const GreenStats a = greenStats(frame(sp, 0.30));
    const GreenStats b = greenStats(frame(sp, 0.30 + 16.0 / 1400.0));  // one 60 fps tick later
    sp.stop();
    const double d = dist(a.centroid, b.centroid);
    QVERIFY2(d > 0.3 && d < 6.0, qPrintable(QString::number(d)));
  }

  void realTimeFramesDiffer() {
    InfinitySpinner sp;
    sp.setScale(3.0);
    sp.setPeriodMs(700);
    setBackground(&sp, Qt::white);
    sp.resize(sp.sizeHint());
    sp.show();
    sp.start();
    const GreenStats a = greenStats(sp.grab().toImage().convertToFormat(QImage::Format_ARGB32));
    QTest::qWait(200);
    const GreenStats b = greenStats(sp.grab().toImage().convertToFormat(QImage::Format_ARGB32));
    sp.stop();
    QVERIFY(a.count > 0 && b.count > 0);
    QVERIFY(dist(a.centroid, b.centroid) > 5.0);
  }

  void segmentStaysGreenOnEveryTheme() {
    struct Case {
      SpinnerTheme theme;
      QColor bg;
    };
    const QList<Case> cases = {{SpinnerTheme::Light, QColor("#ffffff")},
                               {SpinnerTheme::Sepia, QColor("#f4ecd8")},
                               {SpinnerTheme::Dark, QColor("#1e1e1e")}};
    for (const Case& c : cases) {
      InfinitySpinner sp;
      sp.setScale(3.0);
      sp.resize(sp.sizeHint());
      setBackground(&sp, c.bg);
      sp.setTheme(c.theme);
      sp.start();
      const GreenStats s = greenStats(frame(sp, 0.4));
      sp.stop();
      QVERIFY2(s.count > 40, qPrintable(QStringLiteral("theme %1: %2 green px").arg(int(c.theme)).arg(s.count)));
      QVERIFY2(s.hasCore, qPrintable(QStringLiteral("theme %1: no core pixel in zterminal green").arg(int(c.theme))));
    }
  }

  void outlineTakesTheThemeColour() {
    // Outline-only render on a dark background: the outline's brightest pixels are
    // near the muted dark-theme colour (blended at its alpha), not green and not white.
    InfinitySpinner sp;
    sp.setScale(4.0);
    sp.resize(sp.sizeHint());
    setBackground(&sp, QColor("#1e1e1e"));
    sp.setTheme(SpinnerTheme::Dark);
    const QImage img = frame(sp, 0.0);
    int maxGrey = 0;
    for (int y = 0; y < img.height(); ++y)
      for (int x = 0; x < img.width(); ++x) {
        const QRgb px = img.pixel(x, y);
        QVERIFY(!isGreen(px));
        maxGrey = std::max(maxGrey, qGray(px));
      }
    QVERIFY(maxGrey > 0x1e + 15);                      // visible against the background
    QVERIFY(maxGrey < qGray(spinnerOutlineColor(SpinnerTheme::Dark).rgb()) + 2);  // faint: never brighter than the colour
  }

  void paintSpinnerIsUsableOnAnyDevice() {
    QImage img(192, 96, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    InfinitySpinner::paintSpinner(&p, QRectF(0, 0, 192, 96), 0.7, spinnerOutlineColor(SpinnerTheme::Light), true);
    p.end();
    QVERIFY(greenStats(img).count > 40);
    // Degenerate rectangles must not crash.
    QPainter q(&img);
    InfinitySpinner::paintSpinner(&q, QRectF(0, 0, 3, 3), 0.1, Qt::gray, true);
    InfinitySpinner::paintSpinner(&q, QRectF(), 0.1, Qt::gray, true);
  }

  void scalesWithTheWidgetSize() {
    // The same phase at two sizes puts the segment at the same relative place.
    InfinitySpinner small, big;
    small.setScale(2.0);
    big.setScale(5.0);
    small.resize(small.sizeHint());
    big.resize(big.sizeHint());
    setBackground(&small, Qt::white);
    setBackground(&big, Qt::white);
    small.start();
    big.start();
    const GreenStats a = greenStats(frame(small, 0.6));
    const GreenStats b = greenStats(frame(big, 0.6));
    small.stop();
    big.stop();
    QVERIFY(std::abs(a.centroid.x() / small.width() - b.centroid.x() / big.width()) < 0.03);
    QVERIFY(std::abs(a.centroid.y() / small.height() - b.centroid.y() / big.height()) < 0.05);
  }
};

QTEST_MAIN(TstInfinitySpinner)
#include "tst_infinity_spinner.moc"
