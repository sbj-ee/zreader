#pragma once

// Preferences > Read Aloud: where Piper and its voice are, the reading speed, and how to install them. Like the other
// pages it applies as you change it, and it keeps its values in the settings file.

#include <QWidget>

class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSettings;

namespace zreader {

class SpeechForm : public QWidget {
  Q_OBJECT
 public:
  explicit SpeechForm(QSettings* settings, QWidget* parent = nullptr);

  QLineEdit* pythonEdit() const { return python_; }
  QLineEdit* voiceEdit() const { return voice_; }
  QDoubleSpinBox* speedSpin() const { return speed_; }
  QLabel* statusLabel() const { return status_; }
  void setSpeed(double speed);  // changed elsewhere; emits nothing

 signals:
  void piperChanged();  // the Python or the voice
  void speedChanged(double speed);

 private:
  void save(const QString& key, const QString& value);
  void showStatus();

  QSettings* settings_;
  QLineEdit* python_;
  QLineEdit* voice_;
  QDoubleSpinBox* speed_;
  QLabel* status_;
};

}  // namespace zreader
