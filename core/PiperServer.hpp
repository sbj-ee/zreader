#pragma once

// Runs Piper's HTTP server (piper-tts, GPL-3.0) as a separate program, so the voice is loaded once. zreader neither
// ships nor links Piper. The server has no password, so it is only ever bound to 127.0.0.1: book text stays on this
// computer.

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

namespace zreader {

struct PiperConfig {
  QString python;  // the Python of the environment piper-tts is installed in
  QString voice;   // the voice's .onnx file; its .onnx.json lies next to it
};

class PiperServer : public QObject {
  Q_OBJECT
 public:
  enum class State { Stopped, Starting, Ready };

  explicit PiperServer(PiperConfig config, QObject* parent = nullptr);
  ~PiperServer() override;

  // ready() or failed() follows, unless the server is already running.
  void start();
  void stop();
  State state() const { return state_; }
  QUrl url(const QString& path) const;  // while Ready
  const PiperConfig& config() const { return config_; }
  void setConfig(PiperConfig config) {  // stops
    stop();
    config_ = std::move(config);
  }
  void setStartTimeoutMs(int ms) { startTimeoutMs_ = ms; }
  qint64 processId() const;  // 0 when no process runs

 signals:
  void ready();
  // It could not start, or stopped on its own.
  void failed(const QString& message);

 private:
  void pollHealth();
  void fail(const QString& message);

  PiperConfig config_;
  State state_ = State::Stopped;
  QNetworkAccessManager* nam_;
  QPointer<QProcess> process_;
  QPointer<QNetworkReply> health_;
  QTimer poll_;
  QElapsedTimer sinceStart_;
  QByteArray log_;  // the end of what the server printed, for error messages
  int port_ = 0;
  int startTimeoutMs_ = 60000;
};

}  // namespace zreader
