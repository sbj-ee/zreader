#include "AppearanceDialog.hpp"

#include "ReaderTheme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QSpinBox>
#include <QVBoxLayout>

namespace zreader {

AppearanceDialog::AppearanceDialog(const ReaderSettings& settings, QWidget* parent) : QDialog(parent) {
  setWindowTitle(tr("Appearance"));
  auto* form = new QFormLayout;
  theme_ = new QComboBox(this);
  for (const ReaderTheme& t : readerThemes()) {
    theme_->addItem(t.name, t.id);
  }
  form->addRow(tr("Theme"), theme_);

  font_ = new QComboBox(this);
  font_->setEditable(true);
  font_->addItems({QStringLiteral("Serif"), QStringLiteral("Sans-serif"), QStringLiteral("Monospace")});
  font_->insertSeparator(font_->count());
  font_->addItems(QFontDatabase::families());
  font_->setInsertPolicy(QComboBox::NoInsert);
  form->addRow(tr("Font"), font_);

  size_ = new QSpinBox(this);
  size_->setRange(8, 64);
  size_->setSuffix(tr(" px"));
  form->addRow(tr("Text size"), size_);

  lineHeight_ = new QDoubleSpinBox(this);
  lineHeight_->setRange(1.0, 3.0);
  lineHeight_->setSingleStep(0.1);
  lineHeight_->setDecimals(2);
  form->addRow(tr("Line height"), lineHeight_);

  margin_ = new QSpinBox(this);
  margin_->setRange(0, 30);
  margin_->setSuffix(tr(" % of width"));
  form->addRow(tr("Side margins"), margin_);

  publisher_ = new QCheckBox(tr("Use the book's own fonts and styles"), this);
  form->addRow(QString(), publisher_);

  auto* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);

  setSettings(settings);
  connect(theme_, &QComboBox::currentIndexChanged, this, [this] { emitChanged(); });
  connect(font_, &QComboBox::currentTextChanged, this, [this] { emitChanged(); });
  connect(size_, &QSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(lineHeight_, &QDoubleSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(margin_, &QSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(publisher_, &QCheckBox::toggled, this, [this] { emitChanged(); });
}

ReaderSettings AppearanceDialog::settings() const {
  ReaderSettings s;
  s.themeId = theme_->currentData().toString();
  s.fontFamily = font_->currentText();
  s.fontSize = size_->value();
  s.lineHeight = lineHeight_->value();
  s.margin = margin_->value();
  s.publisherStyles = publisher_->isChecked();
  s.sanitize();
  return s;
}

void AppearanceDialog::setSettings(const ReaderSettings& s) {
  updating_ = true;
  theme_->setCurrentIndex(std::max(0, theme_->findData(s.themeId)));
  font_->setCurrentText(s.fontFamily);
  size_->setValue(s.fontSize);
  lineHeight_->setValue(s.lineHeight);
  margin_->setValue(s.margin);
  publisher_->setChecked(s.publisherStyles);
  updating_ = false;
}

void AppearanceDialog::emitChanged() {
  if (!updating_) {
    emit settingsChanged(settings());
  }
}

}  // namespace zreader
