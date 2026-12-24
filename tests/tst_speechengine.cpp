#include "PiperServer.hpp"
#include "SpeechAudio.hpp"
#include "SpeechEngine.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cerrno>
#include <csignal>

using namespace zreader;

namespace {

// Records what it is asked to do; the test says when a sentence has been heard.
class FakeOutput : public AudioOutput {
 public:
  QStringList played;
  int pauses = 0;
  int resumes = 0;
  bool active = false;

  void play(const PcmAudio& audio) override {
    played << QString::fromUtf8(audio.samples).trimmed();
    active = true;
  }
  void pause() override { ++pauses; }
  void resume() override { ++resumes; }
  void stop() override { active = false; }
  void end() {
    active = false;
    emit finished();
  }
};

QList<Sentence> sentences(const QStringList& texts) {
  QList<Sentence> out;
  for (const QString& text : texts) {
    out.append({0, text.size(), text});
  }
  return out;
}

}  // namespace

class TstSpeechEngine : public QObject {
  Q_OBJECT

  QTemporaryDir dir_;
  int voices_ = 0;

  PiperConfig voice(const QString& mode = QString(), double lengthScale = 1.0) {
    const QString path = dir_.filePath(QStringLiteral("voice%1.onnx").arg(++voices_));
    write(path, QJsonDocument(QJsonObject{{QStringLiteral("mode"), mode}}).toJson());
    const QJsonObject inference{{QStringLiteral("length_scale"), lengthScale}};
    write(path + QStringLiteral(".json"), QJsonDocument(QJsonObject{{QStringLiteral("inference"), inference}}).toJson());
    return {QStringLiteral(ZREADER_FAKE_PIPER), path};
  }

  static void write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  // What the stand-in was asked to synthesize.
  static QList<QJsonObject> requests(const PiperConfig& config) {
    QList<QJsonObject> out;
    QFile file(config.voice + QStringLiteral(".log"));
    if (file.open(QIODevice::ReadOnly)) {
      while (!file.atEnd()) {
        const QJsonObject entry = QJsonDocument::fromJson(file.readLine()).object();
        if (entry.contains(u"text")) {
          out << entry;
        }
      }
    }
    return out;
  }

  static QStringList asked(const PiperConfig& config) {
    QStringList out;
    for (const QJsonObject& entry : requests(config)) {
      out << entry.value(u"text").toString();
    }
    return out;
  }

 private slots:
  void readsWav() {
    const QByteArray wav = QByteArray::fromHex(
        "52494646" "28000000" "57415645" "666d7420" "10000000" "0100" "0100" "22560000" "44ac0000" "0200" "1000"
        "64617461" "04000000" "01000200");
    const PcmAudio audio = parseWav(wav);
    QVERIFY(audio.isValid());
    QCOMPARE(audio.sampleRate, 22050);
    QCOMPARE(audio.channels, 1);
    QCOMPARE(audio.samples, QByteArray::fromHex("01000200"));
    QVERIFY(!parseWav(QByteArray()).isValid());
    QVERIFY(!parseWav("not audio").isValid());
    QVERIFY(!parseWav(wav.left(wav.size() - 1)).isValid());  // cut short
  }

  void startsPiperOnThisComputerOnly() {
    const PiperConfig config = voice();
    PiperServer server(config);
    QSignalSpy ready(&server, &PiperServer::ready);
    server.start();
    QTRY_COMPARE(ready.size(), 1);
    QCOMPARE(server.url(QStringLiteral("/health")).host(), QStringLiteral("127.0.0.1"));
    QFile log(config.voice + QStringLiteral(".log"));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QJsonArray args = QJsonDocument::fromJson(log.readLine()).object().value(u"args").toArray();
    QCOMPARE(args.at(0).toString(), QStringLiteral("-I"));
#ifdef Q_OS_LINUX
    QCOMPARE(args.at(2).toString(), QStringLiteral("piper.http_server"));
#else
    // Run through the few lines that end Piper when zreader goes.
    QVERIFY(args.at(2).toString().contains(u"run_module('piper.http_server'"));
#endif
    QCOMPARE(args.at(3).toString(), QStringLiteral("--host"));
    QCOMPARE(args.at(4).toString(), QStringLiteral("127.0.0.1"));

    const auto pid = static_cast<pid_t>(server.processId());
    QVERIFY(pid > 0);
    server.stop();
    QCOMPARE(::kill(pid, 0), -1);  // gone and reaped
    QCOMPARE(errno, ESRCH);
  }

