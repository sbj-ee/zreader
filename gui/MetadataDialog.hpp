#pragma once

#include "Library.hpp"

#include <QDialog>
#include <QList>

class QCheckBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

namespace zreader {

// Edits the metadata of one book (title, authors, series and number, language, description, tags, shelves,
// cover) or of several at once (set author / series / language, add or remove tags). Nothing is written until
// OK; the library's ePub copy is never modified, edits live in the library database. "Reset to the book's own
// metadata" puts back what the ePub itself says (title, authors, series, language, description and cover).
class MetadataDialog : public QDialog {
  Q_OBJECT
 public:
  MetadataDialog(Library* library, const QList<qint64>& bookIds, QWidget* parent = nullptr);

  bool isBulk() const { return ids_.size() > 1; }
  QList<qint64> bookIds() const { return ids_; }

  // Single-book fields.
  QLineEdit* titleEdit() const { return title_; }
  QLineEdit* authorEdit() const { return author_; }
  QLineEdit* seriesEdit() const { return series_; }
  QDoubleSpinBox* seriesIndexSpin() const { return seriesIndex_; }
  QLineEdit* languageEdit() const { return language_; }
  QPlainTextEdit* descriptionEdit() const { return description_; }
  QLineEdit* tagsEdit() const { return tags_; }
  QListWidget* shelfList() const { return shelves_; }
  QLabel* coverLabel() const { return cover_; }
  QPushButton* chooseCoverButton() const { return chooseCover_; }
  QPushButton* useBookCoverButton() const { return useBookCover_; }
  QPushButton* resetButton() const { return reset_; }
  QLabel* editedNote() const { return editedNote_; }
  // Bulk fields.
  QCheckBox* setAuthorCheck() const { return setAuthor_; }
  QCheckBox* setSeriesCheck() const { return setSeries_; }
  QCheckBox* setLanguageCheck() const { return setLanguage_; }
  QLineEdit* addTagsEdit() const { return addTags_; }
  QLineEdit* removeTagsEdit() const { return removeTags_; }

  // As if the user had picked this image file / pressed the buttons (staged until OK).
  bool chooseCoverFile(const QString& path);
  void useBooksOwnCover();
  void resetToBooksOwnMetadata();  // fills the fields with the ePub's own values and stages a full reset

  // Writes the staged changes. False (with lastError()) when something could not be written.
  bool apply();
  QString lastError() const { return error_; }
  int changedCount() const { return changed_; }
  void accept() override;

 private:
  void buildSingle();
  void buildBulk();
  void loadSingle();
  void refreshMarkers();
  void showCover(const QByteArray& bytes);
  BookMetadata fieldsAsMetadata() const;

  Library* lib_;
  QList<qint64> ids_;
  QDialogButtonBox* buttons_ = nullptr;
  QPushButton* reset_ = nullptr;
  QString error_;
  int changed_ = 0;

  // single
  QLineEdit* title_ = nullptr;
  QLineEdit* author_ = nullptr;
  QLineEdit* series_ = nullptr;
  QDoubleSpinBox* seriesIndex_ = nullptr;
  QLineEdit* language_ = nullptr;
  QPlainTextEdit* description_ = nullptr;
  QLineEdit* tags_ = nullptr;
  QListWidget* shelves_ = nullptr;
  QLabel* cover_ = nullptr;
  QPushButton* chooseCover_ = nullptr;
  QPushButton* useBookCover_ = nullptr;
  QLabel* editedNote_ = nullptr;
  QList<QPair<QLabel*, QString>> markedLabels_;  // label, field key
  BookMetadata original_;
  QByteArray pendingCover_;
  bool coverReset_ = false;
  bool fullReset_ = false;
  // bulk
  QCheckBox* setAuthor_ = nullptr;
  QLineEdit* author2_ = nullptr;
  QCheckBox* setSeries_ = nullptr;
  QLineEdit* series2_ = nullptr;
  QCheckBox* setLanguage_ = nullptr;
  QLineEdit* language2_ = nullptr;
  QLineEdit* addTags_ = nullptr;
  QLineEdit* removeTags_ = nullptr;

 public:
  // Bulk value editors (enabled by their checkbox).
  QLineEdit* bulkAuthorEdit() const { return author2_; }
  QLineEdit* bulkSeriesEdit() const { return series2_; }
  QLineEdit* bulkLanguageEdit() const { return language2_; }
};

}  // namespace zreader
