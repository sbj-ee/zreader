#include "BookListModel.hpp"

#include <QDateTime>
#include <QMimeData>

#include <algorithm>

namespace zreader {

namespace {
QString seriesText(const BookRecord& b) {
  if (b.series.isEmpty()) {
    return {};
  }
  if (!b.seriesIndex) {
    return b.series;
  }
  const double v = *b.seriesIndex;
  const QString n = v == double(qint64(v)) ? QString::number(qint64(v)) : QString::number(v, 'g', 4);
  return QStringLiteral("%1 #%2").arg(b.series, n);
}
}  // namespace

BookListModel::BookListModel(Library* library, QObject* parent)
    : QAbstractTableModel(parent), library_(library) {
  options_.sort = SortField::Title;
}

void BookListModel::setSearch(const QString& text) {
  if (options_.search == text) {
    return;
  }
  options_.search = text;
  reload();
}

void BookListModel::setSort(SortField field, Qt::SortOrder order) {
  sortByProgress_ = false;
  if (options_.sort == field && options_.order == order) {
    return;
  }
  options_.sort = field;
  options_.order = order;
  reload();
}

void BookListModel::setCollection(std::optional<qint64> collectionId) {
  if (options_.collectionId == collectionId && (!collectionId || (options_.author.isEmpty() && options_.series.isEmpty()))) {
    return;
  }
  options_.collectionId = collectionId;
  if (collectionId) {
    options_.author.clear();
    options_.series.clear();
  }
  reload();
}

void BookListModel::setAuthorFilter(const QString& author) {
  if (options_.author == author && options_.series.isEmpty() && !options_.collectionId) {
    return;
  }
  options_.author = author;
  if (!author.isEmpty()) {
    options_.series.clear();
    options_.collectionId.reset();
  }
  reload();
}

void BookListModel::setSeriesFilter(const QString& series) {
  if (options_.series == series && options_.author.isEmpty() && !options_.collectionId) {
    return;
  }
  options_.series = series;
  if (!series.isEmpty()) {
    options_.author.clear();
    options_.collectionId.reset();
  }
  reload();
}

void BookListModel::setContinueReadingMode(bool on) {
  if (continueMode_ == on) {
    return;
  }
  continueMode_ = on;
  reload();
}

void BookListModel::reload() {
  beginResetModel();
  if (continueMode_) {
    books_ = library_->continueReading(50);
    if (!options_.search.trimmed().isEmpty()) {
      const QString needle = options_.search.trimmed().toLower();
      books_.erase(std::remove_if(books_.begin(), books_.end(),
                                  [&](const BookRecord& b) {
                                    return !b.title.toLower().contains(needle) &&
                                           !b.author.toLower().contains(needle);
                                  }),
                   books_.end());
    }
  } else {
    ListOptions o = options_;
    // A text search ranks by relevance unless the user picked another sort.
    books_ = library_->listBooks(o);
  }
  progress_.clear();
  for (const BookRecord& b : std::as_const(books_)) {
    // A linked ePub + PDF book shows the progress of the format read last.
    const auto st = library_->readingState(b.id);
    const auto ps = b.hasFormat(QStringLiteral("pdf")) ? library_->pdfState(b.id) : std::nullopt;
    if (ps && (!st || ps->updatedAt > st->updatedAt)) {
      progress_.insert(b.id, ps->finished ? 1.0 : ps->progress);
    } else if (st) {
      progress_.insert(b.id, st->finished ? 1.0 : st->progress);
    }
  }
  if (sortByProgress_) {
    std::stable_sort(books_.begin(), books_.end(), [&](const BookRecord& a, const BookRecord& b) {
      const double pa = progress_.value(a.id, 0.0);
      const double pb = progress_.value(b.id, 0.0);
      return options_.order == Qt::AscendingOrder ? pa < pb : pa > pb;
    });
  }
  endResetModel();
}

qint64 BookListModel::bookIdAt(const QModelIndex& index) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= books_.size()) {
    return -1;
  }
  return books_.at(index.row()).id;
}

std::optional<BookRecord> BookListModel::recordAt(const QModelIndex& index) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= books_.size()) {
    return std::nullopt;
  }
  return books_.at(index.row());
}

QModelIndex BookListModel::indexOfBook(qint64 bookId) const {
  for (int i = 0; i < books_.size(); ++i) {
    if (books_.at(i).id == bookId) {
      return index(i, 0);
    }
  }
  return {};
}

int BookListModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : int(books_.size());
}

int BookListModel::columnCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : ColumnCount;
}

