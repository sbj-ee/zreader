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
#include <QListWidget>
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
  qint64 subsupId_ = -1;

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

  // Waits for the overlay to go idle, recording whether it reached Playing and which plan it had.
  struct Seen {
    bool waiting = false, playing = false;
    TurnStyle style = TurnStyle::None;
    int durationMs = 0;
    qint64 loadedToIdleMs = -1;
  };
  Seen watchChapterTurn(QSignalSpy& loaded, int timeoutMs = 15000) {
    Seen seen;
    QElapsedTimer t, sinceLoaded;
    t.start();
    while (t.elapsed() < timeoutMs) {
      QTest::qWait(5);
      const PageTurnOverlay* ov = reader_->turnOverlay();
      if (ov->state() == PageTurnOverlay::State::Waiting) {
        seen.waiting = true;
      }
      if (ov->state() == PageTurnOverlay::State::Playing) {
        seen.playing = true;
        seen.style = ov->plan().style;
        seen.durationMs = ov->plan().durationMs;
      }
      if (!loaded.isEmpty() && !sinceLoaded.isValid()) {
        sinceLoaded.start();
      }
      if (!ov->isActive() && !loaded.isEmpty() && (seen.waiting || seen.playing)) {
        seen.loadedToIdleMs = sinceLoaded.elapsed();
        break;
      }
    }
    return seen;
  }
  void goToLastPageOfChapter(int spine) {
    gotoAndWait(spine);
    QTest::keyClick(reader_->webView(), Qt::Key_End);
    QTest::qWait(500);
    waitIdle();
    QVERIFY(pageState().value(QStringLiteral("atBottom")).toBool());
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
    const ImportResult rs = lib_->importBook(writeSubSupBook(dir_.filePath(QStringLiteral("src"))));
    QVERIFY(rs.ok());
    subsupId_ = rs.bookId;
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

  // ---- turns across a chapter edge ----

  void forwardAcrossAChapterEdgeAnimatesAndLandsOnTheFirstPage() {
    configure(QStringLiteral("curl"));
    goToLastPageOfChapter(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    QElapsedTimer t;
    t.start();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(reader_->turnOverlay()->isActive());  // the outgoing page is pictured at once
    const Seen seen = watchChapterTurn(loaded);
    QVERIFY(seen.waiting && seen.playing);
    QCOMPARE(seen.style, TurnStyle::Curl);
    QCOMPARE(seen.durationMs, 450);
    QVERIFY2(seen.loadedToIdleMs >= 450 && seen.loadedToIdleMs < 3000, qPrintable(QString::number(seen.loadedToIdleMs)));
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 0);
    QVERIFY(!reader_->turnOverlay()->isVisible());
    // The usual chapter work happened: highlights were (re)drawn and the position is the start of the new chapter.
    QVERIFY(applied.count() >= 1);
    QCOMPARE(reader_->currentOffset(), qint64(0));
    // The saved position is in the new chapter once the reader has moved there.
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(waitIdle());
    QTest::qWait(700);
    reader_->saveNow();
    const auto st = lib_->readingState(longId_);
    QVERIFY(st.has_value());
    QCOMPARE(st->spineHref, reader_->book()->spine().at(1).href);
    QVERIFY(st->charOffset > 0);
    // A bookmark goes where the reader now is.
    reader_->addBookmark();
    QTRY_VERIFY_WITH_TIMEOUT(reader_->hasBookmarkHere(), 3000);
    QTest::qWait(300);
    QVERIFY(reader_->bookmarkList()->count() >= 1);
  }

  void backwardAcrossAChapterEdgeLandsOnTheLastPage() {
    configure(QStringLiteral("curl"));
    gotoAndWait(1);
    toFirstPage();
    QCOMPARE(page(), 0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    QVERIFY(reader_->turnOverlay()->isActive());
    QCOMPARE(reader_->turnOverlay()->direction(), -1);
    const Seen seen = watchChapterTurn(loaded);
    QVERIFY(seen.waiting && seen.playing);
    QCOMPARE(seen.style, TurnStyle::Curl);
    QCOMPARE(reader_->spineIndex(), 0);
    const QJsonObject s = pageState();
    QVERIFY(s.value(QStringLiteral("atBottom")).toBool());
    QVERIFY(s.value(QStringLiteral("pages")).toInt() > 1);
    QCOMPARE(s.value(QStringLiteral("page")).toInt(), s.value(QStringLiteral("pages")).toInt() - 1);
    QVERIFY(!reader_->turnOverlay()->isVisible());
  }

  void aChapterTurnMatchesTheTurnStyleAndSpeed() {
    for (const char* style : {"slide", "fade"}) {
      configure(QString::fromLatin1(style));
      goToLastPageOfChapter(0);
      QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
      QTest::keyClick(reader_->webView(), Qt::Key_Right);
      const Seen seen = watchChapterTurn(loaded);
      QVERIFY2(seen.playing, style);
      QCOMPARE(seen.style, turnStyleFromId(QString::fromLatin1(style)));
      QCOMPARE(reader_->spineIndex(), 1);
    }
    configure(QStringLiteral("curl"), 1, false, QStringLiteral("slow"));
    goToLastPageOfChapter(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    const Seen seen = watchChapterTurn(loaded);
    QCOMPARE(seen.durationMs, 675);
    configure(QStringLiteral("curl"));
  }

  void reducedMotionAcrossAChapterEdgeIsACrossFade() {
    configure(QStringLiteral("curl"), 1, true);
    goToLastPageOfChapter(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    const Seen seen = watchChapterTurn(loaded);
    QVERIFY(seen.playing);
    QCOMPARE(seen.style, TurnStyle::Fade);
    QCOMPARE(seen.durationMs, 150);
    QCOMPARE(reader_->spineIndex(), 1);
    // And backwards.
    toFirstPage();
    QSignalSpy loaded2(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    const Seen back = watchChapterTurn(loaded2);
    QVERIFY(back.playing);
    QCOMPARE(back.style, TurnStyle::Fade);
    QCOMPARE(back.durationMs, 150);
    QCOMPARE(reader_->spineIndex(), 0);
    configure(QStringLiteral("curl"));
  }

  void styleNoneAcrossAChapterEdgeStillChangesChapterWithoutAnOverlay() {
    configure(QStringLiteral("none"));
    goToLastPageOfChapter(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QVERIFY(loaded.count() > 0 || loaded.wait(20000));
    QTest::qWait(900);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 0);
    configure(QStringLiteral("curl"));
  }

  void theFirstAndLastEndsOfTheBookDoNotAnimate() {
    configure(QStringLiteral("curl"));
    gotoAndWait(0);
    toFirstPage();
    QSignalSpy msg(reader_.get(), &ReaderWidget::statusMessage);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    QTest::qWait(300);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QCOMPARE(reader_->spineIndex(), 0);
    QVERIFY(!msg.isEmpty());
    QVERIFY2(msg.last().first().toString().contains(QStringLiteral("start of the book")), qPrintable(msg.last().first().toString()));
    const int last = reader_->spineCount() - 1;
    goToLastPageOfChapter(last);
    msg.clear();
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(300);
    QVERIFY(!reader_->turnOverlay()->isActive());
    QCOMPARE(reader_->spineIndex(), last);
    QVERIFY(!msg.isEmpty());
    QVERIFY2(msg.last().first().toString().contains(QStringLiteral("last chapter")), qPrintable(msg.last().first().toString()));
  }

  void rapidTurnsAcrossAChapterEdgeAreNeverLost() {
    configure(QStringLiteral("curl"));
    goToLastPageOfChapter(0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    // Three quick presses: the first crosses the edge, the others arrive while the chapter loads / turns.
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(30);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QTest::qWait(30);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 15000 && (reader_->turnOverlay()->isActive() || page() < 2 || reader_->spineIndex() != 1)) {
      QTest::qWait(50);
    }
    QTest::qWait(700);
    QVERIFY(waitIdle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 2);  // edge + two more pages: every press counted
  }

  void rapidTurnsBackAcrossTheEdgeThenOnTheNextPage() {
    configure(QStringLiteral("curl"));
    gotoAndWait(1);
    toFirstPage();
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    QTest::qWait(30);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 15000 && (reader_->turnOverlay()->isActive() || reader_->spineIndex() != 0 || reader_->turnOverlay()->isVisible())) {
      QTest::qWait(50);
    }
    QTest::qWait(1200);
    QVERIFY(waitIdle());
    QCOMPARE(reader_->spineIndex(), 0);
    const QJsonObject s = pageState();
    QCOMPARE(s.value(QStringLiteral("page")).toInt(), s.value(QStringLiteral("pages")).toInt() - 2);
  }

  void aSlowLoadTimesOutWithoutLosingTheTurn() {
    configure(QStringLiteral("curl"));
    goToLastPageOfChapter(0);
    qputenv("ZREADER_CHAPTER_TURN_TIMEOUT_MS", "1");
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(reader_->turnOverlay()->isActive());
    QTRY_VERIFY_WITH_TIMEOUT(!reader_->turnOverlay()->isActive(), 1000);  // given up: the picture is gone
    qunsetenv("ZREADER_CHAPTER_TURN_TIMEOUT_MS");
    QVERIFY(loaded.count() > 0 || loaded.wait(20000));  // the chapter still arrives
    QTest::qWait(900);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 0);
    QVERIFY(!reader_->turnOverlay()->isVisible());
    // Input still works afterwards.
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(waitIdle());
    QTest::qWait(300);
    QCOMPARE(page(), 1);
  }

  void aLinkToAnotherChapterWhileTurningDropsThePicture() {
    configure(QStringLiteral("curl"));
    goToLastPageOfChapter(0);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    QVERIFY(reader_->turnOverlay()->isActive());
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->jumpTo(reader_->book()->spine().at(2).href, 0);  // as a contents click would
    QVERIFY(!reader_->turnOverlay()->isActive());
    QVERIFY(loaded.wait(20000));
    QTest::qWait(900);
    QCOMPARE(reader_->spineIndex(), 2);
    QVERIFY(!reader_->turnOverlay()->isVisible());
  }

  void dragFromTheMarginAtAChapterEdgeBecomesAnAnimatedTurn() {
    configure(QStringLiteral("curl"));
    goToLastPageOfChapter(0);
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    for (int i = 1; i <= 8; ++i) {
      QTest::mouseMove(v, QPoint(x0 - i * 40, y));
      QTest::qWait(30);
    }
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 - 320, y));
    const Seen seen = watchChapterTurn(loaded);
    QVERIFY(seen.playing);
    QCOMPARE(reader_->spineIndex(), 1);
    QCOMPARE(page(), 0);  // one chapter change, not two
  }

  // ---- margin clicks and drags, mouse buttons ----
  void aChapterTurnIntoMathAndSubSupLeavesThemIntact() {
    openAndWait(subsupId_);
    configure(QStringLiteral("curl"));
    const int ch1 = reader_->book()->spineIndexForHref(QStringLiteral("OEBPS/ch1.xhtml"));
    const int ch2 = reader_->book()->spineIndexForHref(QStringLiteral("OEBPS/ch2.xhtml"));
    QVERIFY(ch1 >= 0 && ch2 == ch1 + 1);
    goToLastPageOfChapter(ch1);
    const QString subsupBefore = eval(QStringLiteral("document.querySelector('#chem').innerHTML")).toString();
    QVERIFY(!subsupBefore.isEmpty());
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Right);
    const Seen seen = watchChapterTurn(loaded);
    QVERIFY(seen.waiting && seen.playing);
    QCOMPARE(reader_->spineIndex(), ch2);
    QCOMPARE(page(), 0);
    // The new picture was taken after MathJax settled, and it stays typeset afterwards.
    QTRY_VERIFY_WITH_TIMEOUT(eval(QStringLiteral("window.__zr.mathState()")).toString().startsWith(QStringLiteral("ok")), 40000);
    QVERIFY(eval(QStringLiteral("document.querySelector('#blockmath math') !== null")).toBool());
    QVERIFY(!eval(QStringLiteral("document.documentElement.hasAttribute('data-zr-book-subsup')")).toBool());  // only ch3's css sets it
    // And back: the sub/sup chapter is as it was, on its last page.
    QSignalSpy loaded2(reader_.get(), &ReaderWidget::chapterLoaded);
    QTest::keyClick(reader_->webView(), Qt::Key_Left);
    const Seen back = watchChapterTurn(loaded2);
    QVERIFY(back.playing);
    QCOMPARE(reader_->spineIndex(), ch1);
    QVERIFY(pageState().value(QStringLiteral("atBottom")).toBool());
    QCOMPARE(eval(QStringLiteral("document.querySelector('#chem').innerHTML")).toString(), subsupBefore);
    QVERIFY(eval(QStringLiteral("document.querySelectorAll('sub, sup').length > 5")).toBool());
    // Back to the long book for the tests that follow.
    openAndWait(longId_);
    configure(QStringLiteral("curl"));
    gotoAndWait(1);
  }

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

  // The button release can be missed (another window takes the mouse): the next move has no button down. The turn must
  // still settle, not leave its picture over the page.
  void aDragWhoseReleaseWasMissedStillSettles() {
    configure(QStringLiteral("curl"));
    toFirstPage();
    QWidget* v = reader_->webView();
    const int y = v->height() / 2;
    const int x0 = v->width() - reader_->edgeZoneWidth() / 2;
    // Real mouse events go to the page's inner widget. It tracks the mouse, so it also gets moves with no button down.
    QWidget* inner = v->focusProxy();
    QVERIFY(inner && inner->hasMouseTracking());
    const auto move = [v, inner](const QPoint& p, Qt::MouseButtons buttons) {
      QMouseEvent e(QEvent::MouseMove, QPointF(inner->mapFrom(v, p)), v->mapToGlobal(QPointF(p)), Qt::NoButton, buttons,
                    Qt::NoModifier);
      QApplication::sendEvent(inner, &e);
    };
    QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0, y));
    for (int i = 1; i <= 14; ++i) {
      move(QPoint(x0 - i * 40, y), Qt::LeftButton);
      QTest::qWait(10);
    }
    QTRY_VERIFY_WITH_TIMEOUT(reader_->turnOverlay()->state() == PageTurnOverlay::State::Dragging, 3000);
    QSignalSpy settled(reader_->turnOverlay(), &PageTurnOverlay::settled);
    move(QPoint(x0 - 560, y), Qt::NoButton);
    QTRY_COMPARE_WITH_TIMEOUT(settled.count(), 1, 2000);
    QVERIFY(waitIdle());
    QVERIFY(!reader_->turnOverlay()->isVisible());
    QCOMPARE(page(), 1);
    QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, QPoint(x0 - 560, y));  // a late release changes nothing
    QTest::qWait(300);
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

  // Designer v2.1, change 4: the dark spread has a 30 px gutter shadow (rgba(0,0,0,.35)) and a 1 px page edge #3A2214;
  // the dark page is #1B1612 with #E8DCC0 text; the light page is #FBF8F0 and has neither.
  void darkSpreadHasAGutterShadowAndPageEdge() {
    configure(QStringLiteral("none"), 2, false, QStringLiteral("normal"), QStringLiteral("dark"));
    const QJsonObject st = QJsonDocument::fromJson(
        eval(QStringLiteral("JSON.stringify({"
                            "page: getComputedStyle(document.documentElement).backgroundColor,"
                            "bodyBg: getComputedStyle(document.body).backgroundColor,"
                            "text: getComputedStyle(document.body).color,"
                            "grad: getComputedStyle(document.documentElement).backgroundImage,"
                            "size: getComputedStyle(document.documentElement).backgroundSize,"
                            "ruleW: getComputedStyle(document.body).columnRuleWidth,"
                            "ruleS: getComputedStyle(document.body).columnRuleStyle,"
                            "ruleC: getComputedStyle(document.body).columnRuleColor})")).toString().toUtf8())
                             .object();
    QCOMPARE(st.value(QStringLiteral("page")).toString(), QStringLiteral("rgb(27, 22, 18)"));   // #1B1612
    QCOMPARE(st.value(QStringLiteral("text")).toString(), QStringLiteral("rgb(232, 220, 192)"));  // #E8DCC0
    const QString grad = st.value(QStringLiteral("grad")).toString();
    QVERIFY2(grad.contains(QStringLiteral("linear-gradient")), qPrintable(grad));
    QVERIFY2(grad.contains(QStringLiteral("rgba(0, 0, 0, 0.35)")), qPrintable(grad));
    QVERIFY2(grad.contains(QStringLiteral("30px")), qPrintable(grad));
    QCOMPARE(st.value(QStringLiteral("ruleW")).toString(), QStringLiteral("1px"));
    QCOMPARE(st.value(QStringLiteral("ruleS")).toString(), QStringLiteral("solid"));
    QCOMPARE(st.value(QStringLiteral("ruleC")).toString(), QStringLiteral("rgb(58, 34, 20)"));  // #3A2214
    // one page: no gutter, no edge
    configure(QStringLiteral("none"), 1, false, QStringLiteral("normal"), QStringLiteral("dark"));
    QVERIFY(eval(QStringLiteral("getComputedStyle(document.documentElement).backgroundImage")).toString() == QLatin1String("none"));
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).columnRuleStyle")).toString(), QStringLiteral("none"));
    // light two-page: a #FBF8F0 page, neither shadow nor edge
    configure(QStringLiteral("none"), 2, false, QStringLiteral("normal"), QStringLiteral("light"));
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.documentElement).backgroundColor")).toString(),
             QStringLiteral("rgb(251, 248, 240)"));  // #FBF8F0, not #FFFFFF
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.documentElement).backgroundImage")).toString(), QStringLiteral("none"));
    QCOMPARE(eval(QStringLiteral("getComputedStyle(document.body).columnRuleStyle")).toString(), QStringLiteral("none"));
    configure(QStringLiteral("curl"), 1);
  }
};

QTEST_MAIN(TstPageTurnReader)
#include "tst_pageturn_reader.moc"
