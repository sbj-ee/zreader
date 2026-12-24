#pragma once

// Plays read-aloud audio on the default sound device.

#include "SpeechAudio.hpp"

#include <QBuffer>
#include <QPointer>

class QAudioSink;

namespace zreader {

class QtAudioOutput : public AudioOutput {
  Q_OBJECT
 public:
  // `device` is a QAudioDevice id; empty, or one that is gone, means the default device.
  explicit QtAudioOutput(const QByteArray& device = {}, QObject* parent = nullptr);
  ~QtAudioOutput() override;

  void play(const PcmAudio& audio) override;
  void pause() override;
  void resume() override;
  void stop() override;

 private:
  QByteArray device_;
  QBuffer buffer_;
  QPointer<QAudioSink> sink_;
  quint64 generation_ = 0;
};

}  // namespace zreader
