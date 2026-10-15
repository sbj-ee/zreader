#pragma once

#include "ReaderSettings.hpp"

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace zreader {

// Theme, font family and size, line height, margins, the publisher-styles toggle and paged reading
// (one or two pages per spread). Changes apply live (settingsChanged) and are kept by the main window.
class AppearanceDialog : public QDialog {
  Q_OBJECT
 public:
  explicit AppearanceDialog(const ReaderSettings& settings, QWidget* parent = nullptr);
  ReaderSettings settings() const;
  void setSettings(const ReaderSettings& settings);

  // The font choices: Serif, Sans-serif, Monospace, then the installed proportional families.
  static QStringList fontChoices();
  QComboBox* fontCombo() const { return font_; }
  QSpinBox* sizeSpin() const { return size_; }
  QCheckBox* pagedCheck() const { return paged_; }
  QComboBox* columnsCombo() const { return columns_; }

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
  QCheckBox* paged_;
  QComboBox* columns_;
  ReaderSettings current_;  // fields the dialog does not edit are kept as they were
  bool updating_ = false;
};

}  // namespace zreader
