#include "SpeechSettings.hpp"

#include <QDir>
#include <QSettings>

namespace zreader {
namespace {

QString configured(const QSettings& settings, const QString& key, const char* variable) {
  const QString fromEnvironment = qEnvironmentVariable(variable);
  return fromEnvironment.isEmpty() ? settings.value(key).toString() : fromEnvironment;
}

// The largest voice in the folder: voices grow with their quality.
QString bestVoiceIn(const QString& folder) {
  const QFileInfoList voices =
      QDir(folder).entryInfoList({QStringLiteral("*.onnx")}, QDir::Files | QDir::Readable, QDir::Size);
  return voices.isEmpty() ? folder : voices.first().absoluteFilePath();
}

}  // namespace

PiperConfig piperConfig(const QSettings& settings) {
  const QString home = QDir::homePath() + QStringLiteral("/.local/share/zreader-tts");
  PiperConfig config{configured(settings, QStringLiteral("speech/python"), "ZREADER_PIPER_PYTHON"),
                     configured(settings, QStringLiteral("speech/voice"), "ZREADER_PIPER_VOICE")};
  if (config.python.isEmpty()) {
    config.python = home + QStringLiteral("/venv/bin/python");
  }
  if (config.voice.isEmpty()) {
    config.voice = bestVoiceIn(home + QStringLiteral("/voices"));
  }
  return config;
}

}  // namespace zreader
