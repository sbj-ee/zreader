#include "PiperServer.hpp"

#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QTcpServer>

#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

namespace zreader {
namespace {

constexpr qsizetype kLogKept = 4000;

int freePort() {
  QTcpServer probe;
  return probe.listen(QHostAddress::LocalHost) ? probe.serverPort() : 0;
}

#ifndef Q_OS_LINUX
// Linux has the kernel end Piper with zreader. Elsewhere Piper watches its standard input, a pipe from zreader that
// closes when zreader goes, however it goes.
constexpr char kRunUntilStdinCloses[] =
    "import os, runpy, sys, threading\n"
    "threading.Thread(target=lambda: (sys.stdin.buffer.read(), os._exit(0)), daemon=True).start()\n"
    "runpy.run_module('piper.http_server', run_name='__main__', alter_sys=True)\n";
#endif

}  // namespace

PiperServer::PiperServer(PiperConfig config, QObject* parent)
    : QObject(parent), config_(std::move(config)), nam_(new QNetworkAccessManager(this)) {
  nam_->setProxy(QNetworkProxy::NoProxy);
  poll_.setInterval(100);
  connect(&poll_, &QTimer::timeout, this, &PiperServer::pollHealth);
}

PiperServer::~PiperServer() { stop(); }

QUrl PiperServer::url(const QString& path) const {
  return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(port_).arg(path));
}

qint64 PiperServer::processId() const { return process_ ? process_->processId() : 0; }

void PiperServer::start() {
  if (state_ != State::Stopped) {
    return;
  }
  if (!QFileInfo(config_.python).isExecutable()) {
    fail(tr("Piper's Python was not found: %1").arg(config_.python));
    return;
  }
  const QFileInfo voice(config_.voice);
  if (!voice.isFile()) {
    fail(tr("The voice file was not found: %1").arg(config_.voice));
    return;
  }
  port_ = freePort();
  if (port_ == 0) {
    fail(tr("No local port is free for Piper."));
    return;
  }
  state_ = State::Starting;
  log_.clear();
  process_ = new QProcess(this);
  process_->setProcessChannelMode(QProcess::MergedChannels);
  process_->setWorkingDirectory(voice.absolutePath());
  // Piper must not stay behind if zreader crashes or is killed.
#ifdef Q_OS_LINUX
  process_->setStandardInputFile(QProcess::nullDevice());
  process_->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
  const QStringList run{QStringLiteral("-m"), QStringLiteral("piper.http_server")};
#else
  const QStringList run{QStringLiteral("-c"), QString::fromLatin1(kRunUntilStdinCloses)};
#endif
  QProcess* const process = process_;
  connect(process, &QProcess::readyRead, this, [this, process] {
    log_ += process->readAll();
    log_ = log_.right(kLogKept);
  });
  connect(process, &QProcess::finished, this, [this, process] {
    log_ += process->readAll();
    const QList<QByteArray> lines = log_.trimmed().split('\n');
    fail(tr("Piper stopped: %1").arg(QString::fromUtf8(lines.last().trimmed())));
  });
  connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) {
      fail(tr("Piper could not be started: %1").arg(process->errorString()));
    }
  });
  // -I: Python takes no modules from the voice's folder or from PYTHONPATH.
  process_->start(config_.python, QStringList{QStringLiteral("-I")} + run +
                                      QStringList{QStringLiteral("--host"), QStringLiteral("127.0.0.1"),
                                                  QStringLiteral("--port"), QString::number(port_),
                                                  QStringLiteral("-m"), voice.absoluteFilePath()});
  if (state_ == State::Starting) {
    sinceStart_.start();
    poll_.start();
  }
}

void PiperServer::stop() {
  state_ = State::Stopped;
  poll_.stop();
  if (QNetworkReply* reply = health_) {
    health_ = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  if (QProcess* process = process_) {
    process_ = nullptr;
    process->disconnect(this);
    if (process->state() != QProcess::NotRunning) {
      process->terminate();
      if (!process->waitForFinished(2000)) {
        process->kill();
        process->waitForFinished(2000);
      }
    }
    process->deleteLater();
  }
}

void PiperServer::pollHealth() {
  if (sinceStart_.elapsed() > startTimeoutMs_) {
    fail(tr("Piper did not answer in time."));
    return;
  }
  if (health_) {
    return;
  }
  QNetworkRequest request(url(QStringLiteral("/health")));
  request.setTransferTimeout(2000);
  health_ = nam_->get(request);
  connect(health_, &QNetworkReply::finished, this, [this] {
    QNetworkReply* reply = health_;
    health_ = nullptr;
    reply->deleteLater();
    if (state_ == State::Starting && reply->error() == QNetworkReply::NoError) {
      state_ = State::Ready;
      poll_.stop();
      emit ready();
    }
  });
}

void PiperServer::fail(const QString& message) {
  stop();
  emit failed(message);
}

}  // namespace zreader
