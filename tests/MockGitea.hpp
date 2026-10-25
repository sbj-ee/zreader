#pragma once
// A tiny local stand-in for the Gitea release server, for the updater tests and screenshots: HTTP/1.1 on 127.0.0.1,
// one response per connection. Routes are paths ("/api/v1/repos/stevebj/zreader-releases/releases/latest",
// "/stevebj/zreader-releases/releases/download/v0.2.0/SHA256SUMS"). With `requireToken` set, any request without
// "Authorization: token <it>" gets a 404, like a private Gitea repository. Nothing here touches the real network.
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <map>

class MockGitea : public QObject {
 public:
  struct Route {
    int status = 200;
    QByteArray body;
    QList<QPair<QByteArray, QByteArray>> headers;
    bool hang = false;           // accept and never answer (timeouts)
    int bytesPerTick = 0;        // > 0: send the body in pieces of this size, one per tick (a slow download)
    int tickMs = 20;
  };
  std::map<QString, Route> routes;
  QStringList requests;                // paths, in order
  QList<QByteArray> authorizations;    // the Authorization header of each request ("" when none)
  QByteArray lastUserAgent;
  QString requireToken;
  QTcpServer server;

  MockGitea() {
    server.listen(QHostAddress::LocalHost);
    connect(&server, &QTcpServer::newConnection, this, [this] {
      while (QTcpSocket* s = server.nextPendingConnection()) {
        auto* buf = new QByteArray;
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QObject::destroyed, [buf] { delete buf; });
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf] {
          buf->append(s->readAll());
          if (!buf->contains("\r\n\r\n")) {
            return;
          }
          QByteArray request = *buf;
          buf->clear();
          handle(s, request);
        });
      }
    });
  }
  QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
  QString url(const QString& path) const { return base() + path; }
  int requestCount(const QString& path) const { return int(requests.count(path)); }

  static QString latestPath() { return QStringLiteral("/api/v1/repos/stevebj/zreader-releases/releases/latest"); }
  static QString downloadPath(const QString& tag, const QString& name) {
    return QStringLiteral("/stevebj/zreader-releases/releases/download/%1/%2").arg(tag, name);
  }

 private:
  void handle(QTcpSocket* s, const QByteArray& req) {
    const QList<QByteArray> lines = req.split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    const QString path = QString::fromLatin1(first.value(1));
    requests << path;
    QByteArray auth;
    for (const QByteArray& l : lines) {
      const QByteArray low = l.toLower();
      if (low.startsWith("user-agent:")) {
        lastUserAgent = l.mid(11).trimmed();
      } else if (low.startsWith("authorization:")) {
        auth = l.mid(14).trimmed();
      }
    }
    authorizations << auth;
    Route r;
    if (auto it = routes.find(path); it != routes.end()) {
      r = it->second;
    } else {
      r.status = 404;
      r.body = R"({"message":"not found"})";
    }
    if (!requireToken.isEmpty() && auth != QByteArray("token ") + requireToken.toUtf8()) {
      r.status = 404;
      r.body = R"({"message":"not found"})";
      r.bytesPerTick = 0;
      r.hang = false;
    }
    if (r.hang) {
      return;
    }
    QByteArray head = "HTTP/1.1 " + QByteArray::number(r.status) + (r.status == 200 ? " OK" : " Error") + "\r\n";
    head += "Content-Length: " + QByteArray::number(r.body.size()) + "\r\nConnection: close\r\n";
    for (const auto& h : r.headers) {
      head += h.first + ": " + h.second + "\r\n";
    }
    head += "\r\n";
    if (r.bytesPerTick <= 0) {
      s->write(head + r.body);
      s->disconnectFromHost();
      return;
    }
    s->write(head);
    auto* offset = new qsizetype(0);
    auto* timer = new QTimer(s);
    connect(s, &QObject::destroyed, [offset] { delete offset; });
    connect(timer, &QTimer::timeout, s, [s, timer, offset, r] {
      if (*offset >= r.body.size()) {
        timer->stop();
        s->disconnectFromHost();
        return;
      }
      s->write(r.body.mid(*offset, r.bytesPerTick));
      *offset += r.bytesPerTick;
    });
    timer->start(r.tickMs);
  }
};
