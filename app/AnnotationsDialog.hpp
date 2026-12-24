#pragma once

#include "Library.hpp"
#include "ReaderTheme.hpp"

#include <QDialog>
#include <QHash>

#include <memory>

class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QTabWidget;

namespace zreader {

class EpubBook;

// Library-wide view of every bookmark and every highlight / note, with filter (note and quote text are
// searched through the library's annotation index), jump into the book, delete and export a book's annotations.
class AnnotationsDialog : public QDialog {
  Q_OBJECT
 public:
  enum Tab { Bookmarks = 0, Highlights = 1 };
  explicit AnnotationsDialog(Library* library, const ReaderTheme& theme, QWidget* parent = nullptr);

  QTabWidget* tabs() const { return tabs_; }
  QListWidget* bookmarkList() const { return bookmarks_; }
  QListWidget* highlightList() const { return highlights_; }
  QLineEdit* filterEdit() const { return filter_; }
  void reload();
  // The book of the selected row of the current tab (0 when none).
  qint64 currentBookId() const;
  // Writes one book's annotations to `path` (Markdown, or HTML for a .html/.htm suffix). False on failure.
  bool exportBook(qint64 bookId, const QString& path, QString* error = nullptr);
  void openCurrent();
  void deleteCurrent(bool ask = true);

 signals:
  void openRequested(qint64 bookId, const QString& spineHref, qint64 charOffset);
  void openPdfHighlightRequested(qint64 bookId, qint64 annotationId);

 private:
  QString chapterTitle(qint64 bookId, const QString& href);
  void exportCurrent();

  Library* lib_;
  ReaderTheme theme_;
  QTabWidget* tabs_ = nullptr;
  QLineEdit* filter_ = nullptr;
  QListWidget* bookmarks_ = nullptr;
  QListWidget* highlights_ = nullptr;
  QHash<qint64, std::shared_ptr<EpubBook>> books_;
};

}  // namespace zreader
