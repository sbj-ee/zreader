// The page turn: tokens against the style spec, timing and easing, the curl geometry, what the painter draws
// (exact at both ends, text copied 1:1, no pure black or white), the overlay's animation, drag release and snap
// back. Pure widgets-library tests (offscreen); the reader integration is in tst_pageturn_reader.
#include "PageTurn.hpp"
#include "StyleTokens.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QtTest>

#include <cmath>

using namespace zreader;

namespace {

const char* kThemes[] = {"light", "sepia", "dark", "zterminal"};

// A page picture: a flat paper colour with a few dark text-like bars, so crispness and shading can be measured.
QPixmap pagePixmap(int w, int h, const QColor& paper, const QColor& ink) {
  QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
  img.fill(paper);
  QPainter p(&img);
  p.setPen(Qt::NoPen);
  p.setBrush(ink);
  for (int y = 40; y < h - 40; y += 14) {
    p.drawRect(40, y, w - 80, 3);
  }
  p.end();
  return QPixmap::fromImage(img);
}

double area(const QPolygonF& poly) {
  double a = 0;
  for (int i = 0; i < poly.size(); ++i) {
    const QPointF p = poly.at(i), q = poly.at((i + 1) % poly.size());
    a += p.x() * q.y() - q.x() * p.y();
  }
  return std::abs(a) / 2.0;
}

// Independent solution of cubic-bezier(x1,y1,x2,y2) for a given x, by bisection.
double cubicBezier(double x1, double y1, double x2, double y2, double x) {
  auto bez = [](double a, double b, double t) {
    const double u = 1 - t;
    return 3 * u * u * t * a + 3 * u * t * t * b + t * t * t;
  };
  double lo = 0, hi = 1;
  for (int i = 0; i < 60; ++i) {
    const double mid = (lo + hi) / 2;
    (bez(x1, x2, mid) < x ? lo : hi) = mid;
  }
  return bez(y1, y2, (lo + hi) / 2);
}

bool isPureBlackOrWhite(QRgb c) {
  const int r = qRed(c), g = qGreen(c), b = qBlue(c);
  return (r == 0 && g == 0 && b == 0) || (r == 255 && g == 255 && b == 255);
}

}  // namespace

class TstPageTurn : public QObject {
  Q_OBJECT

 private slots:
  // ---- tokens ----
  void tokensFollowTheSpec() {
    const PageTurnTokens& t = pageTurnTokens("light");
    QCOMPARE(t.durationMs, 450);
    QCOMPARE(t.reducedMotionMs, 150);
    QCOMPARE(t.snapBackMs, 200);
    QCOMPARE(t.commitThreshold, 0.35);
    QCOMPARE(t.curlRadiusFrac, 0.12);
    QCOMPARE(t.bandPx, 40);
    QCOMPARE(t.edgeShadowPx, 60);
    QCOMPARE(t.gutterPx, 30);
    QVERIFY(t.stackLines >= 3 && t.stackLines <= 4);
    QCOMPARE(t.bezierX1, 0.45);
    QCOMPARE(t.bezierY1, 0.05);
    QCOMPARE(t.bezierX2, 0.25);
    QCOMPARE(t.bezierY2, 1.0);
    QCOMPARE(t.front, QColor("#FBF8F0"));
    QCOMPARE(t.back, QColor("#E9DFC4"));
    QCOMPARE(t.hairline, QColor("#D8C79A"));
    QCOMPARE(t.stackLineA, QColor("#D8C79A"));
    QCOMPARE(t.stackLineB, QColor("#CBB88A"));
    QCOMPARE(t.crestHighlight, QColor(255, 255, 255, 140));  // .55
    QCOMPARE(t.gutterShadow, QColor(0, 0, 0, 46));           // .18
    QCOMPARE(t.edgeShadow, QColor(0, 0, 0, 71));             // .28
    QCOMPARE(t.curlShadow, QColor(60, 35, 15, 66));          // .26
    QCOMPARE(pageTurnTokens("sepia").back, QColor("#DECCA0"));
    QCOMPARE(pageTurnTokens("sepia").front, QColor("#F1E4C3"));
    QCOMPARE(pageTurnTokens("sepia").curlShadow, QColor(70, 40, 15, 77));  // .30
    const PageTurnTokens& d = pageTurnTokens("dark");
    QCOMPARE(d.front, QColor("#221C16"));
    QCOMPARE(d.back, QColor("#2C241C"));
    QCOMPARE(d.ghostOpacity, 0.10);
    QCOMPARE(d.crestHighlight, QColor(255, 240, 200, 46));  // .18
    QCOMPARE(d.edgeShadow, QColor(0, 0, 0, 140));           // .55
    const PageTurnTokens& z = pageTurnTokens("zterminal");
    QCOMPARE(z.front, QColor("#0D1117"));
    QCOMPARE(z.back, QColor("#101820"));
    QCOMPARE(z.ghostOpacity, 0.10);
    QCOMPARE(z.crestHighlight, QColor(0, 205, 0, 64));  // .25
    QCOMPARE(z.hairline, QColor(0, 205, 0, 89));         // .35
    QCOMPARE(z.edgeShadow, QColor(0, 0, 0, 140));
  }

