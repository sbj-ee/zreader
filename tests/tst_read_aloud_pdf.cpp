// Read aloud in the PDF reader, with a stand-in for Piper (fake_piper) and a sound output that only records. The
// choice of what to say is tested in tst_pdfspeech, the engine in tst_speechengine.

#include "Library.hpp"
#include "PdfReaderWidget.hpp"
#include "SpeechActions.hpp"
#include "SpeechAudio.hpp"
#include "SpeechEngine.hpp"

#include <QAction>
#include <QFile>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;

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

class TstReadAloudPdf : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  std::unique_ptr<QObject> owner_;
  std::unique_ptr<PdfReaderWidget> reader_;
  FakeOutput* output_ = nullptr;
  SpeechEngine* engine_ = nullptr;
  qint64 bookId_ = -1;

  // Ends the sentence being heard and waits for the next one; false when reading is over.
  bool finishSentence() {
    const qsizetype heard = output_->played.size();
    output_->end();
    return QTest::qWaitFor([&] { return output_->played.size() > heard || !reader_->isReadingAloud(); }, 15000) &&
           reader_->isReadingAloud();
  }
  bool markInView() const {
    const PdfPageView* view = reader_->view();
    const QRectF mark = view->spokenRect();
    const QRectF shown(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value(),
                       view->viewport()->width(), view->viewport()->height());
    return !mark.isEmpty() && shown.intersects(mark);
  }

 private slots:
  void initTestCase() {
    qputenv("ZREADER_NO_DIALOGS", "1");
    QVERIFY(dir_.isValid());
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("books"));
    lib_ = std::make_unique<Library>(o);
    QVERIFY(lib_->open());
    const ImportResult r = lib_->importBook(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/speech.pdf"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    bookId_ = r.bookId;
  }

  void init() {
    const QString voice = dir_.filePath(QStringLiteral("voice.onnx"));
    QFile file(voice);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{}");
    file.close();
    owner_ = std::make_unique<QObject>();
    output_ = new FakeOutput;
    engine_ = new SpeechEngine({QStringLiteral(ZREADER_FAKE_PIPER), voice}, output_, owner_.get());
    reader_ = std::make_unique<PdfReaderWidget>(lib_.get());
    reader_->setSpeechEngine(engine_);
    reader_->resize(900, 500);
    reader_->show();
    QVERIFY(QTest::qWaitForWindowExposed(reader_.get()));
    QVERIFY(reader_->openBook(bookId_));
    reader_->goToPage(0);  // the position is remembered between tests
  }

  void cleanup() {
    reader_.reset();
    owner_.reset();
  }

  void readsTheWholeDocumentFollowingAlong() {
    QSignalSpy status(reader_.get(), &PdfReaderWidget::statusMessage);
    QVERIFY(!reader_->stopReadingAction()->isVisible());
    reader_->readAloudAction()->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QCOMPARE(reader_->readAloudAction()->text(), QStringLiteral("Pause reading"));
    QVERIFY(reader_->stopReadingAction()->isVisible());
    QSet<int> pages;
    do {
      QVERIFY2(markInView(), qPrintable(output_->played.last()));
      pages << reader_->view()->spokenPage();
    } while (finishSentence() && output_->played.size() < 60);

    QCOMPARE(pages, (QSet<int>{0, 1, 2}));
    const QString all = output_->played.join(u'\n');
    QVERIFY2(!all.contains(u"WAVES AND ENERGY"), qPrintable(all));  // the running header
    QVERIFY(all.contains(u"Waves and energy"));                      // the heading itself
    QVERIFY(output_->played.filter(QStringLiteral("quation")).size() >= 3);
    QVERIFY(all.contains(u"x = 1"));  // inside a sentence, read as it is
    QVERIFY(all.endsWith(u"something to repeat on."));
    QVERIFY(status.last().at(0).toString().contains(u"end of the document"));
    QCOMPARE(reader_->view()->spokenPage(), -1);
    QCOMPARE(reader_->readAloudAction()->text(), QStringLiteral("Read aloud"));
  }

  void startsAtTheTopOfTheViewOrTheSelection() {
    reader_->goToPage(1);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QVERIFY2(output_->played.first().startsWith(u"The second page"), qPrintable(output_->played.first()));
    reader_->stopReading();
    output_->played.clear();

    // Select across the page: reading starts where the selection does, and the selection gives way to the mark.
    PdfPageView* view = reader_->view();
    const QPointF scroll(view->horizontalScrollBar()->value(), view->verticalScrollBar()->value());
    const QRectF page = view->pageRect(1).translated(-scroll);
    QTest::mousePress(view->viewport(), Qt::LeftButton, {},
                      QPointF(page.left() + 5, page.top() + page.height() * 0.22).toPoint());
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, {},
                        QPointF(page.right() - 5, page.top() + page.height() * 0.30).toPoint());
    QVERIFY(!view->selectedText().isEmpty());
    const QString selected = view->selectedText().simplified();
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QVERIFY2(!output_->played.first().startsWith(u"The second page"), qPrintable(selected));
    QVERIFY(view->selectedText().isEmpty());
  }

  void pausesSkipsAndChangesSpeed() {
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    reader_->toggleReadAloud();
    QCOMPARE(engine_->state(), SpeechEngine::State::Paused);
    QCOMPARE(reader_->readAloudAction()->text(), QStringLiteral("Resume reading"));
    const QRectF before = reader_->view()->spokenRect();
    reader_->speechActions()->next->trigger();
    QVERIFY(reader_->view()->spokenRect() != before);  // the mark follows while paused
    QSignalSpy speed(reader_.get(), &PdfReaderWidget::speechSpeedChanged);
    reader_->speechActions()->faster->trigger();
    QCOMPARE(speed.last().at(0).toDouble(), 1.25);
  }

  void stopsWhenTheReaderGoesElsewhere_data() {
    QTest::addColumn<QString>("how");
    for (const char* how : {"stop", "go to page", "close", "hidden"}) {
      QTest::newRow(how) << QString::fromLatin1(how);
    }
  }

  void stopsWhenTheReaderGoesElsewhere() {
    QFETCH(QString, how);
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    if (how == u"stop") {
      reader_->stopReadingAction()->trigger();
    } else if (how == u"go to page") {
      reader_->goToPage(2);
    } else if (how == u"close") {
      reader_->closeBook();
    } else {
      reader_->hide();
    }
    QVERIFY(!reader_->isReadingAloud());
    QCOMPARE(engine_->state(), SpeechEngine::State::Stopped);
    QCOMPARE(reader_->view()->spokenPage(), -1);
  }

  // The two readers share one engine (and so one Piper).
  void aReaderThatIsNotReadingStaysOut() {
    PdfReaderWidget other(lib_.get());
    other.setSpeechEngine(engine_);
    other.resize(900, 500);
    other.show();
    QVERIFY(other.openBook(bookId_));
    reader_->toggleReadAloud();
    QTRY_COMPARE_WITH_TIMEOUT(output_->played.size(), 1, 30000);
    QVERIFY(!other.isReadingAloud());
    QCOMPARE(other.view()->spokenPage(), -1);
    QCOMPARE(other.readAloudAction()->text(), QStringLiteral("Read aloud"));
    other.hide();  // must not stop the first one
    other.closeBook();
    QVERIFY(reader_->isReadingAloud());
    QVERIFY(engine_->state() != SpeechEngine::State::Stopped);
  }
};

QTEST_MAIN(TstReadAloudPdf)
#include "tst_read_aloud_pdf.moc"
