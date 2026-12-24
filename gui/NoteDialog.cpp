#include "NoteDialog.hpp"

#include "AnnotationExport.hpp"
#include "ReaderTheme.hpp"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>

namespace zreader {

NoteDialog::NoteDialog(const QString& title, const QString& quote, const QString& note, const QString& color,
                       QWidget* parent)
    : QDialog(parent) {
  setObjectName(QStringLiteral("noteDialog"));
  setWindowTitle(title);
  auto* lay = new QVBoxLayout(this);
  if (!quote.isEmpty()) {
    auto* q = new QLabel(this);
    q->setObjectName(QStringLiteral("noteQuote"));
    q->setWordWrap(true);
    QString shown = quote.simplified();
    if (shown.size() > 400) {
      shown = shown.left(400) + QStringLiteral("…");
    }
    q->setText(QStringLiteral("<i>“%1”</i>").arg(shown.toHtmlEscaped()));
    q->setTextFormat(Qt::RichText);
    q->setMaximumWidth(460);
    lay->addWidget(q);
  }
  edit_ = new QPlainTextEdit(this);
  edit_->setObjectName(QStringLiteral("noteEdit"));
  edit_->setPlaceholderText(tr("Write a note…"));
  edit_->setPlainText(note);
  edit_->setMinimumSize(420, 120);
  lay->addWidget(edit_, 1);
  if (!color.isEmpty()) {
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Colour"), this));
    group_ = new QButtonGroup(this);
    group_->setExclusive(true);
    for (const QString& name : annotationColors()) {
      auto* b = new QToolButton(this);
      b->setObjectName(QStringLiteral("color-") + name);
      b->setCheckable(true);
      b->setToolTip(name.left(1).toUpper() + name.mid(1));
      QPixmap pm(18, 18);
      pm.fill(ReaderTheme::swatch(name));
      b->setIcon(QIcon(pm));
      b->setIconSize(QSize(18, 18));
      b->setProperty("colorName", name);
      b->setChecked(name == color);
      group_->addButton(b);
      row->addWidget(b);
      buttons_.append(b);
    }
    row->addStretch(1);
    lay->addLayout(row);
  }
  auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  lay->addWidget(box);
  connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
  auto* sc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this);
  connect(sc, &QShortcut::activated, this, &QDialog::accept);
  edit_->setFocus();
  edit_->moveCursor(QTextCursor::End);
}

QString NoteDialog::note() const { return edit_->toPlainText().trimmed(); }

QString NoteDialog::color() const {
  for (const QToolButton* b : buttons_) {
    if (b->isChecked()) {
      return b->property("colorName").toString();
    }
  }
  return QString();
}

void NoteDialog::setColor(const QString& color) {
  for (QToolButton* b : buttons_) {
    b->setChecked(b->property("colorName").toString() == color);
  }
}

}  // namespace zreader
