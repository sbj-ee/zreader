#include "MetadataDialog.hpp"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace zreader {

namespace {
QStringList splitTags(const QString& text) {
  QStringList out;
  for (const QString& t : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
    const QString n = t.simplified();
    if (!n.isEmpty() && !out.contains(n, Qt::CaseInsensitive)) {
      out << n;
    }
  }
  return out;
}
bool dialogsOn() { return !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS"); }
}  // namespace

MetadataDialog::MetadataDialog(Library* library, const QList<qint64>& bookIds, QWidget* parent)
    : QDialog(parent), lib_(library), ids_(bookIds) {
  setObjectName(QStringLiteral("metadataDialog"));
  if (isBulk()) {
    setWindowTitle(tr("Edit Metadata — %n books", nullptr, int(ids_.size())));
    buildBulk();
  } else {
    setWindowTitle(tr("Edit Metadata"));
    buildSingle();
    loadSingle();
  }
}

void MetadataDialog::buildSingle() {
  auto* outer = new QVBoxLayout(this);
  auto* top = new QHBoxLayout;
  outer->addLayout(top);

  auto* form = new QFormLayout;
  auto addRow = [&](const QString& label, const QString& key, QWidget* w) {
    auto* l = new QLabel(label, this);
    markedLabels_.append({l, key});
    form->addRow(l, w);
  };
  title_ = new QLineEdit(this);
  title_->setObjectName(QStringLiteral("metaTitle"));
  addRow(tr("Title"), QStringLiteral("title"), title_);
  author_ = new QLineEdit(this);
  author_->setObjectName(QStringLiteral("metaAuthor"));
  author_->setPlaceholderText(tr("One author, or several separated by ;"));
  addRow(tr("Author(s)"), QStringLiteral("author"), author_);
  auto* seriesRow = new QWidget(this);
  auto* sr = new QHBoxLayout(seriesRow);
  sr->setContentsMargins(0, 0, 0, 0);
  series_ = new QLineEdit(seriesRow);
  series_->setObjectName(QStringLiteral("metaSeries"));
  seriesIndex_ = new QDoubleSpinBox(seriesRow);
  seriesIndex_->setObjectName(QStringLiteral("metaSeriesIndex"));
  seriesIndex_->setDecimals(2);
  seriesIndex_->setRange(0.0, 9999.0);
  seriesIndex_->setSpecialValueText(tr("no number"));
  seriesIndex_->setPrefix(tr("#"));
  seriesIndex_->setValue(0.0);  // 0 = none
  sr->addWidget(series_, 1);
  sr->addWidget(seriesIndex_);
  addRow(tr("Series"), QStringLiteral("series"), seriesRow);
  language_ = new QLineEdit(this);
  language_->setObjectName(QStringLiteral("metaLanguage"));
  language_->setPlaceholderText(tr("e.g. en, de, fr"));
  addRow(tr("Language"), QStringLiteral("language"), language_);
  description_ = new QPlainTextEdit(this);
  description_->setObjectName(QStringLiteral("metaDescription"));
  description_->setMinimumHeight(110);
  addRow(tr("Description"), QStringLiteral("description"), description_);
  tags_ = new QLineEdit(this);
  tags_->setObjectName(QStringLiteral("metaTags"));
  tags_->setPlaceholderText(tr("Comma-separated, e.g. to-read, physics"));
  form->addRow(tr("Tags"), tags_);
  shelves_ = new QListWidget(this);
  shelves_->setObjectName(QStringLiteral("metaShelves"));
  shelves_->setMaximumHeight(72);
  form->addRow(tr("Shelves"), shelves_);
  top->addLayout(form, 1);

  auto* coverBox = new QVBoxLayout;
  cover_ = new QLabel(this);
  cover_->setObjectName(QStringLiteral("metaCover"));
  cover_->setFixedSize(150, 225);
  cover_->setAlignment(Qt::AlignCenter);
  cover_->setFrameShape(QFrame::StyledPanel);
  chooseCover_ = new QPushButton(tr("Choose Image…"), this);
  chooseCover_->setObjectName(QStringLiteral("metaChooseCover"));
  useBookCover_ = new QPushButton(tr("Use Book's Cover"), this);
  useBookCover_->setObjectName(QStringLiteral("metaUseBookCover"));
  useBookCover_->setToolTip(tr("Go back to the cover inside the ePub (or the generated tile when it has none)"));
  coverBox->addWidget(cover_);
  coverBox->addWidget(chooseCover_);
  coverBox->addWidget(useBookCover_);
  coverBox->addStretch(1);
  top->addLayout(coverBox);

  editedNote_ = new QLabel(this);
  editedNote_->setObjectName(QStringLiteral("metaEditedNote"));
  editedNote_->setWordWrap(true);
  outer->addWidget(editedNote_);

  buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  reset_ = buttons_->addButton(tr("Reset to Book's Own Metadata"), QDialogButtonBox::ResetRole);
  reset_->setObjectName(QStringLiteral("metaReset"));
  reset_->setToolTip(tr("Put back the title, authors, series, language, description and cover the ePub itself has. "
                        "Tags and shelves are kept."));
  outer->addWidget(buttons_);
  connect(buttons_, &QDialogButtonBox::accepted, this, &MetadataDialog::accept);
  connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(reset_, &QPushButton::clicked, this, &MetadataDialog::resetToBooksOwnMetadata);
  connect(chooseCover_, &QPushButton::clicked, this, [this] {
    const QString f = QFileDialog::getOpenFileName(this, tr("Choose a cover image"), QString(),
                                                   tr("Images (*.png *.jpg *.jpeg *.gif *.bmp *.webp);;All files (*)"));
    if (!f.isEmpty() && !chooseCoverFile(f) && dialogsOn()) {
      QMessageBox::warning(this, tr("Cover"), tr("That file is not an image zreader can read."));
    }
  });
  connect(useBookCover_, &QPushButton::clicked, this, &MetadataDialog::useBooksOwnCover);
  for (QLineEdit* e : {title_, author_, series_, language_}) {
    connect(e, &QLineEdit::textChanged, this, &MetadataDialog::refreshMarkers);
  }
  connect(seriesIndex_, &QDoubleSpinBox::valueChanged, this, [this] { refreshMarkers(); });
  connect(description_, &QPlainTextEdit::textChanged, this, &MetadataDialog::refreshMarkers);
  resize(720, 560);
}

void MetadataDialog::loadSingle() {
  const auto b = lib_->book(ids_.first());
  if (!b) {
    return;
  }
  original_ = lib_->originalMetadata(b->id).value_or(Library::metadataOf(*b));
  title_->setText(b->title);
  author_->setText(b->author);
  series_->setText(b->series);
  seriesIndex_->setValue(b->seriesIndex.value_or(0.0));
  language_->setText(b->language);
  description_->setPlainText(b->description);
  QStringList tags;
  QStringList shelfNames;
  for (const Collection& c : lib_->collectionsForBook(b->id)) {
    (c.kind == CollectionKind::Tag ? tags : shelfNames) << c.name;
  }
  tags_->setText(tags.join(QStringLiteral(", ")));
  for (const Collection& c : lib_->collections()) {
    if (c.kind != CollectionKind::Shelf) {
      continue;
    }
    auto* it = new QListWidgetItem(c.name, shelves_);
    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
    it->setCheckState(shelfNames.contains(c.name) ? Qt::Checked : Qt::Unchecked);
    it->setData(Qt::UserRole, c.id);
  }
  if (shelves_->count() == 0) {
    shelves_->setEnabled(false);
    shelves_->setToolTip(tr("No shelves yet: create one from the sidebar."));
  }
  showCover(lib_->cover(b->id));
  refreshMarkers();
}

void MetadataDialog::showCover(const QByteArray& bytes) {
  QPixmap pm;
  if (!bytes.isEmpty() && pm.loadFromData(bytes)) {
    cover_->setPixmap(pm.scaled(cover_->size() - QSize(6, 6), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  } else {
    cover_->setText(tr("no cover"));
  }
}

BookMetadata MetadataDialog::fieldsAsMetadata() const {
  BookMetadata m;
  m.title = title_->text();
  m.author = author_->text();
  m.series = series_->text();
  if (seriesIndex_->value() > 0.0 && !series_->text().trimmed().isEmpty()) {
    m.seriesIndex = seriesIndex_->value();
  }
  m.language = language_->text();
  m.description = description_->toPlainText();
  return m;
}

void MetadataDialog::refreshMarkers() {
  if (!title_) {
    return;
  }
  const BookMetadata now = fieldsAsMetadata();
  // A field that differs from what the ePub itself says is shown bold, with the book's own value in its tooltip.
  auto differs = [&](const QString& key) {
    if (key == QLatin1String("title")) {
      return now.title.simplified() != original_.title;
    }
    if (key == QLatin1String("author")) {
      return now.author.simplified() != original_.author;
    }
    if (key == QLatin1String("series")) {
      return now.series.simplified() != original_.series || now.seriesIndex != original_.seriesIndex;
    }
    if (key == QLatin1String("language")) {
      return now.language.trimmed() != original_.language;
    }
    return now.description.trimmed() != original_.description;
  };
  auto ownValue = [&](const QString& key) {
    if (key == QLatin1String("title")) {
      return original_.title;
    }
    if (key == QLatin1String("author")) {
      return original_.author;
    }
    if (key == QLatin1String("series")) {
      return original_.series.isEmpty() ? QString() : (original_.seriesIndex ? QStringLiteral("%1 #%2").arg(original_.series).arg(*original_.seriesIndex) : original_.series);
    }
    if (key == QLatin1String("language")) {
      return original_.language;
    }
    return original_.description.left(300);
  };
  int changedFields = 0;
  for (auto& pair : markedLabels_) {
    const bool d = differs(pair.second);
    changedFields += d ? 1 : 0;
    QFont f = pair.first->font();
    f.setBold(d);
    pair.first->setFont(f);
    pair.first->setToolTip(d ? tr("Edited. The book's own value: %1").arg(ownValue(pair.second).isEmpty() ? tr("(none)") : ownValue(pair.second))
                             : QString());
  }
  const bool coverChanged = !pendingCover_.isEmpty() || (lib_->book(ids_.first()) && lib_->book(ids_.first())->coverCustom && !coverReset_);
  editedNote_->setText(changedFields > 0 || coverChanged
                           ? tr("Edited fields are shown in bold; hover one to see what the book itself says. "
                                "Changes are kept in the library only, never in the ePub file.")
                           : tr("This matches what the book itself says."));
  useBookCover_->setEnabled(coverChanged);
}

bool MetadataDialog::chooseCoverFile(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return false;
  }
  const QByteArray bytes = f.readAll();
  QPixmap pm;
  if (!pm.loadFromData(bytes)) {
    return false;
  }
  pendingCover_ = bytes;
  coverReset_ = false;
  cover_->setText(QString());
  cover_->setPixmap(pm.scaled(cover_->size() - QSize(6, 6), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  refreshMarkers();
  return true;
}

void MetadataDialog::useBooksOwnCover() {
  pendingCover_.clear();
  coverReset_ = true;
  showCover(lib_->originalCover(ids_.first()));
  refreshMarkers();
}

void MetadataDialog::resetToBooksOwnMetadata() {
  if (isBulk()) {
    return;
  }
  fullReset_ = true;
  pendingCover_.clear();
  coverReset_ = true;
  title_->setText(original_.title);
  author_->setText(original_.author);
  series_->setText(original_.series);
  seriesIndex_->setValue(original_.seriesIndex.value_or(0.0));
  language_->setText(original_.language);
  description_->setPlainText(original_.description);
  showCover(lib_->originalCover(ids_.first()));
  refreshMarkers();
}

void MetadataDialog::buildBulk() {
  auto* outer = new QVBoxLayout(this);
  auto* note = new QLabel(tr("Change these on all %n selected books. Fields you leave unticked are not touched.",
                             nullptr, int(ids_.size())),
                          this);
  note->setWordWrap(true);
  outer->addWidget(note);
  auto* form = new QFormLayout;
  auto row = [&](const QString& label, QCheckBox*& check, QLineEdit*& edit, const QString& name, const QString& hint) {
    auto* w = new QWidget(this);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    check = new QCheckBox(label, w);
    check->setObjectName(name + QStringLiteral("Check"));
    edit = new QLineEdit(w);
    edit->setObjectName(name + QStringLiteral("Edit"));
    edit->setPlaceholderText(hint);
    edit->setEnabled(false);
    connect(check, &QCheckBox::toggled, edit, &QWidget::setEnabled);
    h->addWidget(check);
    h->addWidget(edit, 1);
    form->addRow(w);
  };
  row(tr("Set author"), setAuthor_, author2_, QStringLiteral("bulkAuthor"), tr("Author, or several separated by ;"));
  row(tr("Set series"), setSeries_, series2_, QStringLiteral("bulkSeries"), tr("Series name (empty clears it)"));
  row(tr("Set language"), setLanguage_, language2_, QStringLiteral("bulkLanguage"), tr("e.g. en"));
  addTags_ = new QLineEdit(this);
  addTags_->setObjectName(QStringLiteral("bulkAddTags"));
  addTags_->setPlaceholderText(tr("Comma-separated tags to add"));
  form->addRow(tr("Add tags"), addTags_);
  removeTags_ = new QLineEdit(this);
  removeTags_->setObjectName(QStringLiteral("bulkRemoveTags"));
  removeTags_->setPlaceholderText(tr("Comma-separated tags to remove"));
  form->addRow(tr("Remove tags"), removeTags_);
  outer->addLayout(form);
  auto* titles = new QLabel(this);
  QStringList names;
  for (int i = 0; i < ids_.size() && i < 6; ++i) {
    if (const auto b = lib_->book(ids_.at(i))) {
      names << QStringLiteral("• ") + b->title;
    }
  }
  if (ids_.size() > 6) {
    names << tr("… and %n more", nullptr, int(ids_.size() - 6));
  }
  titles->setText(names.join(QLatin1Char('\n')));
  titles->setObjectName(QStringLiteral("bulkBooks"));
  outer->addWidget(titles);
  buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  outer->addWidget(buttons_);
  connect(buttons_, &QDialogButtonBox::accepted, this, &MetadataDialog::accept);
  connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
  resize(560, 380);
}

bool MetadataDialog::apply() {
  error_.clear();
  changed_ = 0;
  if (isBulk()) {
    BulkEdit e;
    if (setAuthor_->isChecked()) {
      e.author = author2_->text();
    }
    if (setSeries_->isChecked()) {
      e.series = series2_->text();
    }
    if (setLanguage_->isChecked()) {
      e.language = language2_->text();
    }
    e.addTags = splitTags(addTags_->text());
    e.removeTags = splitTags(removeTags_->text());
    changed_ = lib_->bulkEdit(ids_, e);
    return true;
  }
  const qint64 id = ids_.first();
  bool ok = true;
  if (fullReset_) {
    ok = lib_->resetMetadata(id) && ok;
  }
  if (!pendingCover_.isEmpty()) {
    ok = lib_->setCover(id, pendingCover_) && ok;
  } else if (coverReset_ && !fullReset_) {
    ok = lib_->resetCover(id) && ok;
  }
  // The fields, if they differ from what is stored now (after a reset they usually do not).
  const auto stored = lib_->book(id);
  if (stored) {
    BookMetadata m = fieldsAsMetadata();
    m.title = m.title.simplified().isEmpty() ? stored->title : m.title;
    if (!(Library::metadataOf(*stored) == m)) {
      ok = lib_->updateMetadata(id, m) && ok;
    }
  }
  ok = lib_->setBookTags(id, splitTags(tags_->text())) && ok;
  for (int i = 0; i < shelves_->count(); ++i) {
    QListWidgetItem* it = shelves_->item(i);
    const qint64 cid = it->data(Qt::UserRole).toLongLong();
    if (it->checkState() == Qt::Checked) {
      ok = lib_->addToCollection(id, cid) && ok;
    } else {
      ok = lib_->removeFromCollection(id, cid) && ok;
    }
  }
  if (!ok) {
    error_ = lib_->lastError();
  }
  changed_ = ok ? 1 : 0;
  return ok;
}

void MetadataDialog::accept() {
  if (!apply()) {
    if (dialogsOn()) {
      QMessageBox::warning(this, tr("Edit Metadata"), tr("Could not save the changes: %1").arg(error_));
    }
    return;
  }
  QDialog::accept();
}

}  // namespace zreader
