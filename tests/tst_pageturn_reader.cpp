// The page turn inside the reader view (loads real chapters into QtWebEngine; run under xvfb): every trigger
// (keys, wheel, margin clicks, margin drags, the mouse's back/forward buttons), the overlay playing while the page
// underneath has already turned, reduced motion, the styles, chapter edges, themes, and the settings.
#include "AppearanceDialog.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "Library.hpp"
#include "PageTurn.hpp"
#include "ReaderSettings.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWebEngineView>
#include <QWheelEvent>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

class TstPageTurnReader : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  std::unique_ptr<ReaderWidget> reader_;
  qint64 longId_ = -1;

  Library::Options options() const {
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("data/library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("data/books"));
    return o;
  }
  QVariant eval(const QString& js, int timeoutMs = 10000) {
    QVariant result;
    bool done = false;
    reader_->evaluate(js, [&](const QVariant& v) {
      result = v;
      done = true;
    });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < timeoutMs) {
      QTest::qWait(10);
    }
    return result;
  }
  QJsonObject pageState() {
    return QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(window.__zr.state())")).toString().toUtf8()).object();
  }
  int page() { return pageState().value(QStringLiteral("page")).toInt(); }
  void openAndWait(qint64 id) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->openBook(id);
    QVERIFY(loaded.wait(30000));
    QTest::qWait(700);
  }
  void gotoAndWait(int spineIndex) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->jumpTo(reader_->book()->spine().at(spineIndex).href, 0);
    if (spineIndex != reader_->spineIndex() || loaded.isEmpty()) {
      loaded.wait(20000);
    }
    QTest::qWait(900);
  }
  void configure(const QString& style, int columns = 1, bool reduce = false, const QString& speed = QStringLiteral("normal"),
                 const QString& theme = QStringLiteral("light")) {
    ReaderSettings s = reader_->settings();
    s.paged = true;
    s.columns = columns;
    s.turnStyle = style;
    s.turnSpeed = speed;
    s.reduceMotion = reduce;
    s.themeId = theme;
    reader_->setSettings(s);
    QTest::qWait(700);
  }
  bool waitIdle(int ms = 3000) {
    QElapsedTimer t;
    t.start();
    while (reader_->turnOverlay()->isActive() && t.elapsed() < ms) {
      QTest::qWait(10);
    }
    return !reader_->turnOverlay()->isActive();
  }
  // Presses a key and measures how long the overlay stays up (-1 when it never appeared).
  qint64 keyAndTime(Qt::Key k, Qt::KeyboardModifiers m = Qt::NoModifier) {
    QElapsedTimer t;
    t.start();
    QTest::keyClick(reader_->webView(), k, m);
    qint64 shown = -1;
    while (t.elapsed() < 3000) {
      QTest::qWait(5);
      if (reader_->turnOverlay()->isActive() && shown < 0) {
        shown = t.elapsed();
      }
      if (shown >= 0 && !reader_->turnOverlay()->isActive()) {
        return t.elapsed();
      }
    }
    return shown < 0 ? -1 : 99999;
  }
  void toFirstPage() {
    QTest::keyClick(reader_->webView(), Qt::Key_Home);
    QTest::qWait(500);
    waitIdle();
  }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("src"))));
    lib_ = std::make_unique<Library>(options());
    QVERIFY(lib_->open());
    const ImportResult r =
        lib_->importBook(writeLongBook(dir_.filePath(QStringLiteral("src")), QStringLiteral("long.epub"), 4, 30));
    QVERIFY(r.ok());
    longId_ = r.bookId;
    reader_ = std::make_unique<ReaderWidget>(lib_.get());
    reader_->resize(1000, 720);
    reader_->show();
    QVERIFY(QTest::qWaitForWindowExposed(reader_.get()));
    openAndWait(longId_);
    configure(QStringLiteral("curl"));
    gotoAndWait(1);
  }
  void cleanupTestCase() {
    reader_.reset();
    lib_.reset();
  }

  // ---- settings ----
  void settingsDefaultToCurlAtNormalSpeed() {
    const ReaderSettings d;
    QCOMPARE(d.turnStyle, QStringLiteral("curl"));
    QCOMPARE(d.turnSpeed, QStringLiteral("normal"));
    QVERIFY(!d.reduceMotion);
  }
  void settingsRoundTripAndSanitize() {
    QTemporaryDir d;
    QSettings st(d.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    ReaderSettings a;
    a.turnStyle = QStringLiteral("slide");
    a.turnSpeed = QStringLiteral("fast");
    a.reduceMotion = true;
    a.save(st);
    st.sync();
    QSettings st2(d.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    const ReaderSettings b = ReaderSettings::load(st2);
    QCOMPARE(b.turnStyle, QStringLiteral("slide"));
    QCOMPARE(b.turnSpeed, QStringLiteral("fast"));
    QVERIFY(b.reduceMotion);
    QVERIFY(a == b);
    ReaderSettings c = b;
    c.turnStyle = QStringLiteral("explode");
    c.turnSpeed = QStringLiteral("warp");
    c.sanitize();
    QCOMPARE(c.turnStyle, QStringLiteral("curl"));
    QCOMPARE(c.turnSpeed, QStringLiteral("normal"));
    ReaderSettings e = b;
    e.turnStyle = QStringLiteral("fade");
    QVERIFY(!(e == b));
  }
  void appearanceFormHasTheStyleSpeedAndReducedMotionControls() {
    ReaderSettings s;
    s.paged = false;
    AppearanceForm form(s);
    QCOMPARE(form.turnStyleCombo()->count(), 4);
    QCOMPARE(form.turnStyleCombo()->itemText(0), QStringLiteral("Curl"));
    QCOMPARE(form.turnStyleCombo()->itemText(1), QStringLiteral("Slide"));
    QCOMPARE(form.turnStyleCombo()->itemText(2), QStringLiteral("Fade"));
    QCOMPARE(form.turnStyleCombo()->itemText(3), QStringLiteral("None"));
    QCOMPARE(form.turnStyleCombo()->currentData().toString(), QStringLiteral("curl"));  // the default
    QCOMPARE(form.turnSpeedCombo()->count(), 3);
    QCOMPARE(form.turnSpeedCombo()->currentData().toString(), QStringLiteral("normal"));
    QVERIFY(!form.reduceMotionCheck()->isChecked());
    // They only matter in paged reading.
    QVERIFY(!form.turnStyleCombo()->isEnabled());
    form.pagedCheck()->setChecked(true);
    QVERIFY(form.turnStyleCombo()->isEnabled());
    QVERIFY(form.turnSpeedCombo()->isEnabled());
    QSignalSpy changed(&form, &AppearanceForm::settingsChanged);
    form.turnStyleCombo()->setCurrentIndex(1);
    form.turnSpeedCombo()->setCurrentIndex(0);
    form.reduceMotionCheck()->setChecked(true);
    QCOMPARE(changed.count(), 3);
    const ReaderSettings out = form.settings();
    QCOMPARE(out.turnStyle, QStringLiteral("slide"));
    QCOMPARE(out.turnSpeed, QStringLiteral("slow"));
    QVERIFY(out.reduceMotion);
    form.turnStyleCombo()->setCurrentIndex(3);  // None: the speed no longer applies
    QVERIFY(!form.turnSpeedCombo()->isEnabled());
    form.setSettings(ReaderSettings());
    QCOMPARE(form.turnStyleCombo()->currentData().toString(), QStringLiteral("curl"));
  }
  void changingOnlyTheTurnStyleDoesNotReloadThePage() {
    configure(QStringLiteral("curl"));
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    ReaderSettings s = reader_->settings();
    s.turnStyle = QStringLiteral("slide");
    reader_->setSettings(s);
    QTest::qWait(400);
    QVERIFY(loaded.isEmpty());
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Slide);
    QCOMPARE(reader_->turnPlan().durationMs, 450);
    s.turnStyle = QStringLiteral("curl");
    s.turnSpeed = QStringLiteral("slow");
    reader_->setSettings(s);
    QCOMPARE(reader_->turnPlan().durationMs, 675);
    s.reduceMotion = true;
    reader_->setSettings(s);
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Fade);
    QCOMPARE(reader_->turnPlan().durationMs, 150);
  }

  // ---- the turn itself ----
  void aKeyTurnsThePageWithACurlOf450Milliseconds() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QCOMPARE(page(), 0);
    const QImage before = reader_->webView()->grab().toImage();
    QElapsedTimer t;
    t.start();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(reader_->turnOverlay()->isActive());           // the picture is up at once ...
    QVERIFY(reader_->turnOverlay()->isVisible());
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Curl);
    QTest::qWait(250);
    QCOMPARE(page(), 1);                                    // ... the page underneath has already turned
    // Part-way the picture is a curl: neither the old page nor the new one.
    const QImage mid = reader_->turnOverlay()->grab().toImage();
    QVERIFY2(mid != before, "the overlay shows something other than the old page");
    QVERIFY(waitIdle());
    const qint64 total = t.elapsed();
    QVERIFY2(total >= 420 && total <= 1100, qPrintable(QString::number(total)));  // 450 ms plus the capture latency
    const QImage after = reader_->webView()->grab().toImage();
    QVERIFY(after != before);
    QVERIFY(!reader_->turnOverlay()->isVisible());
  }

  void everyKeyAndTheWheelTurnWithTheAnimation() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    for (Qt::Key k : {Qt::Key_Right, Qt::Key_Down, Qt::Key_PageDown}) {
      const int p = page();
      QTest::keyClick(reader_->webView(), k);
      QVERIFY(reader_->turnOverlay()->isActive());
      QVERIFY(waitIdle());
      QCOMPARE(page(), p + 1);
    }
    for (Qt::Key k : {Qt::Key_Left, Qt::Key_Up, Qt::Key_PageUp}) {
      const int p = page();
      QTest::keyClick(reader_->webView(), k);
      QVERIFY(reader_->turnOverlay()->isActive());
      QVERIFY(waitIdle());
      QCOMPARE(page(), p - 1);
    }
    QTest::keyClick(reader_->webView(), Qt::Key_Space);
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
    QTest::keyClick(reader_->webView(), Qt::Key_Space, Qt::ShiftModifier);
    QVERIFY(waitIdle());
    QCOMPARE(page(), 0);
    // The wheel (one notch per turn).
    QWidget* target = reader_->webView();
    QWheelEvent down(QPointF(300, 300), target->mapToGlobal(QPointF(300, 300)), QPoint(), QPoint(0, -120), Qt::NoButton,
                     Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(target, &down);
    QVERIFY(reader_->turnOverlay()->isActive());
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
  }

  void aSecondTurnDuringTheFirstFinishesItAtOnce() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(120);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(120);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(waitIdle());
    QTest::qWait(300);
    QCOMPARE(page(), 3);
  }

  void styleNoneTurnsInstantlyWithoutAnOverlay() {
    configure(QStringLiteral("none"));
    toFirstPage();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QTest::qWait(150);
    QCOMPARE(page(), 1);
    QCOMPARE(reader_->turnPlan().style, TurnStyle::None);
  }

  void reducedMotionIsAOneFiftyMillisecondCrossFade() {
    configure(QStringLiteral("curl"), 1, true);
    toFirstPage();
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Fade);
    QCOMPARE(reader_->turnPlan().durationMs, 150);
    const qint64 total = keyAndTime(Qt::Key_Right);
    QVERIFY2(total > 0 && total < 650, qPrintable(QString::number(total)));  // 150 ms + capture latency, never 450
    QCOMPARE(page(), 1);
  }

  void theEnvironmentAlsoRequestsReducedMotion() {
    configure(QStringLiteral("curl"));
    qputenv("ZREADER_REDUCE_MOTION", "1");
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Fade);
    QCOMPARE(reader_->turnPlan().durationMs, 150);
    qunsetenv("ZREADER_REDUCE_MOTION");
    QCOMPARE(reader_->turnPlan().style, TurnStyle::Curl);
  }

  void slideAndFadeStylesTurnToo() {
    for (const char* style : {"slide", "fade"}) {
      configure(QString::fromLatin1(style));
      toFirstPage();
      QTest::keyClick(reader_->webView(), Qt::Key_Right);
      QVERIFY2(reader_->turnOverlay()->isActive(), style);
      QVERIFY(waitIdle());
      QCOMPARE(page(), 1);
      QTest::keyClick(reader_->webView(), Qt::Key_Left);
      QVERIFY(waitIdle());
      QCOMPARE(page(), 0);
    }
  }

  void speedScalesTheDuration() {
    configure(QStringLiteral("curl"), 1, false, QStringLiteral("fast"));
    toFirstPage();
    const qint64 fast = keyAndTime(Qt::Key_Right);
    configure(QStringLiteral("curl"), 1, false, QStringLiteral("slow"));
    toFirstPage();
    const qint64 slow = keyAndTime(Qt::Key_Right);
    QVERIFY2(fast > 0 && slow > 0 && slow > fast + 250, qPrintable(QStringLiteral("fast %1 slow %2").arg(fast).arg(slow)));
  }

  void twoPageModeTurnsASpread() {
    configure(QStringLiteral("curl"), 2);
    toFirstPage();
    const int pages = pageState().value(QStringLiteral("pages")).toInt();
    QVERIFY(pages >= 2);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(reader_->turnOverlay()->isActive());
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    QVERIFY(waitIdle());
    QCOMPARE(page(), 0);
    configure(QStringLiteral("curl"), 1);
  }

  void theChapterEdgeIsNotAnimatedAndStillCrossesIntoTheNextChapter() {
    configure(QStringLiteral("curl"));
    gotoAndWait(0);
    QTest::keyClick(reader_->webView(), Qt::Key_End);
    QTest::qWait(500);
    waitIdle();
    QVERIFY(pageState().value(QStringLiteral("atBottom")).toBool());
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(150);
    QVERIFY(!reader_->turnOverlay()->isActive());  // nothing left to curl in this chapter
    QVERIFY(loaded.count() > 0 || loaded.wait(20000));
    QTest::qWait(900);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 0);
  }

  // ---- margin clicks and drags, mouse buttons ----
  void clickingTheOuterMarginsTurnsThePage() {
    configure(QStringLiteral("curl"));
    gotoAndWait(1);
    toFirstPage();
    QWidget* v = reader_->webView();
    const int zone = reader_->edgeZoneWidth();
    QVERIFY(zone >= 24 && zone <= v->width() / 4);
    QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, QPoint(v->width() - zone / 2, v->height() / 2));
    QVERIFY(reader_->turnOverlay()->isActive());
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
    QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, QPoint(zone / 2, v->height() / 2));
    QVERIFY(waitIdle());
    QCOMPARE(page(), 0);
    // A click in the middle of the page is the page's own business: no turn.
    QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, QPoint(v->width() / 2, v->height() / 2));
    QTest::qWait(300);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QCOMPARE(page(), 0);
  }

  void theMouseBackAndForwardButtonsTurn() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QWidget* v = reader_->webView();
    QTest::mouseClick(v, Qt::ForwardButton, Qt::NoModifier, QPoint(v->width() / 2, v->height() / 2));
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
    QTest::mouseClick(v, Qt::BackButton, Qt::NoModifier, QPoint(v->width() / 2, v->height() / 2));
    QVERIFY(waitIdle());
    QCOMPARE(page(), 0);
  }

  void draggingFromTheRightMarginFollowsThePointerAndCompletesPastThirtyFivePercent() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    double last = 0;
    for (int i = 1; i <= 12; ++i) {
      QTest::mouseMove(v, QPoint(x0 - i * 40, y));
      QTest::qWait(30);
    }
    QTRY_VERIFY_WITH_TIMEOUT(reader_->turnOverlay()->state() == PageTurnOverlay::State::Dragging, 3000);
    // The progress follows the pointer: 480 px of a 1000 px page.
    for (int i = 1; i <= 3; ++i) {
      QTest::mouseMove(v, QPoint(x0 - 480 - i * 4, y));
      QTest::qWait(20);
      QVERIFY(reader_->turnOverlay()->progress() >= last);
      last = reader_->turnOverlay()->progress();
    }
    QVERIFY2(last > 0.35 && last < 0.6, qPrintable(QString::number(last)));
    const QImage mid = reader_->turnOverlay()->grab().toImage();
    QVERIFY(!mid.isNull());
    QCOMPARE(page(), 1);  // the page underneath is already the next one
    QSignalSpy settled(reader_->turnOverlay(), &PageTurnOverlay::settled);
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 - 492, y));
    QVERIFY(settled.wait(2000));
    QVERIFY(settled.first().first().toBool());
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
  }

  void aShortDragSnapsBackAndPutsThePageBack() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    for (int i = 1; i <= 6; ++i) {
      QTest::mouseMove(v, QPoint(x0 - i * 25, y));  // 150 px: about 14%
      QTest::qWait(30);
    }
    QTRY_VERIFY_WITH_TIMEOUT(reader_->turnOverlay()->state() == PageTurnOverlay::State::Dragging, 3000);
    QVERIFY(reader_->turnOverlay()->progress() < 0.3);
    QSignalSpy settled(reader_->turnOverlay(), &PageTurnOverlay::settled);
    QElapsedTimer t;
    t.start();
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 - 150, y));
    QVERIFY(settled.wait(2000));
    QVERIFY(!settled.first().first().toBool());
    QVERIFY2(t.elapsed() < 500, qPrintable(QString::number(t.elapsed())));  // 200 ms
    QVERIFY(waitIdle());
    QTest::qWait(300);
    QCOMPARE(page(), 0);  // back where it was
  }

  void draggingFromTheLeftMarginGoesBack() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(waitIdle());
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(waitIdle());
    QCOMPARE(page(), 2);
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = reader_->edgeZoneWidth() / 2;
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    for (int i = 1; i <= 14; ++i) {
      QTest::mouseMove(v, QPoint(x0 + i * 40, y));
      QTest::qWait(30);
    }
    QTRY_VERIFY_WITH_TIMEOUT(reader_->turnOverlay()->state() == PageTurnOverlay::State::Dragging, 3000);
    QCOMPARE(reader_->turnOverlay()->direction(), -1);
    QSignalSpy settled(reader_->turnOverlay(), &PageTurnOverlay::settled);
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 + 560, y));
    QVERIFY(settled.wait(2000));
    QVERIFY(settled.first().first().toBool());
    QVERIFY(waitIdle());
    QCOMPARE(page(), 1);
  }

  void draggingTheWrongWayDoesNothing() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    QTest::mouseMove(v, QPoint(x0 + 15, y));
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 + 15, y));
    QTest::qWait(300);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QCOMPARE(page(), 0);
  }

  void reducedMotionAndNoneDoNotFollowADragButAClickStillTurns() {
    configure(QStringLiteral("curl"), 1, true);
    toFirstPage();
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    QTest::mouseMove(v, QPoint(x0 - 200, y));
    QTest::qWait(60);
    QVERIFY(reader_->turnOverlay()->state() != PageTurnOverlay::State::Dragging);
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 - 200, y));
    QVERIFY(waitIdle());
    QTest::qWait(300);
    QCOMPARE(page(), 1);  // the gesture still turned the page, with the cross-fade
  }

  void marginClicksOnlyApplyInPagedMode() {
    ReaderSettings s = reader_->settings();
    s.paged = false;
    reader_->setSettings(s);
    QTest::qWait(600);
    QWidget* v = reader_->webView();
    QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, QPoint(v->width() - 20, v->height() / 2));
    QTest::qWait(200);
    QVERIFY(!reader_->turnOverlay()->isActive());
    configure(QStringLiteral("curl"));
  }

  // ---- themes ----
  void theOverlayFollowsTheTheme() {
    for (const char* id : {"sepia", "dark", "zterminal", "light"}) {
      configure(QStringLiteral("curl"), 1, false, QStringLiteral("normal"), QString::fromLatin1(id));
      toFirstPage();
      QTest::keyClick(reader_->webView(), Qt::Key_Right);
      QVERIFY(reader_->turnOverlay()->isActive());
      QCOMPARE(reader_->turnOverlay()->tokens().themeId, QString::fromLatin1(id));
      QVERIFY(waitIdle());
    }
  }
};

QTEST_MAIN(TstPageTurnReader)
#include "tst_pageturn_reader.moc"
