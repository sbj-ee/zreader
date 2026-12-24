#include "SpeechEngine.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <algorithm>

namespace zreader {
namespace {

constexpr double kSentencePause = 0.25;  // seconds of silence after a sentence, at normal speed

// The pace the voice was trained for (Piper's length_scale; larger is slower).
double lengthScaleOf(const QString& voice) {
  QFile file(voice + QStringLiteral(".json"));
  if (!file.open(QIODevice::ReadOnly)) {
    return 1.0;
  }
  const QJsonObject inference = QJsonDocument::fromJson(file.readAll()).object().value(u"inference").toObject();
  const double scale = inference.value(u"length_scale").toDouble(1.0);
  return scale > 0 ? scale : 1.0;
}

}  // namespace

SpeechEngine::SpeechEngine(PiperConfig config, AudioOutput* output, QObject* parent)
    : QObject(parent),
      server_(new PiperServer(std::move(config), this)),
      output_(output),
      nam_(new QNetworkAccessManager(this)),
      voiceLengthScale_(lengthScaleOf(server_->config().voice)) {
  output_->setParent(this);
  nam_->setProxy(QNetworkProxy::NoProxy);
  connect(server_, &PiperServer::ready, this, &SpeechEngine::pump);
  connect(server_, &PiperServer::failed, this, &SpeechEngine::fail);
  connect(output_, &AudioOutput::failed, this, &SpeechEngine::fail);
  connect(output_, &AudioOutput::finished, this, [this] {
    if (state_ != State::Playing) {
      return;
    }
    inOutput_ = false;
    if (current_ + 1 >= sentences_.size()) {
      stop();
      emit finished();
    } else {
      jumpTo(current_ + 1);
    }
  });
}

SpeechEngine::~SpeechEngine() {
  abortRequest();
  output_->disconnect(this);
  output_->stop();
  server_->disconnect(this);
  server_->stop();
}

void SpeechEngine::setConfig(PiperConfig config) {
  stop();
  server_->setConfig(std::move(config));
  voiceLengthScale_ = lengthScaleOf(server_->config().voice);
}

void SpeechEngine::setSentences(const QList<Sentence>& sentences) {
  stop();
  sentences_ = sentences;
}

void SpeechEngine::play(int from) {
  if (from < 0 || from >= sentences_.size()) {
    return;
  }
  if (state_ == State::Stopped || state_ == State::Paused) {
    setState(State::Loading);
  }
  jumpTo(from);
}

void SpeechEngine::pause() {
  if (state_ == State::Playing) {
    output_->pause();
    setState(State::Paused);
  } else if (state_ == State::Loading) {
    setState(State::Paused);
  }
}

void SpeechEngine::resume() {
  if (state_ != State::Paused) {
    return;
  }
  if (inOutput_) {
    setState(State::Playing);
    output_->resume();
  } else {
    setState(State::Loading);
    startCurrent();
  }
}

void SpeechEngine::stop() {
  abortRequest();
  dropAudio();
  ready_.clear();
  current_ = -1;
  prefetchFailed_ = -1;
  setState(State::Stopped);
}

void SpeechEngine::next() {
  if (state_ == State::Stopped) {
    return;
  }
  if (current_ + 1 >= sentences_.size()) {
    stop();
    emit finished();
    return;
  }
  jumpTo(current_ + 1);
}

void SpeechEngine::previous() {
  if (state_ != State::Stopped) {
    jumpTo(std::max(0, current_ - 1));
  }
}

void SpeechEngine::setSpeed(double speed) {
  speed = std::clamp(speed, kMinSpeed, kMaxSpeed);
  if (qFuzzyCompare(speed, speed_)) {
    return;
  }
  speed_ = speed;
  abortRequest();
  ready_.clear();
  pump();
}

// Moves to a sentence, keeping the engine playing or paused.
void SpeechEngine::jumpTo(int index) {
  dropAudio();
  current_ = index;
  prefetchFailed_ = -1;
  ready_.removeIf([index](const auto& entry) { return entry.key() != index && entry.key() != index + 1; });
  if (requested_ != index && requested_ != index + 1) {
    abortRequest();
  }
  if (state_ != State::Paused) {
    setState(State::Loading);
    startCurrent();
  } else {
    pump();
  }
}

// Plays the current sentence if it is ready; otherwise it starts when it arrives.
void SpeechEngine::startCurrent() {
  if (state_ == State::Loading && ready_.contains(current_)) {
    const int index = current_;
    inOutput_ = true;
    setState(State::Playing);
    emit sentenceStarted(index);
    // A slot may have moved on.
    if (state_ == State::Playing && current_ == index && ready_.contains(index)) {
      output_->play(ready_.value(index));
    }
  }
  pump();
}

// One request at a time: the current sentence first, then the one after it.
void SpeechEngine::pump() {
  if (state_ == State::Stopped) {
    return;
  }
  if (server_->state() != PiperServer::State::Ready) {
    server_->start();
    return;
  }
  if (reply_) {
    return;
  }
  if (!inOutput_ && !ready_.contains(current_)) {
    request(current_);
  } else if (const int after = current_ + 1;
             after < sentences_.size() && after != prefetchFailed_ && !ready_.contains(after)) {
    request(after);
  }
}

void SpeechEngine::request(int index) {
  QJsonObject body{{QStringLiteral("text"), sentences_.at(index).spoken},
                   {QStringLiteral("length_scale"), voiceLengthScale_ / speed_},
                   {QStringLiteral("sentence_silence"), kSentencePause / speed_}};
  QNetworkRequest post(server_->url(QStringLiteral("/synthesize")));
  post.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
  post.setTransferTimeout(60000);
  requested_ = index;
  reply_ = nam_->post(post, QJsonDocument(body).toJson(QJsonDocument::Compact));
  connect(reply_, &QNetworkReply::finished, this, &SpeechEngine::onSynthesized);
}

void SpeechEngine::onSynthesized() {
  QNetworkReply* reply = reply_;
  const int index = requested_;
  reply_ = nullptr;
  requested_ = -1;
  reply->deleteLater();
  const bool ok = reply->error() == QNetworkReply::NoError;
  const PcmAudio audio = ok ? parseWav(reply->readAll()) : PcmAudio{};
  if (!audio.isValid()) {
    if (index != current_) {
      prefetchFailed_ = index;
    } else {
      fail(ok ? tr("Piper sent audio that zreader cannot play.")
              : tr("Piper could not speak this sentence: %1").arg(reply->errorString()));
    }
    return;
  }
  ready_.insert(index, audio);
  if (index == current_) {
    startCurrent();
  } else {
    pump();
  }
}

void SpeechEngine::abortRequest() {
  requested_ = -1;
  if (QNetworkReply* reply = reply_) {
    reply_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
}

void SpeechEngine::dropAudio() {
  if (inOutput_) {
    inOutput_ = false;
    output_->stop();
  }
}

void SpeechEngine::setState(State state) {
  if (state_ != state) {
    state_ = state;
    emit stateChanged(state);
  }
}

void SpeechEngine::fail(const QString& message) {
  if (state_ == State::Stopped) {
    return;  // nothing was being read; the next play() starts Piper again and reports what goes wrong then
  }
  stop();
  emit failed(message);
}

}  // namespace zreader
