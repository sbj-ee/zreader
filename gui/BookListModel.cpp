#include "BookListModel.hpp"

#include <QDateTime>
#include <QMimeData>

#include <algorithm>

namespace zreader {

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
  if (options_.collectionId == collectionId) {
    return;
  }
  options_.collectionId = collectionId;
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
    const auto st = library_->readingState(b.id);
    if (st) {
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
    case MissingRole:
      return b.missing;
    case GeneratedCoverRole:
      return b.coverGenerated;
    case ProgressRole:
      return progress_.value(b.id, 0.0);
    case CoverRole:
      return thumbnail(b.id, nullptr);
    case Qt::ToolTipRole: {
      QString tip = b.title;
      if (!b.author.isEmpty()) {
        tip += QStringLiteral("\n") + b.author;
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
  }
  return f;
}

std::optional<SortField> BookListModel::sortFieldForColumn(int column) {
  switch (column) {
    case TitleColumn:
      return SortField::Title;
    case AuthorColumn:
      return SortField::Author;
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