QString BookListModel::formatTimestamp(qint64 ms) {
  if (ms <= 0) {
    return QString();
  }
  return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QPixmap BookListModel::thumbnail(qint64 bookId, bool* generated) const {
  Q_UNUSED(generated)
  if (QPixmap* cached = covers_.object(bookId)) {
    return *cached;
  }
  QPixmap pm;
  const QByteArray bytes = library_->cover(bookId);
  if (!bytes.isEmpty() && pm.loadFromData(bytes)) {
    pm = pm.scaled(kThumbWidth, kThumbHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  covers_.insert(bookId, new QPixmap(pm), 1);
  return pm;
}

QVariant BookListModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= books_.size()) {
    return {};
  }
  const BookRecord& b = books_.at(index.row());
  switch (role) {
    case BookIdRole:
      return b.id;
    case TitleRole:
      return b.title;
    case AuthorRole:
      return b.author;
    case SeriesRole:
      return b.series;
    case EditedRole:
      return b.edited;
    case Qt::EditRole:
      switch (index.column()) {
        case TitleColumn:
          return b.title;
        case AuthorColumn:
          return b.author;
        case SeriesColumn:
          return b.series;
        default:
          return {};
      }
    case MissingRole:
      return b.missing;
    case GeneratedCoverRole:
      return b.coverGenerated;
    case FormatsRole:
      return b.formats;
    case ProgressRole:
      return progress_.value(b.id, 0.0);
    case CoverRole:
      return thumbnail(b.id, nullptr);
    case Qt::ToolTipRole: {
      QString tip = b.title;
      if (!b.author.isEmpty()) {
        tip += QStringLiteral("\n") + b.author;
      }
      if (!b.series.isEmpty()) {
        tip += QStringLiteral("\n") + seriesText(b);
      }
      if (b.edited) {
        tip += QStringLiteral("\n(metadata edited)");
      }
      if (b.missing) {
        tip += QStringLiteral("\n(file missing)");
      }
      return tip;
    }
    case Qt::DisplayRole:
      switch (index.column()) {
        case TitleColumn:
          return b.title;
        case AuthorColumn:
          return b.author;
        case SeriesColumn:
          return seriesText(b);
        case AddedColumn:
          return formatTimestamp(b.addedAt);
        case LastOpenedColumn:
          return b.lastOpenedAt ? formatTimestamp(*b.lastOpenedAt) : QString();
        case ProgressColumn: {
          const double p = progress_.value(b.id, 0.0);
          return p > 0.0 ? QStringLiteral("%1%").arg(int(p * 100.0 + 0.5)) : QString();
        }
        default:
          break;
      }
      break;
    case Qt::TextAlignmentRole:
      if (index.column() == ProgressColumn) {
        return int(Qt::AlignRight | Qt::AlignVCenter);
      }
      break;
    default:
      break;
  }
  return {};
}

QVariant BookListModel::headerData(int section, Qt::Orientation orientation, int role) const {
  if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
    return {};
  }
  switch (section) {
    case TitleColumn:
      return tr("Title");
    case AuthorColumn:
      return tr("Author");
    case SeriesColumn:
      return tr("Series");
    case AddedColumn:
      return tr("Added");
    case LastOpenedColumn:
      return tr("Last opened");
    case ProgressColumn:
      return tr("Progress");
    default:
      return {};
  }
}

Qt::ItemFlags BookListModel::flags(const QModelIndex& index) const {
  Qt::ItemFlags f = QAbstractTableModel::flags(index);
  if (index.isValid()) {
    f |= Qt::ItemIsDragEnabled;
    if (editable_ && (index.column() == TitleColumn || index.column() == AuthorColumn || index.column() == SeriesColumn)) {
      f |= Qt::ItemIsEditable;
    }
  }
  return f;
}

bool BookListModel::setData(const QModelIndex& index, const QVariant& value, int role) {
  if (role != Qt::EditRole || !editable_ || !index.isValid() || index.row() < 0 || index.row() >= books_.size()) {
    return false;
  }
  BookRecord& b = books_[index.row()];
  BookMetadata m = Library::metadataOf(b);
  const BookMetadata before = m;
  const QString text = value.toString();
  switch (index.column()) {
    case TitleColumn:
      if (text.simplified().isEmpty()) {
        return false;  // a title cannot be blank; use Reset to go back to the book's own
      }
      m.title = text;
      break;
    case AuthorColumn:
      m.author = text;
      break;
    case SeriesColumn:
      m.series = text;
      break;
    default:
      return false;
  }
  if (m == before || (m.title.simplified() == before.title && m.author.simplified() == before.author &&
                      m.series.simplified() == before.series)) {
    return true;  // nothing changed (an editor closed without changes)
  }
  if (!library_->updateMetadata(b.id, m)) {
    return false;
  }
  if (const auto fresh = library_->book(b.id)) {
    b = *fresh;
  }
  emit dataChanged(this->index(index.row(), 0), this->index(index.row(), ColumnCount - 1));
  emit bookEdited(b.id);
  return true;
}

std::optional<SortField> BookListModel::sortFieldForColumn(int column) {
  switch (column) {
    case TitleColumn:
      return SortField::Title;
    case AuthorColumn:
      return SortField::Author;
    case SeriesColumn:
      return SortField::Series;
    case AddedColumn:
      return SortField::DateAdded;
    case LastOpenedColumn:
      return SortField::LastOpened;
    default:
      return std::nullopt;
  }
}

void BookListModel::sort(int column, Qt::SortOrder order) {
  const auto field = sortFieldForColumn(column);
  if (field) {
    sortByProgress_ = false;
    options_.sort = *field;
    options_.order = order;
    reload();
  } else if (column == ProgressColumn) {
    sortByProgress_ = true;
    options_.order = order;
    reload();
  }
}

QStringList BookListModel::mimeTypes() const { return {QString::fromLatin1(kMimeType)}; }

QMimeData* BookListModel::mimeData(const QModelIndexList& indexes) const {
  QStringList ids;
  QList<qint64> seen;
  for (const QModelIndex& i : indexes) {
    const qint64 id = bookIdAt(i);
    if (id > 0 && !seen.contains(id)) {
      seen.append(id);
      ids.append(QString::number(id));
    }
  }
  auto* mime = new QMimeData;
  mime->setData(QString::fromLatin1(kMimeType), ids.join(QLatin1Char(',')).toUtf8());
  return mime;
}

}  // namespace zreader
