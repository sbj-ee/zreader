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

AppearanceForm::AppearanceForm(const ReaderSettings& settings, QWidget* parent) : QWidget(parent) {
  auto* form = new QFormLayout;
  theme_ = new QComboBox(this);
  for (const ReaderTheme& t : readerThemes()) {
    theme_->addItem(t.name, t.id);
  }
  form->addRow(tr("Theme"), theme_);

  font_ = new QComboBox(this);
  font_->setMaxVisibleItems(18);
  const QStringList choices = fontChoices();
  for (int i = 0; i < choices.size(); ++i) {
    font_->addItem(choices.at(i), choices.at(i));
    if (i >= 3) {
      font_->setItemData(i, QFont(choices.at(i)), Qt::FontRole);  // each family shown in itself
    }
    if (i == 2) {
      font_->insertSeparator(font_->count());
    }
  }
  font_->setToolTip(tr("The chosen family is used first; other fonts fill in symbols and maths per glyph."));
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

  paged_ = new QCheckBox(tr("Paged reading (turn pages instead of scrolling)"), this);
  paged_->setToolTip(tr("Arrow keys, space, Page Up/Down, Home and End turn pages, and so do a click or a drag in the outer margins; the position is kept either way."));
  form->addRow(QString(), paged_);
  columns_ = new QComboBox(this);
  columns_->addItem(tr("One page"), 1);
  columns_->addItem(tr("Two pages (spread)"), 2);
  form->addRow(tr("Pages on screen"), columns_);
  turnStyle_ = new QComboBox(this);
  turnStyle_->addItem(tr("Curl"), QStringLiteral("curl"));
  turnStyle_->addItem(tr("Slide"), QStringLiteral("slide"));
  turnStyle_->addItem(tr("Fade"), QStringLiteral("fade"));
  turnStyle_->addItem(tr("None"), QStringLiteral("none"));
  turnStyle_->setToolTip(tr("How a page turn looks in paged reading. Curl is the page lifting from its lower outer corner."));
  form->addRow(tr("Page turn"), turnStyle_);
  turnSpeed_ = new QComboBox(this);
  turnSpeed_->addItem(tr("Slow"), QStringLiteral("slow"));
  turnSpeed_->addItem(tr("Normal"), QStringLiteral("normal"));
  turnSpeed_->addItem(tr("Fast"), QStringLiteral("fast"));
  form->addRow(tr("Turn speed"), turnSpeed_);
  reduceMotion_ = new QCheckBox(tr("Reduce motion (a short cross-fade instead of the page turn)"), this);
  form->addRow(QString(), reduceMotion_);

  setLayout(form);

  setSettings(settings);
  connect(theme_, &QComboBox::currentIndexChanged, this, [this] { emitChanged(); });
  connect(font_, &QComboBox::currentIndexChanged, this, [this] { emitChanged(); });
  connect(size_, &QSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(lineHeight_, &QDoubleSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(margin_, &QSpinBox::valueChanged, this, [this] { emitChanged(); });
  connect(publisher_, &QCheckBox::toggled, this, [this] { emitChanged(); });
  connect(paged_, &QCheckBox::toggled, this, [this] {
    columns_->setEnabled(paged_->isChecked());
    turnStyle_->setEnabled(paged_->isChecked());
    turnSpeed_->setEnabled(paged_->isChecked() && turnStyle_->currentData().toString() != QLatin1String("none"));
    reduceMotion_->setEnabled(paged_->isChecked());
    emitChanged();
  });
  connect(columns_, &QComboBox::currentIndexChanged, this, [this] { emitChanged(); });
  connect(turnStyle_, &QComboBox::currentIndexChanged, this, [this] {
    turnSpeed_->setEnabled(turnStyle_->currentData().toString() != QLatin1String("none") && paged_->isChecked());
    emitChanged();
  });
  connect(turnSpeed_, &QComboBox::currentIndexChanged, this, [this] { emitChanged(); });
  connect(reduceMotion_, &QCheckBox::toggled, this, [this] { emitChanged(); });
}

QStringList AppearanceForm::fontChoices() {
  QStringList out = {QStringLiteral("Serif"), QStringLiteral("Sans-serif"), QStringLiteral("Monospace")};
  QStringList fams;
  for (const QString& f : QFontDatabase::families(QFontDatabase::Latin)) {
    if (!QFontDatabase::isFixedPitch(f) && !f.startsWith(QLatin1Char('.')) && !out.contains(f, Qt::CaseInsensitive)) {
      fams << f;
    }
  }
  fams.removeDuplicates();
  fams.sort(Qt::CaseInsensitive);
  out += fams;
  return out;
}

ReaderSettings AppearanceForm::settings() const {
  ReaderSettings s = current_;
  s.themeId = theme_->currentData().toString();
  s.fontFamily = font_->currentData().toString();
  s.fontSize = size_->value();
  s.lineHeight = lineHeight_->value();
  s.margin = margin_->value();
  s.publisherStyles = publisher_->isChecked();
  s.paged = paged_->isChecked();
  s.columns = columns_->currentData().toInt();
  s.turnStyle = turnStyle_->currentData().toString();
  s.turnSpeed = turnSpeed_->currentData().toString();
  s.reduceMotion = reduceMotion_->isChecked();
  s.sanitize();
  return s;
}

void AppearanceForm::setSettings(const ReaderSettings& s) {
  updating_ = true;
  current_ = s;
  theme_->setCurrentIndex(std::max(0, theme_->findData(s.themeId)));
  int fi = font_->findData(s.fontFamily, Qt::UserRole, Qt::MatchFixedString);
  if (fi < 0) {  // a family chosen earlier that is no longer listed: keep it selectable
    font_->addItem(s.fontFamily, s.fontFamily);
    fi = font_->count() - 1;
  }
  font_->setCurrentIndex(fi);
  size_->setValue(s.fontSize);
  lineHeight_->setValue(s.lineHeight);
  margin_->setValue(s.margin);
  publisher_->setChecked(s.publisherStyles);
  paged_->setChecked(s.paged);
  columns_->setCurrentIndex(std::max(0, columns_->findData(s.columns == 2 ? 2 : 1)));
  columns_->setEnabled(s.paged);
  turnStyle_->setCurrentIndex(std::max(0, turnStyle_->findData(s.turnStyle)));
  turnSpeed_->setCurrentIndex(std::max(0, turnSpeed_->findData(s.turnSpeed)));
  reduceMotion_->setChecked(s.reduceMotion);
  turnStyle_->setEnabled(s.paged);
  turnSpeed_->setEnabled(s.paged && s.turnStyle != QLatin1String("none"));
  reduceMotion_->setEnabled(s.paged);
  updating_ = false;
}

void AppearanceForm::emitChanged() {
  if (!updating_) {
    emit settingsChanged(settings());
  }
}

AppearanceDialog::AppearanceDialog(const ReaderSettings& settings, QWidget* parent) : QDialog(parent) {
  setWindowTitle(tr("Appearance"));
  form_ = new AppearanceForm(settings, this);
  auto* layout = new QVBoxLayout(this);
  layout->addWidget(form_);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
  connect(form_, &AppearanceForm::settingsChanged, this, &AppearanceDialog::settingsChanged);
}

}  // namespace zreader