  void reportsWhatStopsPiperStarting_data() {
    QTest::addColumn<QString>("python");
    QTest::addColumn<QString>("mode");
    QTest::addColumn<bool>("missingVoice");
    QTest::addColumn<QString>("message");
    const QString fake = QStringLiteral(ZREADER_FAKE_PIPER);
    QTest::newRow("no python") << "/nonexistent/python" << "" << false << "Python was not found";
    QTest::newRow("no voice") << fake << "" << true << "voice file was not found";
    QTest::newRow("exits") << fake << "broken" << false << "Unable to find voice";
    QTest::newRow("never answers") << fake << "mute" << false << "did not answer";
  }

  void reportsWhatStopsPiperStarting() {
    QFETCH(QString, python);
    QFETCH(QString, mode);
    QFETCH(bool, missingVoice);
    QFETCH(QString, message);
    PiperConfig config = voice(mode);
    config.python = python;
    if (missingVoice) {
      config.voice += QStringLiteral(".missing");
    }
    auto* output = new FakeOutput;
    SpeechEngine engine(config, output);
    engine.server()->setStartTimeoutMs(1500);
    QSignalSpy failed(&engine, &SpeechEngine::failed);
    engine.setSentences(sentences({QStringLiteral("One.")}));
    engine.play();
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY2(failed.at(0).at(0).toString().contains(message), qPrintable(failed.at(0).at(0).toString()));
    QCOMPARE(engine.state(), SpeechEngine::State::Stopped);
    QCOMPARE(engine.server()->state(), PiperServer::State::Stopped);
  }

  void readsInOrderOneSentenceAhead() {
    const PiperConfig config = voice(QString(), 1.5);
    auto* output = new FakeOutput;
    SpeechEngine engine(config, output);
    QSignalSpy started(&engine, &SpeechEngine::sentenceStarted);
    QSignalSpy finished(&engine, &SpeechEngine::finished);
    engine.setSentences(sentences({QStringLiteral("One."), QStringLiteral("Two."), QStringLiteral("Three.")}));
    engine.play();
    QCOMPARE(engine.state(), SpeechEngine::State::Loading);
    QTRY_COMPARE(output->played, QStringList{QStringLiteral("One.")});
    QTRY_COMPARE(asked(config), (QStringList{"One.", "Two."}));
    QTest::qWait(150);
    QCOMPARE(asked(config).size(), 2);  // not the whole chapter

    output->end();
    QTRY_COMPARE(output->played, (QStringList{"One.", "Two."}));
    output->end();
    QTRY_COMPARE(output->played, (QStringList{"One.", "Two.", "Three."}));
    QCOMPARE(finished.size(), 0);
    output->end();
    QCOMPARE(finished.size(), 1);
    QCOMPARE(engine.state(), SpeechEngine::State::Stopped);
    QCOMPARE(engine.current(), -1);
    QCOMPARE(started.size(), 3);
    QCOMPARE(started.at(2).at(0).toInt(), 2);
    QCOMPARE(asked(config), (QStringList{"One.", "Two.", "Three."}));
    // The voice's own pace.
    QCOMPARE(requests(config).at(0).value(u"length_scale").toDouble(), 1.5);
  }

  void pausesAndResumes() {
    auto* output = new FakeOutput;
    SpeechEngine engine(voice(), output);
    engine.setSentences(sentences({QStringLiteral("One."), QStringLiteral("Two.")}));
    engine.play();
    engine.pause();  // while Piper is still starting
    QCOMPARE(engine.state(), SpeechEngine::State::Paused);
    QTRY_COMPARE(engine.server()->state(), PiperServer::State::Ready);
    QTest::qWait(200);
    QVERIFY(output->played.isEmpty());
    engine.resume();
    QTRY_COMPARE(output->played, QStringList{QStringLiteral("One.")});

    engine.pause();
    QCOMPARE(output->pauses, 1);
    engine.resume();
    QCOMPARE(output->resumes, 1);
    QCOMPARE(engine.state(), SpeechEngine::State::Playing);
    QCOMPARE(output->played.size(), 1);  // carried on, not started over
  }

