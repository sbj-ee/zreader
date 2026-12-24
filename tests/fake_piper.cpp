// Stands in for "python -I -m piper.http_server --host 127.0.0.1 --port N -m voice" in tst_speechengine. The "voice"
// is a JSON file saying how to behave; what was asked of it is appended to <voice>.log, one JSON object per line.

#include <QCoreApplication>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtEndian>

#include <cstdio>

namespace {

QByteArray le(quint32 value, int bytes) {
  QByteArray out(4, '\0');
  qToLittleEndian(value, out.data());
  return out.left(bytes);
}

// The samples are the spoken text, so a test can tell which sentence it was given.
QByteArray wavOf(QByteArray samples) {
  if (samples.size() % 2) {
    samples.append(' ');
  }
  const auto length = static_cast<quint32>(samples.size());
  return "RIFF" + le(36 + length, 4) + "WAVEfmt " + le(16, 4) + le(1, 2) + le(1, 2) + le(22050, 4) + le(44100, 4) +
         le(2, 2) + le(16, 2) + "data" + le(length, 4) + samples;
}

void respond(QTcpSocket* socket, const QByteArray& status, const QByteArray& type, const QByteArray& body) {
  socket->write("HTTP/1.1 " + status + "\r\nContent-Type: " + type +
                "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
  socket->disconnectFromHost();
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  const QStringList args = app.arguments();
  const QString voicePath = args.value(args.lastIndexOf(QStringLiteral("-m")) + 1);
  const quint16 port = args.value(args.indexOf(QStringLiteral("--port")) + 1).toUShort();
  QFile voiceFile(voicePath);
  if (!voiceFile.open(QIODevice::ReadOnly)) {
    return 2;
  }
  const QJsonObject voice = QJsonDocument::fromJson(voiceFile.readAll()).object();
  const QString mode = voice.value(u"mode").toString();
  const auto record = [&voicePath](const QJsonObject& entry) {
    QFile log(voicePath + QStringLiteral(".log"));
    if (log.open(QIODevice::Append)) {
      log.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n');
    }
  };
  record({{QStringLiteral("args"), QJsonArray::fromStringList(args.mid(1))}});
  if (mode == u"broken") {
    std::fputs("Traceback\nValueError: Unable to find voice\n", stderr);
    return 1;
  }

  QTcpServer server;
  if (!server.listen(QHostAddress::LocalHost, port)) {
    return 3;
  }
  QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
    QTcpSocket* socket = server.nextPendingConnection();
    QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket, buffer = QByteArray()]() mutable {
      buffer += socket->readAll();
      const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
      if (headerEnd < 0) {
        return;
      }
      const QByteArray head = buffer.left(headerEnd).toLower();
      qsizetype length = 0;
      for (const QByteArray& line : head.split('\n')) {
        if (line.startsWith("content-length:")) {
          length = line.mid(15).trimmed().toLongLong();
        }
      }
      const QByteArray body = buffer.mid(headerEnd + 4);
      if (body.size() < length) {
        return;
      }
      if (head.startsWith("get /health ")) {
        if (mode != u"mute") {
          respond(socket, "200 OK", "application/json", R"({"status":"healthy"})");
        }
        return;
      }
      const QJsonObject asked = QJsonDocument::fromJson(body).object();
      record(asked);
      const QString text = asked.value(u"text").toString();
      // Like the real server, JSON must be declared.
      if (!head.contains("content-type: application/json") || text.contains(u"FAIL")) {
        respond(socket, "500 INTERNAL SERVER ERROR", "text/plain", "failed");
      } else if (text.contains(u"GARBAGE")) {
        respond(socket, "200 OK", "audio/wav", "not audio");
      } else if (text.contains(u"DIE")) {
        std::fputs("Killed\n", stderr);
        QCoreApplication::exit(1);
      } else {
        respond(socket, "200 OK", "audio/wav", wavOf(text.toUtf8()));
      }
    });
  });
  return app.exec();
}
