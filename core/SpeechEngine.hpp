#pragma once

// Reads a list of sentences aloud: has Piper synthesize the current one and the next, plays them in order, and says
// which sentence is being spoken so the reader can mark it.

#include "PiperServer.hpp"
#include "SpeechAudio.hpp"
#include "SpeechText.hpp"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;

namespace zreader {

class SpeechEngine : public QObject {
  Q_OBJECT
 public:
  enum class State {
    Stopped,
    Loading,  // waiting for Piper to start or to synthesize the current sentence
    Playing,
    Paused,
  };
  Q_ENUM(State)

  static constexpr double kMinSpeed = 0.5;
  static constexpr double kMaxSpeed = 2.5;

  // The engine takes ownership of `output`.
  SpeechEngine(PiperConfig config, AudioOutput* output, QObject* parent = nullptr);
  ~SpeechEngine() override;

  // Another Piper or voice. Stops, and ends the running Piper; the next play() starts the new one.
  void setConfig(PiperConfig config);
  void setSentences(const QList<Sentence>& sentences);  // stops
  const QList<Sentence>& sentences() const { return sentences_; }
  void play(int from = 0);
  void pause();
  void resume();
  void stop();  // Piper keeps running, so the next play() starts at once
  void next();
  void previous();
  // 1 is the voice's own pace. Takes effect from the next sentence that starts.
  void setSpeed(double speed);
  double speed() const { return speed_; }

  State state() const { return state_; }
  int current() const { return current_; }  // -1 when stopped
  PiperServer* server() const { return server_; }

 signals:
  void stateChanged(zreader::SpeechEngine::State state);
  void sentenceStarted(int index);  // its sound starts now
  void finished();                  // the last sentence has been spoken
  void failed(const QString& message);

 private:
  void jumpTo(int index);
  void startCurrent();
  void pump();
  void request(int index);
  void onSynthesized();
  void abortRequest();
  void dropAudio();
  void setState(State state);
  void fail(const QString& message);

  PiperServer* server_;
  AudioOutput* output_;
  QNetworkAccessManager* nam_;
  QList<Sentence> sentences_;
  QHash<int, PcmAudio> ready_;  // synthesized: the current sentence and the one after it
  QPointer<QNetworkReply> reply_;
  State state_ = State::Stopped;
  int current_ = -1;
  int requested_ = -1;
  int prefetchFailed_ = -1;  // not asked for again until it is the current sentence
  bool inOutput_ = false;    // the output holds the current sentence
  double speed_ = 1.0;
  double voiceLengthScale_ = 1.0;
};

}  // namespace zreader