  void skipsForwardAndBack() {
    auto* output = new FakeOutput;
    SpeechEngine engine(voice(), output);
    QSignalSpy finished(&engine, &SpeechEngine::finished);
    engine.setSentences(sentences({QStringLiteral("One."), QStringLiteral("Two."), QStringLiteral("Three.")}));
    engine.next();  // nothing while stopped
    QCOMPARE(engine.state(), SpeechEngine::State::Stopped);
    engine.play(1);
    QTRY_COMPARE(output->played, QStringList{QStringLiteral("Two.")});
    engine.next();
    QTRY_COMPARE(output->played.last(), QStringLiteral("Three."));
    engine.previous();
    QTRY_COMPARE(output->played.last(), QStringLiteral("Two."));
    engine.previous();
    engine.previous();  // stays on the first
    QCOMPARE(engine.current(), 0);
    QTRY_COMPARE(output->played.last(), QStringLiteral("One."));

    engine.pause();
    const qsizetype heard = output->played.size();
    engine.next();
    QCOMPARE(engine.state(), SpeechEngine::State::Paused);
    QCOMPARE(engine.current(), 1);
    QTest::qWait(150);
    QCOMPARE(output->played.size(), heard);
    engine.resume();
    QTRY_COMPARE(output->played.last(), QStringLiteral("Two."));

    engine.next();
    engine.next();  // past the last one
    QCOMPARE(finished.size(), 1);
    QCOMPARE(engine.state(), SpeechEngine::State::Stopped);
    QVERIFY(!output->active);
  }

  void changesSpeed() {
    const PiperConfig config = voice();
    auto* output = new FakeOutput;
    SpeechEngine engine(config, output);
    engine.setSentences(sentences({QStringLiteral("One."), QStringLiteral("Two.")}));
    engine.play();
    QTRY_COMPARE(asked(config).size(), 2);
    engine.setSpeed(2.0);  // the sentence made ahead is made again
    QTRY_COMPARE(asked(config).size(), 3);
    QCOMPARE(requests(config).at(2).value(u"text").toString(), QStringLiteral("Two."));
    QCOMPARE(requests(config).at(2).value(u"length_scale").toDouble(), 0.5);
    engine.setSpeed(100);
    QCOMPARE(engine.speed(), SpeechEngine::kMaxSpeed);
  }

  void reportsASentenceThatCannotBeSpoken_data() {
    QTest::addColumn<QString>("second");
    QTest::addColumn<QString>("message");
    QTest::newRow("server error") << "FAIL." << "could not speak";
    QTest::newRow("not audio") << "GARBAGE." << "cannot play";
    QTest::newRow("Piper dies") << "DIE." << "Piper stopped: Killed";
  }

  void reportsASentenceThatCannotBeSpoken() {
    QFETCH(QString, second);
    QFETCH(QString, message);
    auto* output = new FakeOutput;
    SpeechEngine engine(voice(), output);
    QSignalSpy failed(&engine, &SpeechEngine::failed);
    engine.setSentences(sentences({QStringLiteral("One."), second}));
    engine.play();
    QTRY_COMPARE(output->played, QStringList{QStringLiteral("One.")});
    QTest::qWait(300);
    if (!second.startsWith(u"DIE")) {
      QCOMPARE(failed.size(), 0);  // the first sentence is still being heard
      output->end();
    }
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY2(failed.at(0).at(0).toString().contains(message), qPrintable(failed.at(0).at(0).toString()));
    QCOMPARE(engine.state(), SpeechEngine::State::Stopped);

    // Reading can start again.
    engine.play(0);
    QTRY_COMPARE(output->played.size(), 2);
    QCOMPARE(output->played.last(), QStringLiteral("One."));
  }

  void stopsPiperWhenDestroyed() {
    pid_t pid = 0;
    {
      auto* output = new FakeOutput;
      SpeechEngine engine(voice(), output);
      engine.setSentences(sentences({QStringLiteral("One.")}));
      engine.play();
      QTRY_COMPARE(output->played.size(), 1);
      pid = static_cast<pid_t>(engine.server()->processId());
    }
    QVERIFY(pid > 0);
    QCOMPARE(::kill(pid, 0), -1);
  }
};

QTEST_GUILESS_MAIN(TstSpeechEngine)
#include "tst_speechengine.moc"
