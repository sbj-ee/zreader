#pragma once

#include "Library.hpp"

#include <QAbstractTableModel>
#include <QCache>
#include <QHash>
#include <QPixmap>

#include <optional>

namespace zreader {

// The books of a Library as a table model, shared by the cover grid (column 0
// with the cover as decoration) and the list view (all columns). Reads from a
// Library on the thread that owns the model.
class BookListModel : public QAbstractTableModel {
  Q_OBJECT
 public:
  enum Column { TitleColumn, AuthorColumn, SeriesColumn, AddedColumn, LastOpenedColumn, ProgressColumn, ColumnCount };
  enum Role {
    BookIdRole = Qt::UserRole + 1,
    CoverRole,      // QPixmap, scaled to fit kThumbWidth x kThumbHeight
    ProgressRole,   // double 0..1
    MissingRole,    // bool
    AuthorRole,
    TitleRole,
    GeneratedCoverRole,  // bool: the cover is a generated tile
    SeriesRole,
    EditedRole,          // bool: the metadata was edited by the user
    FormatsRole,         // QStringList: "epub", "pdf" (0.4.0)
  };
  static constexpr int kThumbWidth = 200;
  static constexpr int kThumbHeight = 300;
  static constexpr const char* kMimeType = "application/x-zreader-books";

  explicit BookListModel(Library* library, QObject* parent = nullptr);

  // Query state. Each setter reloads, unless nothing changed.
  void setSearch(const QString& text);
  QString search() const { return options_.search; }
  void setSort(SortField field, Qt::SortOrder order);
  SortField sortField() const { return options_.sort; }
  Qt::SortOrder sortOrder() const { return options_.order; }
  void setCollection(std::optional<qint64> collectionId);
  std::optional<qint64> collection() const { return options_.collectionId; }
  // Restrict to one author / series (exact name; empty = no restriction). The two and a collection exclude each other.
  void setAuthorFilter(const QString& author);
  void setSeriesFilter(const QString& series);
  QString authorFilter() const { return options_.author; }
  QString seriesFilter() const { return options_.series; }
  // Inline editing of title, author and series in the list view (writes through Library::updateMetadata).
  void setEditable(bool on) { editable_ = on; }
  bool isEditable() const { return editable_; }
  // "Continue reading" mode: the unfinished books with a saved position, most recent first.
  void setContinueReadingMode(bool on);
  bool continueReadingMode() const { return continueMode_; }

  void reload();

  qint64 bookIdAt(const QModelIndex& index) const;
  std::optional<BookRecord> recordAt(const QModelIndex& index) const;
  QModelIndex indexOfBook(qint64 bookId) const;
  int bookCount() const { return int(books_.size()); }
  const QList<BookRecord>& books() const { return books_; }
  // Reading progress 0..1 of the book (0 when never opened).
  double progressOfBook(qint64 bookId) const { return progress_.value(bookId, 0.0); }

  // QAbstractItemModel
  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
  void sort(int column, Qt::SortOrder order) override;
  QStringList mimeTypes() const override;
  QMimeData* mimeData(const QModelIndexList& indexes) const override;

  static QString formatTimestamp(qint64 ms);
  // The column's sort field, or nullopt when it is not a database sort (progress).
  static std::optional<SortField> sortFieldForColumn(int column);

  // The cover of this book is cached: call after a cover changed.
  void forgetCover(qint64 bookId) { covers_.remove(bookId); }

 signals:
  // A cell was edited in place (the row already shows the new value; the order may need a reload).
  void bookEdited(qint64 bookId);

 private:
  bool editable_ = false;
  QPixmap thumbnail(qint64 bookId, bool* generated) const;

  Library* library_;
  ListOptions options_;
  bool continueMode_ = false;
  bool sortByProgress_ = false;
  QList<BookRecord> books_;
  QHash<qint64, double> progress_;
  mutable QCache<qint64, QPixmap> covers_{300};  // at most 300 thumbnails (about 70 MB worst case)
};

}  // namespace zreader
