// Reads a text file aloud with Piper, to try the speech engine by ear:
//   zreader_say <python> <voice.onnx> <text file> [sound device id]
// Type a command and Enter: p pause/resume, n next, b back, + faster, - slower, q quit.

#include "QtAudioOutput.hpp"
#include "SpeechEngine.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QSocketNotifier>
#include <QTextStream>

#include <cstdio>
#include <unistd.h>

using namespace zreader;

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  const QStringList args = app.arguments();
  QTextStream out(stdout);
  if (args.size() < 4 || args.size() > 5) {
    out << "usage: zreader_say <python> <voice.onnx> <text file> [sound device id]\n";
    return 2;
  }
  QFile file(args.at(3));
  if (!file.open(QIODevice::ReadOnly)) {
    out << "cannot read " << args.at(3) << '\n';
    return 2;
  }
  SpeechEngine engine({args.at(1), args.at(2)}, new QtAudioOutput(args.value(4).toUtf8()));
  engine.setSentences(splitSentences(QString::fromUtf8(file.readAll()), TextLayout::Page));
  if (engine.sentences().isEmpty()) {
    out << "nothing to read\n";
    return 2;
  }
  QObject::connect(&engine, &SpeechEngine::sentenceStarted, &app, [&](int index) {
    out << index + 1 << '/' << engine.sentences().size() << "  " << engine.sentences().at(index).spoken << '\n'
        << Qt::flush;
  });
  QObject::connect(&engine, &SpeechEngine::finished, &app, [] { QCoreApplication::exit(0); });
  QObject::connect(&engine, &SpeechEngine::failed, &app, [&](const QString& message) {
    out << message << '\n' << Qt::flush;
    QCoreApplication::exit(1);
  });
  QSocketNotifier keys(STDIN_FILENO, QSocketNotifier::Read);
  QObject::connect(&keys, &QSocketNotifier::activated, &app, [&] {
    char line[64];
    const auto count = ::read(STDIN_FILENO, line, sizeof line);
    if (count <= 0) {
      keys.setEnabled(false);  // no more commands; keep reading
      return;
    }
    switch (line[0]) {
      case 'p':
        engine.state() == SpeechEngine::State::Paused ? engine.resume() : engine.pause();
        break;
      case 'n': engine.next(); break;
      case 'b': engine.previous(); break;
      case '+': engine.setSpeed(engine.speed() + 0.25); break;
      case '-': engine.setSpeed(engine.speed() - 0.25); break;
      case 'q': QCoreApplication::exit(0); break;
      default: break;
    }
  });
  engine.play();
  return app.exec();
}
