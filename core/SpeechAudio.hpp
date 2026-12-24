#pragma once

// The sound side of read-aloud: the audio a voice returns, and where it is played.

#include <QByteArray>
#include <QObject>
#include <QString>

namespace zreader {

// 16-bit little-endian PCM.
struct PcmAudio {
  int sampleRate = 0;
  int channels = 0;
  QByteArray samples;
  bool isValid() const { return sampleRate > 0 && channels > 0; }
};

// Reads a 16-bit PCM WAV file. Anything else gives an invalid PcmAudio. Audio with no samples is valid.
PcmAudio parseWav(const QByteArray& wav);

// Plays one stretch of audio at a time. QtAudioOutput (audio/) is the real one; tests use their own.
class AudioOutput : public QObject {
  Q_OBJECT
 public:
  using QObject::QObject;

  virtual void play(const PcmAudio& audio) = 0;  // replaces whatever is playing
  virtual void pause() = 0;
  virtual void resume() = 0;
  virtual void stop() = 0;  // no finished() afterwards

 signals:
  void finished();
  void failed(const QString& message);
};

}  // namespace zreader