  void tokensAreThereForEveryThemeAndNeverPureBlackOrWhite() {
    for (const char* id : kThemes) {
      const PageTurnTokens& t = pageTurnTokens(id);
      QCOMPARE(t.themeId, QString::fromLatin1(id));
      for (const QColor& c : {t.front, t.text, t.back, t.hairline, t.stackLineA, t.stackLineB}) {
        QVERIFY2(c.isValid(), id);
        if (c.alpha() == 255) {
          QVERIFY2(c != QColor(0, 0, 0) && c != QColor(255, 255, 255), id);
        }
      }
      QVERIFY2(t.stackLines >= 3 && t.stackLines <= 4, id);
    }
    QCOMPARE(&pageTurnTokens(QStringLiteral("nonsense")), &pageTurnTokens("light"));
  }

  // ---- timing, easing, plans ----
  void easingIsTheSpecBezier() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QEasingCurve c = pageTurnEasing(t);
    QCOMPARE(c.valueForProgress(0.0), 0.0);
    QVERIFY(qAbs(c.valueForProgress(1.0) - 1.0) < 1e-9);
    double prev = -1;
    for (int i = 0; i <= 100; ++i) {
      const double x = i / 100.0;
      const double v = c.valueForProgress(x);
      QVERIFY2(v >= prev - 1e-9, qPrintable(QString::number(x)));
      prev = v;
      const double want = cubicBezier(t.bezierX1, t.bezierY1, t.bezierX2, t.bezierY2, x);
      QVERIFY2(qAbs(v - want) < 0.01, qPrintable(QStringLiteral("x=%1 got %2 want %3").arg(x).arg(v).arg(want)));
    }
    // Ease-in-out: slow start, fast middle, long gentle finish.
    QVERIFY(c.valueForProgress(0.1) < 0.1);
    QVERIFY(c.valueForProgress(0.6) > 0.6);
    QVERIFY(c.valueForProgress(0.9) > 0.9);
  }

  void plansFollowStyleSpeedAndReducedMotion() {
    const PageTurnTokens& t = pageTurnTokens("light");
    TurnPlan p = planTurn(TurnStyle::Curl, TurnSpeed::Normal, false, t);
    QCOMPARE(p.style, TurnStyle::Curl);
    QCOMPARE(p.durationMs, 450);
    QVERIFY(!p.reduced);
    QCOMPARE(planTurn(TurnStyle::Curl, TurnSpeed::Slow, false, t).durationMs, 675);
    QCOMPARE(planTurn(TurnStyle::Curl, TurnSpeed::Fast, false, t).durationMs, 293);
    QCOMPARE(planTurn(TurnStyle::Slide, TurnSpeed::Normal, false, t).durationMs, 450);
    QCOMPARE(planTurn(TurnStyle::Fade, TurnSpeed::Normal, false, t).durationMs, 300);
    p = planTurn(TurnStyle::None, TurnSpeed::Slow, false, t);
    QCOMPARE(p.style, TurnStyle::None);
    QCOMPARE(p.durationMs, 0);
    // Reduced motion: always a 150 ms cross-fade, whatever the style and speed; None stays none.
    for (TurnStyle s : {TurnStyle::Curl, TurnStyle::Slide, TurnStyle::Fade}) {
      for (TurnSpeed sp : {TurnSpeed::Slow, TurnSpeed::Normal, TurnSpeed::Fast}) {
        p = planTurn(s, sp, true, t);
        QCOMPARE(p.style, TurnStyle::Fade);
        QCOMPARE(p.durationMs, 150);
        QVERIFY(p.reduced);
      }
    }
    QCOMPARE(planTurn(TurnStyle::None, TurnSpeed::Normal, true, t).style, TurnStyle::None);
  }

  void styleAndSpeedIdsRoundTrip() {
    for (TurnStyle s : {TurnStyle::Curl, TurnStyle::Slide, TurnStyle::Fade, TurnStyle::None}) {
      QCOMPARE(turnStyleFromId(turnStyleId(s)), s);
    }
    for (TurnSpeed s : {TurnSpeed::Slow, TurnSpeed::Normal, TurnSpeed::Fast}) {
      QCOMPARE(turnSpeedFromId(turnSpeedId(s)), s);
    }
    QCOMPARE(turnStyleFromId(QStringLiteral(" Slide ")), TurnStyle::Slide);
    QCOMPARE(turnStyleFromId(QStringLiteral("flip")), TurnStyle::Curl);  // unknown: the default
    QCOMPARE(turnSpeedFromId(QStringLiteral("warp")), TurnSpeed::Normal);
  }

  // ---- geometry ----
  void curlStartsAtTheLowerOuterCornerAndEndsOnTheGutter() {
    const QRectF page(100, 20, 600, 800);
    CurlGeometry g = curlGeometry(page, 0.0);
    QVERIFY(!g.folded);
    QCOMPARE(area(g.flat), page.width() * page.height());
    QVERIFY(g.revealed.isEmpty());

    // A small turn lifts a diagonal triangle across the lower outer corner.
    g = curlGeometry(page, 0.08);
    QVERIFY(g.folded);
    QVERIFY(g.revealed.containsPoint(page.bottomRight() - QPointF(0.5, 0.5), Qt::OddEvenFill));
    QVERIFY(!g.revealed.containsPoint(page.topLeft() + QPointF(1, 1), Qt::OddEvenFill));
    QVERIFY(!g.revealed.containsPoint(page.center(), Qt::OddEvenFill));
    QVERIFY2(qAbs(g.normal.x()) > 0.15 && qAbs(g.normal.y()) > 0.15, "the fold line is diagonal, not vertical or horizontal");
    QVERIFY(area(g.revealed) < 0.1 * page.width() * page.height());

    // Everything is accounted for, and the lifted part lies reflected over the flat side.
    for (double e : {0.05, 0.2, 0.4, 0.5, 0.7, 0.9, 0.99}) {
      g = curlGeometry(page, e);
      const double whole = page.width() * page.height();
      QVERIFY2(qAbs(area(g.flat) + area(g.revealed) - whole) < 1e-6 * whole, qPrintable(QString::number(e)));
      QVERIFY2(qAbs(area(g.flap) - area(g.revealed)) < 1e-6 * whole, qPrintable(QString::number(e)));
      // The fold line is the perpendicular bisector of corner0 and the held corner.
      const QPointF mid = (g.corner0 + g.corner) / 2.0;
      QVERIFY(qAbs(QPointF::dotProduct(mid - g.mid, g.normal)) < 1e-6);
      QVERIFY(!g.fold.isNull());
    }
    // The revealed share grows with the turn.
    double prev = -1;
    for (int i = 1; i < 20; ++i) {
      const double a = area(curlGeometry(page, i / 20.0).revealed);
      QVERIFY(a > prev);
      prev = a;
    }
    // At the end the whole page has gone and its back lies on the other side of the fold.
    g = curlGeometry(page, 1.0);
    QVERIFY(qAbs(area(g.revealed) - page.width() * page.height()) < 1.0);
    QVERIFY(g.flap.boundingRect().right() <= page.left() + 1.0);
  }

  // ---- painting ----
  void paintIsExactAtBothEnds() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QPixmap a = pagePixmap(500, 400, QColor("#FBF8F0"), QColor("#2B2118"));
    const QPixmap b = pagePixmap(500, 400, QColor("#F6EBCB"), QColor("#3A2410"));
    for (TurnStyle style : {TurnStyle::Curl, TurnStyle::Slide, TurnStyle::Fade}) {
      for (int dir : {+1, -1}) {
        for (bool spread : {false, true}) {
          QImage img(500, 400, QImage::Format_ARGB32_Premultiplied);
          img.fill(Qt::magenta);
          {
            QPainter p(&img);
            paintTurnFrame(p, QRectF(0, 0, 500, 400), a, b, 0.0, dir, style, spread, t);
          }
          QCOMPARE(img, a.toImage().convertToFormat(img.format()));
          {
            QPainter p(&img);
            paintTurnFrame(p, QRectF(0, 0, 500, 400), a, b, 1.0, dir, style, spread, t);
          }
          QCOMPARE(img, b.toImage().convertToFormat(img.format()));
        }
      }
    }
  }

  void curlKeepsTheFlatPageAndItsTextUntouched() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QPixmap a = pagePixmap(600, 420, t.front, t.text);
    const QPixmap b = pagePixmap(600, 420, QColor("#F6EBCB"), QColor("#3A2410"));
    QImage img(600, 420, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 600, 420), a, b, 0.25, +1, TurnStyle::Curl, false, t);
    }
    const QImage src = a.toImage().convertToFormat(img.format());
    // The left part is far from the fold, the stack lines and every shadow: byte for byte the original page, so
    // the text is as crisp (and as dark) as it was; nothing is scaled or blurred.
    int same = 0, total = 0;
    for (int y = 0; y < 420; ++y) {
      for (int x = 30; x < 200; ++x) {
        ++total;
        same += img.pixel(x, y) == src.pixel(x, y);
      }
    }
    QCOMPARE(same, total);
    // And the lifted corner really changed the picture on the right.
    QVERIFY(img.pixel(590, 410) != src.pixel(590, 410));
  }

  void curlFramesNeverUsePureBlackOrWhite() {
    for (const char* id : kThemes) {
      const PageTurnTokens& t = pageTurnTokens(id);
      const QPixmap a = pagePixmap(600, 420, t.front, t.text);
      const QPixmap b = pagePixmap(600, 420, t.front.lighter(104), t.text);
      for (double e : {0.12, 0.3, 0.5, 0.75, 0.93}) {
        for (bool spread : {false, true}) {
          QImage img(600, 420, QImage::Format_ARGB32_Premultiplied);
          img.fill(t.front);
          {
            QPainter p(&img);
            paintTurnFrame(p, QRectF(0, 0, 600, 420), a, b, e, +1, TurnStyle::Curl, spread, t);
          }
          int bad = 0;
          for (int y = 0; y < 420; ++y) {
            for (int x = 0; x < 600; ++x) {
              bad += isPureBlackOrWhite(img.pixel(x, y));
            }
          }
          QVERIFY2(bad == 0, qPrintable(QStringLiteral("%1 e=%2 spread=%3: %4 pure pixels").arg(id).arg(e).arg(spread).arg(bad)));
        }
      }
    }
  }

  void goingBackIsTheForwardTurnPlayedBackwards() {
    const PageTurnTokens& t = pageTurnTokens("sepia");
    const QPixmap a = pagePixmap(500, 400, t.front, t.text);
    const QPixmap b = pagePixmap(500, 400, QColor("#E8D9B0"), t.text);
    QImage fwd(500, 400, QImage::Format_ARGB32_Premultiplied), back = fwd;
    fwd.fill(Qt::black);
    back.fill(Qt::black);
    {
      QPainter p(&fwd);
      paintTurnFrame(p, QRectF(0, 0, 500, 400), b, a, 0.7, +1, TurnStyle::Curl, true, t);
    }
    {
      QPainter p(&back);
      // `a` is the page we start on, `b` the previous one: 30% into going back = 70% into turning b over a.
      paintTurnFrame(p, QRectF(0, 0, 500, 400), a, b, 0.3, -1, TurnStyle::Curl, true, t);
    }
    QCOMPARE(back, fwd);
  }

  void curlShadesTheBackOfThePage() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QPixmap a = pagePixmap(600, 420, t.front, t.text);
    const QPixmap b = pagePixmap(600, 420, t.front, t.front);
    QImage img(600, 420, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 600, 420), a, b, 0.5, +1, TurnStyle::Curl, false, t);
    }
    // At half way the lifted page lies over the left half; its back is the (darker) back tone, not the front.
    const QRgb flapPixel = img.pixel(300, 5);
    QVERIFY2(qGray(flapPixel) < qGray(t.front.rgb()), "the back of the page is darker than the front");
    // The crest at the fold is lit: lighter than the back tone beyond the band.
    const CurlGeometry g = curlGeometry(QRectF(0, 0, 600, 420), 0.5);
    const QPointF onFlapNearFold = g.mid - g.normal * 6.0;
    const QPointF onFlapFar = g.mid - g.normal * 150.0;
    if (QRectF(0, 0, 600, 420).contains(onFlapNearFold) && QRectF(0, 0, 600, 420).contains(onFlapFar)) {
      QVERIFY(qGray(img.pixel(onFlapNearFold.toPoint())) > qGray(img.pixel(onFlapFar.toPoint())));
    }
  }

  void gutterShadowOnlyInTwoPageMode() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QPixmap a = pagePixmap(800, 500, t.front, t.front);
    const QPixmap b = pagePixmap(800, 500, t.front, t.front);
    QImage spread(800, 500, QImage::Format_ARGB32_Premultiplied), single = spread;
    spread.fill(Qt::magenta);
    single.fill(Qt::magenta);
    {
      QPainter p(&spread);
      paintTurnFrame(p, QRectF(0, 0, 800, 500), a, b, 0.5, +1, TurnStyle::Curl, true, t);
    }
    {
      QPainter p(&single);
      paintTurnFrame(p, QRectF(0, 0, 800, 500), a, b, 0.5, +1, TurnStyle::Curl, false, t);
    }
    // Left of the gutter at half way: untouched page in single mode, darkened by the gutter shadow in two-page mode.
    QVERIFY(qGray(spread.pixel(395, 250)) < qGray(spread.pixel(340, 250)) - 4);
    QCOMPARE(qGray(spread.pixel(340, 250)), qGray(t.front.rgb()));
    QVERIFY(qAbs(qGray(single.pixel(395, 250)) - qGray(single.pixel(340, 250))) <= 1);
  }

  void fadeAndSlideFramesAreExact() {
    const PageTurnTokens& t = pageTurnTokens("light");
    const QColor ca("#FBF8F0"), cb("#E0D4B0");
    const QPixmap a = pagePixmap(400, 300, ca, ca);
    const QPixmap b = pagePixmap(400, 300, cb, cb);
    QImage img(400, 300, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 400, 300), a, b, 0.5, +1, TurnStyle::Fade, false, t);
    }
    const QRgb mid = img.pixel(200, 150);
    QVERIFY(qAbs(qRed(mid) - (ca.red() + cb.red()) / 2) <= 2);
    QVERIFY(qAbs(qGreen(mid) - (ca.green() + cb.green()) / 2) <= 2);
    QVERIFY(qAbs(qBlue(mid) - (ca.blue() + cb.blue()) / 2) <= 2);
    // Slide forward at 25%: the current page has moved a quarter of its width left, the next one follows it.
    const QPixmap c1 = pagePixmap(400, 300, QColor("#CC9966"), QColor("#CC9966"));
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 400, 300), a, c1, 0.25, +1, TurnStyle::Slide, false, t);
    }
    QCOMPARE(QColor(img.pixel(20, 150)), ca);    // still the old page on the left
    QCOMPARE(QColor(img.pixel(390, 150)), QColor("#CC9966"));  // the next page has come in on the right
    // Slide back at 25%: the old page moves right, the previous page comes in on the left.
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 400, 300), a, c1, 0.25, -1, TurnStyle::Slide, false, t);
    }
    QCOMPARE(QColor(img.pixel(380, 150)), ca);
    QCOMPARE(QColor(img.pixel(10, 150)), QColor("#CC9966"));
    // None draws only the old page until the end.
    img.fill(Qt::magenta);
    {
      QPainter p(&img);
      paintTurnFrame(p, QRectF(0, 0, 400, 300), a, c1, 0.5, +1, TurnStyle::None, false, t);
    }
    QCOMPARE(QColor(img.pixel(100, 100)), ca);
  }

  // ---- the overlay ----
  void overlayPlaysTheCurlInAboutFourFiftyMilliseconds() {
    QWidget host;
    host.resize(400, 300);
    PageTurnOverlay ov(&host);
    ov.setGeometry(0, 0, 400, 300);
    host.show();
    const QPixmap a = pagePixmap(400, 300, QColor("#FBF8F0"), QColor("#2B2118"));
    const QPixmap b = pagePixmap(400, 300, QColor("#F6EBCB"), QColor("#2B2118"));
    QSignalSpy settled(&ov, &PageTurnOverlay::settled);
    QVERIFY(!ov.isActive());
    ov.begin(a, +1, planTurn(TurnStyle::Curl, TurnSpeed::Normal, false, ov.tokens()), false, false);
    QVERIFY(ov.isVisible());
    QCOMPARE(ov.state(), PageTurnOverlay::State::Waiting);
    QVERIFY(!ov.testAttribute(Qt::WA_TransparentForMouseEvents) == false);
    QTest::qWait(60);
    QCOMPARE(ov.state(), PageTurnOverlay::State::Waiting);  // waits for the picture of the next page
    QCOMPARE(ov.progress(), 0.0);
    QElapsedTimer clock;
    clock.start();
    ov.setTarget(b);
    QCOMPARE(ov.state(), PageTurnOverlay::State::Playing);
    double last = -1;
    int samples = 0;
    while (settled.isEmpty() && clock.elapsed() < 2000) {
      QTest::qWait(10);
      QVERIFY(ov.progress() >= last - 1e-9);
      last = ov.progress();
      ++samples;
    }
    const qint64 took = clock.elapsed();
    QCOMPARE(settled.count(), 1);
    QVERIFY(settled.first().first().toBool());
    QVERIFY2(took >= 420 && took <= 650, qPrintable(QString::number(took)));
    QVERIFY(samples > 15);
    QVERIFY(!ov.isVisible());
    QVERIFY(!ov.isActive());
  }

  void overlayCrossFadesInOneFiftyUnderReducedMotion() {
    QWidget host;
    host.resize(300, 200);
    PageTurnOverlay ov(&host);
    ov.setGeometry(0, 0, 300, 200);
    host.show();
    const QPixmap a = pagePixmap(300, 200, QColor("#FBF8F0"), QColor("#2B2118"));
    QSignalSpy settled(&ov, &PageTurnOverlay::settled);
    const TurnPlan plan = planTurn(TurnStyle::Curl, TurnSpeed::Slow, true, ov.tokens());
    QElapsedTimer clock;
    clock.start();
    ov.begin(a, +1, plan, false, false);
    ov.setTarget(a);
    QVERIFY(settled.wait(1500));
    const qint64 took = clock.elapsed();
    QVERIFY2(took >= 130 && took <= 300, qPrintable(QString::number(took)));
  }

  void dragReleasedPastThirtyFivePercentCompletes_data() {
    QTest::addColumn<double>("progress");
    QTest::addColumn<bool>("committed");
    QTest::newRow("0.10") << 0.10 << false;
    QTest::newRow("0.34") << 0.34 << false;
    QTest::newRow("0.36") << 0.36 << true;
    QTest::newRow("0.60") << 0.60 << true;
  }
  void dragReleasedPastThirtyFivePercentCompletes() {
    QFETCH(double, progress);
    QFETCH(bool, committed);
    QWidget host;
    host.resize(400, 300);
    PageTurnOverlay ov(&host);
    ov.setGeometry(0, 0, 400, 300);
    host.show();
    const QPixmap a = pagePixmap(400, 300, QColor("#FBF8F0"), QColor("#2B2118"));
    const QPixmap b = pagePixmap(400, 300, QColor("#F6EBCB"), QColor("#2B2118"));
    QSignalSpy settled(&ov, &PageTurnOverlay::settled);
    ov.begin(a, +1, planTurn(TurnStyle::Curl, TurnSpeed::Normal, false, ov.tokens()), false, true);
    ov.setTarget(b);
    QCOMPARE(ov.state(), PageTurnOverlay::State::Dragging);
    ov.setDragProgress(progress);
    QCOMPARE(ov.progress(), progress);
    QCOMPARE(ov.willCommit(), committed);
    QElapsedTimer clock;
    clock.start();
    ov.release();
    QVERIFY(settled.wait(1500));
    const qint64 took = clock.elapsed();
    QCOMPARE(settled.first().first().toBool(), committed);
    if (committed) {
      QVERIFY(!ov.isActive());
      QVERIFY(!ov.isVisible());
    } else {
      // Snapped back in 200 ms (a little slack for the event loop); the picture stays up until dismissed.
      QVERIFY2(took >= 170 && took <= 420, qPrintable(QString::number(took)));
      QCOMPARE(ov.progress(), 0.0);
      QVERIFY(ov.isVisible());
      ov.dismiss();
      QVERIFY(!ov.isVisible());
      QVERIFY(!ov.isActive());
    }
  }

  void releaseBeforeTheNextPictureArrivesSettlesWhenItDoes() {
    QWidget host;
    host.resize(400, 300);
    PageTurnOverlay ov(&host);
    ov.setGeometry(0, 0, 400, 300);
    host.show();
    const QPixmap a = pagePixmap(400, 300, QColor("#FBF8F0"), QColor("#2B2118"));
    QSignalSpy settled(&ov, &PageTurnOverlay::settled);
    ov.begin(a, -1, planTurn(TurnStyle::Curl, TurnSpeed::Normal, false, ov.tokens()), true, true);
    ov.setDragProgress(0.5);
    ov.release();
    QCOMPARE(ov.state(), PageTurnOverlay::State::Waiting);
    QVERIFY(settled.isEmpty());
    ov.setTarget(a);
    QVERIFY(settled.wait(1500));
    QVERIFY(settled.first().first().toBool());
  }

  void abortStopsAtOnceWithoutASignal() {
    QWidget host;
    host.resize(300, 200);
    PageTurnOverlay ov(&host);
    ov.setGeometry(0, 0, 300, 200);
    host.show();
    const QPixmap a = pagePixmap(300, 200, QColor("#FBF8F0"), QColor("#2B2118"));
    QSignalSpy settled(&ov, &PageTurnOverlay::settled);
    ov.begin(a, +1, planTurn(TurnStyle::Curl, TurnSpeed::Normal, false, ov.tokens()), false, false);
    ov.setTarget(a);
    QTest::qWait(100);
    QVERIFY(ov.isActive());
    ov.abort();
    QVERIFY(!ov.isActive());
    QVERIFY(!ov.isVisible());
    QTest::qWait(600);
    QVERIFY(settled.isEmpty());
  }

  void overlayRendersEveryStyleInEveryTheme() {
    for (const char* id : kThemes) {
      QWidget host;
      host.resize(480, 320);
      PageTurnOverlay ov(&host);
      ov.setGeometry(0, 0, 480, 320);
      ov.setThemeId(QString::fromLatin1(id));
      host.show();
      const PageTurnTokens& t = ov.tokens();
      QCOMPARE(t.themeId, QString::fromLatin1(id));
      const QPixmap a = pagePixmap(480, 320, t.front, t.text);
      const QPixmap b = pagePixmap(480, 320, t.front.lighter(115), t.text);
      for (TurnStyle s : {TurnStyle::Curl, TurnStyle::Slide, TurnStyle::Fade}) {
        ov.showFrame(a, b, 0.4, +1, s, false);
        const QImage frame = ov.grab().toImage();
        QCOMPARE(frame.size(), QSize(480, 320));
        QVERIFY2(frame != a.toImage().convertToFormat(frame.format()), id);
      }
      ov.abort();
    }
  }
};

QTEST_MAIN(TstPageTurn)
#include "tst_pageturn.moc"
