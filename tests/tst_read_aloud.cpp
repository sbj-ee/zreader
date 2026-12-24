// Read aloud in the reader view: real chapters in QtWebEngine (run under xvfb), a stand-in for Piper (fake_piper)
// and a sound output that only records. The engine itself is tested in tst_speechengine.

#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "Library.hpp"
#include "ReaderSettings.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"
#include "SpeechAudio.hpp"
#include "SpeechEngine.hpp"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {

// What it was given to play is the spoken sentence (fake_piper returns the text as the samples).
class FakeOutput : public AudioOutput {
 public:
  QStringList played;
  void play(const PcmAudio& audio) override { played << QString::fromUtf8(audio.samples).trimmed(); }
  void pause() override {}
  void resume() override {}
  void stop() override {}
  void end() { emit finished(); }
};

}  // namespace

class TstReadAloud : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  std::unique_ptr<ReaderWidget> reader_;
  FakeOutput* output_ = nullptr;
  qint64 shortId_ = -1;
  qint64 longId_ = -1;
  qint64 mathId_ = -1;

  QVariant eval(const QString& js) {
    QVariant result;
    bool done = false;
    reader_->evaluate(js, [&](const QVariant& v) {
      result = v;
      done = true;
    });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < 10000) {
      QTest::qWait(10);
    }
    return result;
  }
  QString marked() { return eval(QStringLiteral("window.__zr.speaking()")).toString().simplified(); }
  void openAndWait(qint64 id, qint64 offset = 0, int spine = 0) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    const auto book = lib_->book(id);
    QVERIFY(book);
    reader_->openBook(id);
    QVERIFY(loaded.wait(30000));
    QTest::qWait(500);
    loaded.clear();
    // The reading position is remembered between tests: go where this one starts.
    const QString href = reader_->book()->spine().at(spine).href;
    reader_->jumpTo(href, offset);
    if (spine != reader_->spineIndex()) {
      loaded.wait(20000);
    }
    QTest::qWait(700);
  }
  void setPaged(bool paged) {
    ReaderSettings s = reader_->settings();
    s.paged = paged;
    reader_->setSettings(s);
    QTest::qWait(500);
  }
  // True when the sentence that is marked can be seen.
  bool markInView() {
    return eval(QStringLiteral("(function(){var ms=document.querySelectorAll('mark.zr-speak');"
                               "for(var i=0;i<ms.length;i++){var r=ms[i].getClientRects();for(var j=0;j<r.length;j++){"
                               "if(r[j].right>0&&r[j].left<innerWidth&&r[j].bottom>0&&r[j].top<innerHeight){return true;}}}"
                               "return false;})()"))
        .toBool();
  }
  // Ends the sentence being heard and waits for the next one.
  void finishSentence() {
    const qsizetype heard = output_->played.size();
    output_->end();
    QTRY_VERIFY_WITH_TIMEOUT(output_->played.size() > heard, 30000);
  }

 private slots:
  void initTestCase() {
    qputenv("ZREADER_NO_DIALOGS", "1");
    QVERIFY(dir_.isValid());
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("src"))));
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("data/library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("data/books"));
    lib_ = std::make_unique<Library>(o);
    QVERIFY(lib_->open());
    const QString src = dir_.filePath(QStringLiteral("src"));
    shortId_ = lib_->importBook(writeSimpleEpub(src, QStringLiteral("short.epub"), QStringLiteral("Short"),
                                                QStringLiteral("A. Writer"),
                                                {QStringLiteral("First one. Second one."), QStringLiteral("Third one.")}))
                   .bookId;
    longId_ = lib_->importBook(writeLongBook(src, QStringLiteral("long.epub"), 3, 30)).bookId;
    mathId_ = lib_->importBook(writeSubSupBook(src)).bookId;
    QVERIFY(shortId_ > 0 && longId_ > 0 && mathId_ > 0);

    const QString voice = dir_.filePath(QStringLiteral("voice.onnx"));
    QFile file(voice);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{}");
    file.close();
    reader_ = std::make_unique<ReaderWidget>(lib_.get());
    output_ = new FakeOutput;
    reader_->setSpeechEngine(new SpeechEngine({QStringLiteral(ZREADER_FAKE_PIPER), voice}, output_));
    reader_->resize(1000, 720);
    reader_->show();
    QVERIFY(QTest::qWaitForWindowExposed(reader_.get()));
  }
  void cleanupTestCase() {
    reader_.reset();
    lib_.reset();
  }
  void cleanup() {
    reader_->stopReading();
    output_->played.clear();
  }

  void readsFromTheTopAndMarksEachSentence() {
    openAndWait(shortId_);
    QAction* read = reader_->readAloudAction();
    QCOMPARE(read->text(), QStringLiteral("Read aloud"));
    QVERIFY(!reader_->stopReadingAction()->isEnabled());
    const QString before = eval(QStringLiteral("window.__zr.text()")).toString();

    read->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QTRY_COMPARE(marked(), output_->played.last());
    QCOMPARE(read->text(), QStringLiteral("Pause reading"));
    QVERIFY(reader_->stopReadingAction()->isEnabled());
    QStringList marks{marked()};
    while (output_->played.last() != QStringLiteral("Third one.")) {
      QVERIFY(output_->played.size() < 6);
      finishSentence();
      QTRY_COMPARE(marked(), output_->played.last());
      marks << marked();
    }
    QVERIFY(marks.contains(QStringLiteral("First one.")));
    QVERIFY(marks.contains(QStringLiteral("Second one.")));
    // Marking changes nothing in the text.
    QCOMPARE(eval(QStringLiteral("window.__zr.text()")).toString(), before);

    QSignalSpy status(reader_.get(), &ReaderWidget::statusMessage);
    output_->end();  // the last sentence of the only chapter
    QTRY_VERIFY(!reader_->isReadingAloud());
    QTRY_COMPARE(marked(), QString());
    QVERIFY(status.last().at(0).toString().contains(u"end of the book"));
    QCOMPARE(read->text(), QStringLiteral("Read aloud"));
  }

  void startsAtTheSelectionAndPauses() {
    openAndWait(shortId_);
    const QString text = eval(QStringLiteral("window.__zr.text()")).toString();
    const qsizetype at = text.indexOf(u"one. Third") >= 0 ? text.indexOf(u"one. Third") : text.indexOf(u"Second");
    const qsizetype second = text.indexOf(u"Second");
    QVERIFY(second > 0 && at >= 0);
    QVERIFY(eval(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(second + 2).arg(second + 6)).toBool());
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played, QStringList{QStringLiteral("Second one.")}, 30000);

    reader_->toggleReadAloud();
    QCOMPARE(reader_->speechEngine()->state(), SpeechEngine::State::Paused);
    QCOMPARE(reader_->readAloudAction()->text(), QStringLiteral("Resume reading"));
    QTRY_COMPARE(marked(), QStringLiteral("Second one."));  // stays marked
    reader_->nextSentenceAction()->trigger();               // the mark follows even while paused
    QTRY_COMPARE(marked(), QStringLiteral("Third one."));
    QCOMPARE(output_->played.size(), 1);
    reader_->toggleReadAloud();
    QTRY_COMPARE(output_->played.last(), QStringLiteral("Third one."));

    reader_->stopReadingAction()->trigger();
    QVERIFY(!reader_->isReadingAloud());
    QTRY_COMPARE(marked(), QString());
  }

  void readsEquationsAsAWord() {
    openAndWait(mathId_, 0, 1);  // ch2: inline and block MathML
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    bool sawInline = false, sawBlock = false, blockMarked = false;
    for (int i = 0; i < 30 && reader_->spineIndex() == 1; ++i) {
      const QString said = output_->played.last();
      sawInline |= said == QStringLiteral("Inline: equation in a sentence.");
      if (said == QStringLiteral("equation")) {
        sawBlock = true;
        blockMarked |= eval(QStringLiteral("!!document.querySelector('#blockmath [data-zr-speaking]')")).toBool();
      }
      QVERIFY2(!said.contains(u'='), qPrintable(said));
      finishSentence();
      QTest::qWait(100);
    }
    QVERIFY(sawInline);
    QVERIFY(sawBlock);
    QVERIFY(blockMarked);
  }

  void theMarkIsVisibleWithTheBooksStylesOff() {
    ReaderSettings s = reader_->settings();
    s.publisherStyles = false;
    reader_->setSettings(s);
    openAndWait(shortId_);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QTRY_VERIFY(!marked().isEmpty());
    const QString css =
        eval(QStringLiteral("getComputedStyle(document.querySelector('mark.zr-speak')).backgroundColor")).toString();
    const QColor accent = readerThemeById(reader_->settings().themeId).accent;
    QVERIFY2(css.startsWith(QStringLiteral("rgba(%1, %2, %3").arg(accent.red()).arg(accent.green()).arg(accent.blue())),
             qPrintable(css));
    s.publisherStyles = true;
    reader_->setSettings(s);
  }

  void followsTheVoiceThroughThePages_data() {
    QTest::addColumn<bool>("paged");
    QTest::newRow("paged") << true;
    QTest::newRow("scrolled") << false;
  }

  void followsTheVoiceThroughThePages() {
    QFETCH(bool, paged);
    setPaged(paged);
    openAndWait(longId_, 0, 0);
    const auto where = [&] {
      return eval(paged ? QStringLiteral("window.__zr.pageInfo().page") : QStringLiteral("window.scrollY")).toDouble();
    };
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    const double first = where();
    int moves = 0;
    double last = first;
    for (int i = 0; i < 60 && moves < 2; ++i) {
      finishSentence();
      QTest::qWait(150);
      QVERIFY2(markInView(), qPrintable(output_->played.last()));
      if (where() != last) {
        QVERIFY(where() > last);
        last = where();
        ++moves;
      }
    }
    QCOMPARE(moves, 2);

    // Starting again reads from the top of what is shown, not from the start of the chapter.
    reader_->stopReading();
    const QString chapterStart = output_->played.first();
    output_->played.clear();
    QTest::qWait(700);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QVERIFY(output_->played.first() != chapterStart);
    QTRY_VERIFY(markInView());
    QCOMPARE(where(), last);
    setPaged(false);
  }

  void carriesOnIntoTheNextChapter() {
    openAndWait(longId_, 0, 0);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    const QString heading = output_->played.first();
    reader_->speechEngine()->play(static_cast<int>(reader_->speechEngine()->sentences().size()) - 1);
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 2, 30000);
    finishSentence();
    QCOMPARE(reader_->spineIndex(), 1);
    QVERIFY(reader_->isReadingAloud());
    QVERIFY(output_->played.last() != heading);
    QTRY_COMPARE(marked(), output_->played.last());
    QCOMPARE(reader_->speechEngine()->current(), 0);
  }

  void stopsWhenTheReaderGoesElsewhere_data() {
    QTest::addColumn<QString>("how");
    for (const char* how : {"next chapter", "close book", "hidden"}) {
      QTest::newRow(how) << QString::fromLatin1(how);
    }
  }

  void stopsWhenTheReaderGoesElsewhere() {
    QFETCH(QString, how);
    openAndWait(longId_, 0, 0);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    if (how == u"next chapter") {
      reader_->nextChapter();
    } else if (how == u"close book") {
      reader_->closeBook();
    } else {
      reader_->hide();
    }
    QVERIFY(!reader_->isReadingAloud());
    QCOMPARE(reader_->speechEngine()->state(), SpeechEngine::State::Stopped);
    reader_->show();
    QTest::qWait(1000);
    QCOMPARE(output_->played.size(), 1);
  }

  void changesSpeed() {
    openAndWait(shortId_);
    QSignalSpy speed(reader_.get(), &ReaderWidget::speechSpeedChanged);
    reader_->fasterAction()->trigger();
    QCOMPARE(speed.last().at(0).toDouble(), 1.25);
    reader_->slowerAction()->trigger();
    QCOMPARE(reader_->speechEngine()->speed(), 1.0);
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_read_aloud: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  QApplication app(argc, argv);
  TstReadAloud t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_read_aloud.moc"
