#pragma once

#include "ReaderSettings.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace zreader {

// Theme, font, size, line height, margins and the publisher-styles toggle. Changes
// apply live (settingsChanged) and are kept by the main window.
class AppearanceDialog : public QDialog {
  Q_OBJECT
 public:
  explicit AppearanceDialog(const ReaderSettings& settings, QWidget* parent = nullptr);
  ReaderSettings settings() const;
  void setSettings(const ReaderSettings& settings);

 signals:
  void settingsChanged(const zreader::ReaderSettings& settings);

 private:
  void emitChanged();
  QComboBox* theme_;
  QComboBox* font_;
  QSpinBox* size_;
  QDoubleSpinBox* lineHeight_;
  QSpinBox* margin_;
  QCheckBox* publisher_;
  bool updating_ = false;
};

}  // namespace zreader
