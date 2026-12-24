#include "QtAudioOutput.hpp"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>
#include <QTimer>

namespace zreader {

QtAudioOutput::QtAudioOutput(const QByteArray& device, QObject* parent) : AudioOutput(parent), device_(device) {}

QtAudioOutput::~QtAudioOutput() { stop(); }

void QtAudioOutput::play(const PcmAudio& audio) {
  stop();
  if (audio.samples.isEmpty()) {
    // Nothing to hear; still report the end, after this call has returned.
    QTimer::singleShot(0, this, [this, generation = generation_] {
      if (generation == generation_) {
        emit finished();
      }
    });
    return;
  }
  QAudioFormat format;
  format.setSampleRate(audio.sampleRate);
  format.setChannelCount(audio.channels);
  format.setSampleFormat(QAudioFormat::Int16);
  QAudioDevice device = QMediaDevices::defaultAudioOutput();
  for (const QAudioDevice& candidate : QMediaDevices::audioOutputs()) {
    if (candidate.id() == device_) {
      device = candidate;
    }
  }
  if (device.isNull()) {
    emit failed(tr("No sound output device was found."));
    return;
  }
  buffer_.setData(audio.samples);
  buffer_.open(QIODevice::ReadOnly);
  sink_ = new QAudioSink(device, format, this);
  // Queued: the sink must not be torn down from inside its own signal.
  connect(
      sink_, &QAudioSink::stateChanged, this,
      [this, sink = sink_.data()](QAudio::State state) {
        if (sink != sink_) {
          return;  // an earlier sentence's sink
        }
        if (state == QAudio::IdleState && buffer_.atEnd()) {
          stop();
          emit finished();
        } else if (state == QAudio::StoppedState && sink->error() != QAudio::NoError) {
          stop();
          emit failed(tr("The sound could not be played."));
        }
      },
      Qt::QueuedConnection);
  sink_->start(&buffer_);
  if (sink_ && sink_->error() == QAudio::OpenError) {
    stop();
    emit failed(tr("The sound device could not be opened."));
  }
}

void QtAudioOutput::pause() {
  if (sink_) {
    sink_->suspend();
  }
}

void QtAudioOutput::resume() {
  if (sink_) {
    sink_->resume();
  }
}

void QtAudioOutput::stop() {
  ++generation_;  // cancels a pending report of the end of an empty sentence
  if (QAudioSink* sink = sink_) {
    sink_ = nullptr;
    sink->disconnect(this);
    sink->stop();
    sink->deleteLater();
  }
  buffer_.close();
}

}  // namespace zreader
