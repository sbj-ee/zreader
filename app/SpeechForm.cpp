#include "SpeechForm.hpp"

#include "SpeechEngine.hpp"
#include "SpeechSettings.hpp"

#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>

namespace zreader {

SpeechForm::SpeechForm(QSettings* settings, QWidget* parent) : QWidget(parent), settings_(settings) {
  auto* form = new QFormLayout(this);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

  // A path field with a Browse button. Empty means the usual place, shown as the placeholder.
  const auto pathRow = [this, form](const QString& label, const QString& key, const QString& name,
                                    const QString& filter) {
    auto* row = new QWidget(this);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* edit = new QLineEdit(row);
    edit->setObjectName(name);
    edit->setText(settings_->value(key).toString());
    auto* browse = new QPushButton(tr("Browse…"), row);
    layout->addWidget(edit, 1);
    layout->addWidget(browse);
    form->addRow(label, row);
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, key] { save(key, edit->text().trimmed()); });
    connect(browse, &QPushButton::clicked, this, [this, edit, key, label, filter] {
      const QString from = edit->text().isEmpty() ? edit->placeholderText() : edit->text();
      const QString path = QFileDialog::getOpenFileName(this, label, QFileInfo(from).absolutePath(), filter);
      if (!path.isEmpty()) {
        edit->setText(path);
        save(key, path);
      }
    });
    return edit;
  };
  python_ = pathRow(tr("Piper's Python"), QStringLiteral("speech/python"), QStringLiteral("piperPythonEdit"), QString());
  voice_ = pathRow(tr("Voice"), QStringLiteral("speech/voice"), QStringLiteral("piperVoiceEdit"),
                   tr("Piper voices (*.onnx)"));

  speed_ = new QDoubleSpinBox(this);
  speed_->setObjectName(QStringLiteral("speechSpeedSpin"));
  speed_->setRange(SpeechEngine::kMinSpeed, SpeechEngine::kMaxSpeed);
  speed_->setSingleStep(0.25);
  speed_->setSuffix(QStringLiteral("×"));
  speed_->setValue(settings_->value(QStringLiteral("speech/speed"), 1.0).toDouble());
  form->addRow(tr("Speed"), speed_);
  connect(speed_, &QDoubleSpinBox::valueChanged, this, [this](double speed) {
    settings_->setValue(QStringLiteral("speech/speed"), speed);
    emit speedChanged(speed);
  });

  status_ = new QLabel(this);
  status_->setObjectName(QStringLiteral("speechStatusLabel"));
  status_->setWordWrap(true);
  form->addRow(QString(), status_);

  auto* help = new QLabel(
      tr("<p>Read aloud uses <b>Piper</b>, a separate program (GPL-3.0) that runs on this computer. zreader does not "
         "include it, and no book text leaves the computer. To install it and a voice, run in a terminal:</p>"
         "<pre>python3 -m venv ~/.local/share/zreader-tts/venv\n"
         "~/.local/share/zreader-tts/venv/bin/pip install \"piper-tts[http]\"\n"
         "mkdir -p ~/.local/share/zreader-tts/voices\n"
         "~/.local/share/zreader-tts/venv/bin/python -m piper.download_voices \\\n"
         "    --download-dir ~/.local/share/zreader-tts/voices en_US-ryan-high</pre>"
         "<p>If pip finds no suitable onnxruntime, your Python is newer than Piper supports: make the environment with "
         "an older one, for example <tt>python3.14 -m venv</tt> …</p>"
         "<p>Each voice has its own licence (Ryan's is for non-commercial use). Leave the two fields empty to use the "
         "places above; with several voices there, the largest is used.</p>"),
      this);
  help->setObjectName(QStringLiteral("speechHelpLabel"));
  help->setWordWrap(true);
  help->setTextInteractionFlags(Qt::TextSelectableByMouse);
  form->addRow(help);
  showStatus();
}

void SpeechForm::setSpeed(double speed) {
  const QSignalBlocker block(speed_);
  speed_->setValue(speed);
}

void SpeechForm::save(const QString& key, const QString& value) {
  if (settings_->value(key).toString() == value) {
    return;
  }
  value.isEmpty() ? settings_->remove(key) : settings_->setValue(key, value);
  showStatus();
  emit piperChanged();
}

void SpeechForm::showStatus() {
  const PiperConfig used = piperConfig(*settings_);
  PiperConfig usual = used;
  {
    // What an empty field stands for.
    QSettings none(QString(), QSettings::IniFormat);
    usual = piperConfig(none);
  }
  python_->setPlaceholderText(usual.python);
  voice_->setPlaceholderText(usual.voice);

  QStringList lines;
  if (!QFileInfo(used.python).isExecutable()) {
    lines << tr("Piper's Python was not found: %1").arg(used.python);
  }
  if (!QFileInfo(used.voice).isFile()) {
    lines << tr("No voice was found: %1").arg(used.voice);
  }
  if (lines.isEmpty()) {
    lines << tr("Ready. Voice: %1").arg(QFileInfo(used.voice).completeBaseName());
  }
  if (qEnvironmentVariableIsSet("ZREADER_PIPER_PYTHON") || qEnvironmentVariableIsSet("ZREADER_PIPER_VOICE")) {
    lines << tr("The environment variables ZREADER_PIPER_PYTHON and ZREADER_PIPER_VOICE override these fields.");
  }
  status_->setText(lines.join(u'\n'));
}

}  // namespace zreader
