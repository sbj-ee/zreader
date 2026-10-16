#pragma once

#include "ReaderSettings.hpp"

#include <QDialog>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace zreader {

// The reading-appearance controls: theme, font family and size, line height, margins, the publisher-styles
// toggle and paged reading (one or two pages per spread). Used by the Appearance dialog and by the Reading tab
// of Preferences. Changes apply live (settingsChanged).
class AppearanceForm : public QWidget {
  Q_OBJECT
 public:
  explicit AppearanceForm(const ReaderSettings& settings, QWidget* parent = nullptr);
  ReaderSettings settings() const;
  void setSettings(const ReaderSettings& settings);

  // The font choices: Serif, Sans-serif, Monospace, then the installed proportional families.
  static QStringList fontChoices();
  QComboBox* themeCombo() const { return theme_; }
  QComboBox* fontCombo() const { return font_; }
  QSpinBox* sizeSpin() const { return size_; }
  QCheckBox* pagedCheck() const { return paged_; }
  QComboBox* columnsCombo() const { return columns_; }
  QComboBox* turnStyleCombo() const { return turnStyle_; }
  QComboBox* turnSpeedCombo() const { return turnSpeed_; }
  QCheckBox* reduceMotionCheck() const { return reduceMotion_; }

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
  QComboBox* turnStyle_;
  QComboBox* turnSpeed_;
  QCheckBox* reduceMotion_;
  ReaderSettings current_;  // fields the dialog does not edit are kept as they were
  bool updating_ = false;
};

// The same controls in a dialog of their own (View > Appearance, Ctrl+Shift+A).
class AppearanceDialog : public QDialog {
  Q_OBJECT
 public:
  explicit AppearanceDialog(const ReaderSettings& settings, QWidget* parent = nullptr);
  ReaderSettings settings() const { return form_->settings(); }
  void setSettings(const ReaderSettings& settings) { form_->setSettings(settings); }
  static QStringList fontChoices() { return AppearanceForm::fontChoices(); }
  QComboBox* fontCombo() const { return form_->fontCombo(); }
  QSpinBox* sizeSpin() const { return form_->sizeSpin(); }
  QCheckBox* pagedCheck() const { return form_->pagedCheck(); }
  QComboBox* columnsCombo() const { return form_->columnsCombo(); }
 signals:
  void settingsChanged(const zreader::ReaderSettings& settings);

 private:
  AppearanceForm* form_;
};

}  // namespace zreader
