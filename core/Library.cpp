#include "Library.hpp"

#include "CoverImage.hpp"
#include "EpubBook.hpp"
#include "HtmlText.hpp"
#include "PdfBook.hpp"
#include "Schema.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QImage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUuid>
#include <QVariant>

#include <algorithm>

namespace zreader {

namespace {

const char kBookCols[] =
    "b.id, b.uuid, b.content_hash, b.file_path, b.title, b.sort_title, b.author, b.sort_author, "
    "b.language, b.publisher, b.description, b.identifier, b.cover_generated, b.size, b.added_at, "
    "b.last_opened_at, b.source_id, b.missing, b.series, b.sort_series, b.series_index, b.edited, b.cover_custom, b.word_count, b.format, b.page_count, "
    "(SELECT group_concat(f.format) FROM book_formats f WHERE f.book_id = b.id)";

BookRecord rowToBook(const QSqlQuery& q) {
  BookRecord b;
  int i = 0;
  b.id = q.value(i++).toLongLong();
  b.uuid = q.value(i++).toString();
  b.contentHash = q.value(i++).toString();
  b.filePath = q.value(i++).toString();
  b.title = q.value(i++).toString();
  b.sortTitle = q.value(i++).toString();
  b.author = q.value(i++).toString();
  b.sortAuthor = q.value(i++).toString();
  b.language = q.value(i++).toString();
  b.publisher = q.value(i++).toString();
  b.description = q.value(i++).toString();
  b.identifier = q.value(i++).toString();
  b.coverGenerated = q.value(i++).toInt() != 0;
  b.size = q.value(i++).toLongLong();
  b.addedAt = q.value(i++).toLongLong();
  const QVariant lo = q.value(i++);
  if (!lo.isNull()) {
    b.lastOpenedAt = lo.toLongLong();
  }
  const QVariant src = q.value(i++);
  if (!src.isNull()) {
    b.sourceId = src.toLongLong();
  }
  b.missing = q.value(i++).toInt() != 0;
  b.series = q.value(i++).toString();
  b.sortSeries = q.value(i++).toString();
  const QVariant si = q.value(i++);
  if (!si.isNull()) {
    b.seriesIndex = si.toDouble();
  }
  b.edited = q.value(i++).toInt() != 0;
  b.coverCustom = q.value(i++).toInt() != 0;
  b.wordCount = q.value(i++).toLongLong();
  b.format = q.value(i++).toString();
  b.pageCount = q.value(i++).toInt();
  b.formats = q.value(i++).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
  if (b.formats.isEmpty()) {
    b.formats = {b.format};
  }
  std::sort(b.formats.begin(), b.formats.end());  // "epub" before "pdf"
  return b;
}

// RAII transaction: rolls back unless commit() succeeded. Transactions nest: an inner one (a Tx created while
// another is open on the same connection) joins the outer one, and only the outermost commit() writes.
int& txDepth(const QString& connection) {
  static thread_local QHash<QString, int> depth;
  return depth[connection];
}

class Tx {
 public:
  explicit Tx(QSqlDatabase db) : db_(db), nested_(txDepth(db.connectionName()) > 0) {
    if (!nested_) {
      active_ = db.transaction();
      if (active_) {
        ++txDepth(db_.connectionName());
      }
    }
  }
  ~Tx() {
    if (active_) {
      db_.rollback();
      --txDepth(db_.connectionName());
    }
  }
  bool started() const { return nested_ || active_; }
  bool commit() {
    if (nested_) {
      return true;
    }
    if (!active_) {
      return false;
    }
    active_ = false;
    --txDepth(db_.connectionName());
    return db_.commit();
  }

 private:
  QSqlDatabase db_;
  bool nested_;
  bool active_ = false;
};

struct ChunkRow {
  QString href;
  int index;
  TextChunk chunk;
};

// The searchable text of a book, in paragraph-sized chunks (the same extraction the reader uses for offsets).
QList<ChunkRow> chunkRowsFor(const EpubBook& epub, qint64* words = nullptr) {
  QList<ChunkRow> rows;
  if (words) {
    *words = 0;
  }
  for (int i = 0; i < epub.spine().size(); ++i) {
    const QString text = epub.chapterText(i);
    if (text.isEmpty()) {
      continue;
    }
    if (words) {
      *words += countWords(text);
    }
    for (const TextChunk& c : chunkText(text)) {
      rows.append({epub.spine().at(i).href, i, c});
    }
  }
  return rows;
}

bool insertChunkRows(QSqlDatabase db, qint64 bookId, const QList<ChunkRow>& rows, QString* error) {
  if (rows.isEmpty()) {
    return true;
  }
  QSqlQuery ins(db);
  ins.prepare(QStringLiteral(
      "INSERT INTO book_text_fts (body, scope, spine_href, spine_index, char_offset) VALUES (?,?,?,?,?)"));
  const QString scope = QStringLiteral("b%1").arg(bookId);
  for (const ChunkRow& r : rows) {
    ins.addBindValue(r.chunk.text);
    ins.addBindValue(scope);
    ins.addBindValue(r.href);
    ins.addBindValue(r.index);
    ins.addBindValue(r.chunk.offset);
    if (!ins.exec()) {
      if (error) {
        *error = ins.lastError().text();
      }
      return false;
    }
  }
  return true;
}

// The searchable text of a PDF, one row set per page (spine_href "pdf:page:<n>", spine_index = page).
QList<ChunkRow> pdfChunkRows(const PdfBook& pdf, qint64* words = nullptr) {
  QList<ChunkRow> rows;
  if (words) {
    *words = 0;
  }
  for (int p = 0; p < pdf.pageCount(); ++p) {
    const QString text = pdf.pageText(p);
    if (text.trimmed().isEmpty()) {
      continue;
    }
    if (words) {
      *words += countWords(text);
    }
    for (const TextChunk& c : chunkText(text)) {
      rows.append({pdfPageHref(p), p, c});
    }
  }
  return rows;
}

bool insertChunkRowsScoped(QSqlDatabase db, const QString& scope, const QList<ChunkRow>& rows, QString* error) {
  QSqlQuery ins(db);
  ins.prepare(QStringLiteral(
      "INSERT INTO book_text_fts (body, scope, spine_href, spine_index, char_offset) VALUES (?,?,?,?,?)"));
  for (const ChunkRow& r : rows) {
    ins.addBindValue(r.chunk.text);
    ins.addBindValue(scope);
    ins.addBindValue(r.href);
    ins.addBindValue(r.index);
    ins.addBindValue(r.chunk.offset);
    if (!ins.exec()) {
      if (error) {
        *error = ins.lastError().text();
      }
      return false;
    }
  }
  return true;
}

void deleteScope(QSqlDatabase db, const QString& scope) {
  QSqlQuery t(db);
  t.prepare(QStringLiteral(
      "DELETE FROM book_text_fts WHERE rowid IN "
      "(SELECT rowid FROM book_text_fts WHERE book_text_fts MATCH ?)"));
  t.addBindValue(QStringLiteral("scope : \"%1\"").arg(scope));
  t.exec();
}

QString foldKey(const QString& s) {
  const QString decomposed = s.normalized(QString::NormalizationForm_KD);
  QString out;
  out.reserve(decomposed.size());
  for (const QChar c : decomposed) {
    if (c.category() == QChar::Mark_NonSpacing) {
      continue;
    }
    out.append(c);
  }
  return out.toLower().simplified();
}

QString safeFileStem(const QString& stem) {
  QString out;
  for (const QChar c : stem) {
    out.append((c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('-') || c == QLatin1Char('_'))
                   ? c
                   : QLatin1Char('_'));
  }
  while (out.startsWith(QLatin1Char('.'))) {
    out.remove(0, 1);
  }
  out = out.left(80);
  return out.isEmpty() ? QStringLiteral("book") : out;
}

QString kindToString(CollectionKind k) {
  return k == CollectionKind::Shelf ? QStringLiteral("shelf") : QStringLiteral("tag");
}
CollectionKind kindFromString(const QString& s) {
  return s == QLatin1String("shelf") ? CollectionKind::Shelf : CollectionKind::Tag;
}

// A null QString binds as SQL NULL; text columns here are NOT NULL, so bind "".
QVariant txt(const QString& s) {
  return s.isNull() ? QVariant(QStringLiteral("")) : QVariant(s);
}

int g_connectionCounter = 0;

}  // namespace

QString pdfPageHref(int page) { return QStringLiteral("pdf:page:%1").arg(page); }

int pdfPageFromHref(const QString& href) {
  static const QLatin1String prefix("pdf:page:");
  if (!href.startsWith(prefix)) {
    return -1;
  }
  bool ok = false;
  const int p = href.mid(prefix.size()).toInt(&ok);
  return ok && p >= 0 ? p : -1;
}

// ---------------------------------------------------------------- paths / setup

QString Library::defaultDataDir() {
  const QString env = qEnvironmentVariable("ZREADER_DATA_DIR");
  if (!env.isEmpty()) {
    return QDir::cleanPath(env);
  }
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zreader");
}
QString Library::defaultDbPath() { return defaultDataDir() + QStringLiteral("/library.db"); }
QString Library::defaultBooksDir() { return defaultDataDir() + QStringLiteral("/books"); }

Library::Library(Options options) : options_(std::move(options)) {
  if (options_.dbPath.isEmpty()) {
    options_.dbPath = defaultDbPath();
  }
  if (options_.booksDir.isEmpty()) {
    options_.booksDir = defaultBooksDir();
  }
  connectionName_ = QStringLiteral("zreader-library-%1-%2").arg(++g_connectionCounter).arg(
      QUuid::createUuid().toString(QUuid::Id128).left(8));
}

Library::~Library() {
  {
    QSqlDatabase d = QSqlDatabase::database(connectionName_, false);
    if (d.isValid()) {
      d.close();
    }
  }
  QSqlDatabase::removeDatabase(connectionName_);
}

bool Library::fail(const QString& message) const {
  lastError_ = message;
  return false;
}

QSqlDatabase Library::db() const { return QSqlDatabase::database(connectionName_, false); }

bool Library::isOpen() const {
  const QSqlDatabase d = db();
  return d.isValid() && d.isOpen();
}

qint64 Library::nowMs() const {
  return clock_ ? clock_() : QDateTime::currentMSecsSinceEpoch();
}

int Library::schemaVersion() const {
  QSqlDatabase d = db();
  return currentSchemaVersion(d);
}

bool Library::open(QString* error) {
  auto failOut = [&](const QString& msg) {
    fail(msg);
    if (error) {
      *error = msg;
    }
    return false;
  };
  if (!QDir().mkpath(options_.booksDir)) {
    return failOut(QStringLiteral("cannot create books folder %1").arg(options_.booksDir));
  }
  if (!QDir().mkpath(QFileInfo(options_.dbPath).absolutePath())) {
    return failOut(QStringLiteral("cannot create database folder for %1").arg(options_.dbPath));
  }
  QSqlDatabase d = QSqlDatabase::contains(connectionName_)
                       ? QSqlDatabase::database(connectionName_, false)
                       : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
  d.setDatabaseName(options_.dbPath);
  d.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
  if (!d.open()) {
    return failOut(QStringLiteral("cannot open library database: %1").arg(d.lastError().text()));
  }
  {
    QSqlQuery q(d);
    q.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    q.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    q.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
  }
  QString migErr;
  if (!migrateSchema(d, libraryMigrations(), &migErr)) {
    d.close();
    return failOut(migErr);
  }
  return true;
}

// ---------------------------------------------------------------- sort keys

QString Library::titleFromFileName(const QString& path) {
  QString base = QFileInfo(path).completeBaseName();
  base.replace(QLatin1Char('_'), QLatin1Char(' '));
  base = base.simplified();
  return base.isEmpty() ? QStringLiteral("Untitled") : base;
}

QString Library::sortKeyForTitle(const QString& title) {
  QString key = foldKey(title);
  while (!key.isEmpty() && !key.at(0).isLetterOrNumber()) {
    key.remove(0, 1);
  }
  for (const QString& article : {QStringLiteral("the "), QStringLiteral("an "), QStringLiteral("a ")}) {
    if (key.startsWith(article) && key.size() > article.size()) {
      key = key.mid(article.size());
      break;
    }
  }
  return key;
}

QString Library::sortKeyForAuthor(const QString& author) {
  const QString key = foldKey(author);
  if (key.isEmpty() || key.contains(QLatin1Char(','))) {
    return key;
  }
  const QStringList parts = key.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (parts.size() < 2) {
    return key;
  }
  return parts.last() + QLatin1Char(' ') + parts.mid(0, parts.size() - 1).join(QLatin1Char(' '));
}

QString Library::ftsQueryFromText(const QString& text) {
  static const QRegularExpression nonWord(QStringLiteral("[^\\p{L}\\p{N}]+"));
  QStringList terms;
  for (const QString& tok : text.split(nonWord, Qt::SkipEmptyParts)) {
    terms.append(QStringLiteral("\"%1\"*").arg(tok));
  }
  return terms.join(QLatin1Char(' '));
}

// ---------------------------------------------------------------- import

bool Library::indexBook(qint64 bookId, const QString& title, const QString& author, const QString& series) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("INSERT INTO books_fts (rowid, title, author, series) VALUES (?, ?, ?, ?)"));
  q.addBindValue(bookId);
  q.addBindValue(txt(title));
  q.addBindValue(txt(author));
  q.addBindValue(txt(series));
  return q.exec() || fail(q.lastError().text());
}

void Library::unindexBook(qint64 bookId) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM books_fts WHERE rowid = ?"));
  q.addBindValue(bookId);
  q.exec();
  QSqlQuery t(db());
  t.prepare(QStringLiteral(
      "DELETE FROM book_text_fts WHERE rowid IN "
      "(SELECT rowid FROM book_text_fts WHERE book_text_fts MATCH ?)"));
  t.addBindValue(QStringLiteral("scope : \"b%1\"").arg(bookId));
  t.exec();
  deleteScope(db(), QStringLiteral("p%1").arg(bookId));
}

ImportResult Library::importBook(const QString& path, std::optional<qint64> sourceId, bool linkMatching) {
  ImportResult res;
  auto failWith = [&](const QString& msg) {
    res.status = ImportResult::Status::Failed;
    res.error = msg;
    lastError_ = msg;
    return res;
  };
  if (!isOpen()) {
    return failWith(QStringLiteral("library is not open"));
  }
  const QFileInfo srcInfo(path);
  if (!srcInfo.isFile()) {
    return failWith(QStringLiteral("not a file: %1").arg(path));
  }
  if (importProgress_) {
    importProgress_(ImportPhase::Importing, srcInfo.fileName());
  }

  // 1. Stream the source (read-only) into a temp file in the books dir while hashing it.
  QFile in(path);
  if (!in.open(QIODevice::ReadOnly)) {
    return failWith(QStringLiteral("cannot read %1: %2").arg(path, in.errorString()));
  }
  QTemporaryFile tmp(QDir(options_.booksDir).filePath(QStringLiteral(".import-XXXXXX.part")));
  if (!tmp.open()) {
    return failWith(QStringLiteral("cannot create temporary file in %1: %2").arg(options_.booksDir, tmp.errorString()));
  }
  tmp.setAutoRemove(false);  // removed explicitly (below) unless it has been moved into place
  struct TmpCleanup {
    QString path;
    ~TmpCleanup() {
      if (!path.isEmpty()) {
        QFile::remove(path);
      }
    }
  } tmpCleanup{tmp.fileName()};
  QCryptographicHash hash(QCryptographicHash::Sha256);
  QByteArray buf;
  buf.resize(1 << 20);
  qint64 total = 0;
  for (;;) {
    const qint64 n = in.read(buf.data(), buf.size());
    if (n < 0) {
      return failWith(QStringLiteral("read error on %1: %2").arg(path, in.errorString()));
    }
    if (n == 0) {
      break;
    }
    hash.addData(QByteArrayView(buf.constData(), n));
    if (tmp.write(buf.constData(), n) != n) {
      return failWith(QStringLiteral("write error copying into library: %1").arg(tmp.errorString()));
    }
    total += n;
  }
  in.close();
  if (!tmp.flush()) {
    return failWith(QStringLiteral("write error copying into library: %1").arg(tmp.errorString()));
  }
  tmp.close();
  if (total == 0) {
    return failWith(QStringLiteral("empty file: %1").arg(path));
  }
  const QString hex = QString::fromLatin1(hash.result().toHex());

  // 2. Duplicate?
  if (const auto existing = bookByHash(hex)) {
    res.status = ImportResult::Status::Duplicate;
    res.bookId = existing->id;
    return res;  // tmp is removed by its destructor
  }

  // 3. A PDF goes its own way (same copy-and-hash above, same duplicate check).
  //    A file named .epub is always treated as an ePub, so a mislabelled file
  //    gets the ePub error ("not a zip") rather than being imported as a PDF.
  if (!path.endsWith(QLatin1String(".epub"), Qt::CaseInsensitive) && PdfBook::looksLikePdf(tmpCleanup.path)) {
    return importPdfFile(&tmpCleanup.path, path, hex, total, sourceId, linkMatching);
  }

  // 3. Parse the copy and gather everything for the database before touching it.
  QString parseError;
  auto epub = EpubBook::open(tmp.fileName(), &parseError);
  if (!epub) {
    return failWith(QStringLiteral("not a valid ePub (%1): %2").arg(srcInfo.fileName(), parseError));
  }
  const EpubMetadata meta = epub->metadata();  // copy: epub is released below
  const QString title = meta.title.isEmpty() ? titleFromFileName(path) : meta.title;
  const QString author = meta.author();
  const QString firstAuthor = meta.authors.isEmpty() ? QString() : meta.authors.first();

  QByteArray coverBytes = scaledCoverFromImageData(epub->coverData());
  bool coverGenerated = false;
  if (coverBytes.isEmpty()) {
    coverBytes = generatedCoverTile(title, author);
    coverGenerated = true;
  }

  qint64 wordCount = 0;
  const QList<ChunkRow> rows = chunkRowsFor(*epub, &wordCount);
  epub.reset();  // release the zip handle before renaming the file
  const std::optional<qint64> linkTo =
      linkMatching ? linkTargetFor(title, author, QStringLiteral("epub")) : std::nullopt;

  // 4. Move the copy into place.
  const QString destName = hex.left(16) + QLatin1Char('-') + safeFileStem(srcInfo.completeBaseName()) +
                           QStringLiteral(".epub");
  const QString dest = QDir(options_.booksDir).filePath(destName);
  if (QFile::exists(dest)) {
    QFile::remove(dest);  // a stale leftover with the same hash prefix and name
  }
  if (!QFile::rename(tmpCleanup.path, dest)) {
    return failWith(QStringLiteral("cannot store %1").arg(dest));
  }
  tmpCleanup.path.clear();  // moved: nothing to clean up

  // 5. Database rows.
  Tx tx(db());
  if (!tx.started()) {
    QFile::remove(dest);
    return failWith(QStringLiteral("cannot start transaction: %1").arg(db().lastError().text()));
  }
  if (linkTo) {
    // The PDF of this book is already in the library: the ePub becomes its primary file (one shelf item).
    BookFile f;
    f.bookId = *linkTo;
    f.format = QStringLiteral("epub");
    f.filePath = dest;
    f.contentHash = hex;
    f.size = total;
    f.addedAt = nowMs();
    QString err;
    if (!attachFormat(*linkTo, f, true) || !insertChunkRows(db(), *linkTo, rows, &err)) {
      const QString why = err.isEmpty() ? lastError_ : err;
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot link the ePub: %1").arg(why));
    }
    if (wordCount > 0) {
      setWordCount(*linkTo, wordCount);
    }
    if (!tx.commit()) {
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot link the ePub: %1").arg(db().lastError().text()));
    }
    res.status = ImportResult::Status::Imported;
    res.bookId = *linkTo;
    res.linked = true;
    return res;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO books (uuid, content_hash, file_path, title, sort_title, author, sort_author, "
      " language, publisher, description, identifier, cover_blob, cover_generated, size, added_at, "
      " source_id, missing, series, sort_series, series_index, word_count) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,0,?,?,?,?)"));
  q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
  q.addBindValue(hex);
  q.addBindValue(dest);
  q.addBindValue(txt(title));
  q.addBindValue(txt(sortKeyForTitle(title)));
  q.addBindValue(txt(author));
  q.addBindValue(txt(sortKeyForAuthor(firstAuthor)));
  q.addBindValue(txt(meta.language));
  q.addBindValue(txt(meta.publisher));
  q.addBindValue(txt(meta.description));
  q.addBindValue(txt(meta.identifier));
  q.addBindValue(coverBytes);
  q.addBindValue(coverGenerated ? 1 : 0);
  q.addBindValue(total);
  q.addBindValue(nowMs());
  q.addBindValue(sourceId ? QVariant(*sourceId) : QVariant(QMetaType(QMetaType::LongLong)));
  q.addBindValue(txt(meta.series));
  q.addBindValue(txt(meta.series.isEmpty() ? QString() : sortKeyForTitle(meta.series)));
  q.addBindValue(meta.seriesIndex ? QVariant(*meta.seriesIndex) : QVariant(QMetaType(QMetaType::Double)));
  q.addBindValue(std::max<qint64>(wordCount, 1));  // 0 would mean "not measured"
  if (!q.exec()) {
    const QString why = q.lastError().text();
    QFile::remove(dest);
    return failWith(QStringLiteral("cannot add book: %1").arg(why));
  }
  const qint64 bookId = q.lastInsertId().toLongLong();
  q.finish();
  {
    QSqlQuery f(db());
    f.prepare(QStringLiteral("INSERT INTO book_formats (book_id, format, file_path, content_hash, size, page_count, "
                             "added_at) VALUES (?, 'epub', ?, ?, ?, 0, ?)"));
    f.addBindValue(bookId);
    f.addBindValue(dest);
    f.addBindValue(hex);
    f.addBindValue(total);
    f.addBindValue(nowMs());
    if (!f.exec()) {
      const QString why = f.lastError().text();
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot add book: %1").arg(why));
    }
  }

  if (importProgress_) {
    importProgress_(ImportPhase::Indexing, title);
  }
  bool ok = indexBook(bookId, title, author, meta.series);
  if (ok) {
    QString err;
    if (!insertChunkRows(db(), bookId, rows, &err)) {
      fail(err);
      ok = false;
    }
  }
  if (!ok || !tx.commit()) {
    const QString why = lastError_.isEmpty() ? db().lastError().text() : lastError_;
    QFile::remove(dest);
    return failWith(QStringLiteral("cannot index book: %1").arg(why));
  }
  res.status = ImportResult::Status::Imported;
  res.bookId = bookId;
  return res;
}

bool Library::removeBook(qint64 id, bool deleteFile) {
  const auto b = book(id);
  if (!b) {
    return fail(QStringLiteral("no such book"));
  }
  QStringList extraFiles;  // the other formats' files
  for (const BookFile& f : bookFiles(id)) {
    if (f.filePath != b->filePath) {
      extraFiles.append(f.filePath);
    }
  }
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  unindexBook(id);
  {
    QSqlQuery a(db());
    a.prepare(QStringLiteral("DELETE FROM annotation_fts WHERE rowid IN (SELECT id FROM annotations WHERE book_id = ?)"));
    a.addBindValue(id);
    a.exec();
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM books WHERE id = ?"));
  q.addBindValue(id);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  if (!tx.commit()) {
    return fail(db().lastError().text());
  }
  if (deleteFile) {
    QFile::remove(b->filePath);
    for (const QString& extra : std::as_const(extraFiles)) {
      QFile::remove(extra);
    }
  }
  return true;
}

int Library::refreshMissing() {
  QSqlQuery q(db());
  if (!q.exec(QStringLiteral("SELECT id, file_path, missing FROM books"))) {
    fail(q.lastError().text());
    return 0;
  }
  QList<QPair<qint64, bool>> changes;
  int missingCount = 0;
  while (q.next()) {
    const bool nowMissing = !QFileInfo::exists(q.value(1).toString());
    if (nowMissing) {
      ++missingCount;
    }
    if (nowMissing != (q.value(2).toInt() != 0)) {
      changes.append({q.value(0).toLongLong(), nowMissing});
    }
  }
  q.finish();
  for (const auto& c : changes) {
    QSqlQuery u(db());
    u.prepare(QStringLiteral("UPDATE books SET missing = ? WHERE id = ?"));
    u.addBindValue(c.second ? 1 : 0);
    u.addBindValue(c.first);
    u.exec();
  }
  return missingCount;
}

int Library::removeMissingBooks() {
  QList<qint64> ids;
  {
    QSqlQuery q(db());
    if (!q.exec(QStringLiteral("SELECT id, file_path FROM books"))) {
      fail(q.lastError().text());
      return 0;
    }
    while (q.next()) {
      if (!QFileInfo::exists(q.value(1).toString())) {
        ids.append(q.value(0).toLongLong());
      }
    }
  }
  int removed = 0;
  for (qint64 id : std::as_const(ids)) {
    if (removeBook(id, false)) {
      ++removed;
    }
  }
  return removed;
}

bool Library::setWordCount(qint64 bookId, qint64 words) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE books SET word_count = ? WHERE id = ?"));
  q.addBindValue(std::max<qint64>(words, 0));
  q.addBindValue(bookId);
  return q.exec();
}

int Library::booksWithoutWordCount() const {
  QSqlQuery q(db());
  if (q.exec(QStringLiteral("SELECT COUNT(*) FROM books WHERE word_count = 0")) && q.next()) {
    return q.value(0).toInt();
  }
  return 0;
}

int Library::backfillWordCounts(int limit, const std::function<bool(int, int)>& progress) {
  if (!isOpen()) {
    return 0;
  }
  struct Todo {
    qint64 id;
    QString path;
  };
  QList<Todo> todo;
  {
    QSqlQuery q(db());
    if (q.exec(QStringLiteral("SELECT id, file_path FROM books WHERE word_count = 0 ORDER BY id"))) {
      while (q.next()) {
        todo.append({q.value(0).toLongLong(), q.value(1).toString()});
      }
    }
  }
  int done = 0;
  int tried = 0;
  for (const Todo& t : std::as_const(todo)) {
    if (limit >= 0 && done >= limit) {
      break;
    }
    if (progress && !progress(tried, int(todo.size()))) {
      break;
    }
    ++tried;
    if (!QFileInfo::exists(t.path)) {
      continue;
    }
    qint64 words = 0;
    if (PdfBook::looksLikePdf(t.path)) {
      auto pdf = PdfBook::open(t.path);
      if (!pdf) {
        continue;
      }
      for (int p = 0; p < pdf->pageCount(); ++p) {
        words += countWords(pdf->pageText(p));
      }
    } else {
      auto epub = EpubBook::open(t.path);
      if (!epub) {
        continue;
      }
      for (int i = 0; i < epub->spine().size(); ++i) {
        words += countWords(epub->chapterText(i));
      }
    }
    if (setWordCount(t.id, std::max<qint64>(words, 1))) {  // 0 would mean "not measured"
      ++done;
    }
  }
  return done;
}

int Library::rebuildSearchIndex(const IndexProgress& progress) {
  if (!isOpen()) {
    fail(QStringLiteral("library is not open"));
    return -1;
  }
  const QList<BookRecord> books = listBooks();
  int done = 0;
  for (const BookRecord& b : books) {
    if (progress) {
      progress(done, int(books.size()), b.title);
    }
    QList<ChunkRow> rows;
    QList<ChunkRow> pdfRows;
    qint64 words = 0;
    const bool haveFile = QFileInfo::exists(b.filePath);
    if (haveFile && b.format == QLatin1String("epub")) {
      if (auto epub = EpubBook::open(b.filePath)) {
        rows = chunkRowsFor(*epub, &words);
      }
    }
    const std::optional<BookFile> pdfFile = bookFile(b.id, QStringLiteral("pdf"));
    if (pdfFile && QFileInfo::exists(pdfFile->filePath)) {
      if (auto pdf = PdfBook::open(pdfFile->filePath)) {
        qint64 pdfWords = 0;
        pdfRows = pdfChunkRows(*pdf, &pdfWords);
        if (words == 0) {
          words = pdfWords;
        }
      }
    }
    Tx tx(db());
    if (!tx.started()) {
      fail(db().lastError().text());
      return -1;
    }
    if (!pdfRows.isEmpty()) {
      deleteScope(db(), QStringLiteral("p%1").arg(b.id));
    }
    if (haveFile && !rows.isEmpty()) {
      unindexBook(b.id);  // title/author and text (both formats; the PDF text is put back below)
    } else {
      QSqlQuery d(db());
      d.prepare(QStringLiteral("DELETE FROM books_fts WHERE rowid = ?"));
      d.addBindValue(b.id);
      d.exec();
    }
    QString err;
    if (!indexBook(b.id, b.title, b.author, b.series) || ((haveFile && !rows.isEmpty()) && !insertChunkRows(db(), b.id, rows, &err))) {
      if (!err.isEmpty()) {
        fail(err);
      }
      return -1;
    }
    if (!pdfRows.isEmpty() && !insertChunkRowsScoped(db(), QStringLiteral("p%1").arg(b.id), pdfRows, &err)) {
      fail(err);
      return -1;
    }
    if (words > 0) {
      setWordCount(b.id, words);
    }
    if (!tx.commit()) {
      fail(db().lastError().text());
      return -1;
    }
    ++done;
  }
  {
    // Notes and highlights: the annotation index follows the annotations table.
    Tx tx(db());
    QSqlQuery w(db());
    w.exec(QStringLiteral("DELETE FROM annotation_fts"));
    w.exec(QStringLiteral("INSERT INTO annotation_fts (rowid, note, quote) SELECT id, note, quote FROM annotations"));
    tx.commit();
  }
  if (progress) {
    progress(done, int(books.size()), QString());
  }
  return done;
}

LibraryStats Library::statistics() const {
  LibraryStats s;
  auto scalar = [this](const QString& sql) -> qint64 {
    QSqlQuery q(db());
    return (q.exec(sql) && q.next()) ? q.value(0).toLongLong() : 0;
  };
  s.books = int(scalar(QStringLiteral("SELECT COUNT(*) FROM books")));
  s.missing = int(scalar(QStringLiteral("SELECT COUNT(*) FROM books WHERE missing <> 0")));
  s.finished = int(scalar(QStringLiteral("SELECT COUNT(*) FROM reading_state WHERE finished <> 0")));
  s.inProgress = int(scalar(QStringLiteral("SELECT COUNT(*) FROM reading_state WHERE finished = 0")));
  s.authors = int(scalar(QStringLiteral("SELECT COUNT(DISTINCT author) FROM books WHERE author <> ''")));
  s.tags = int(scalar(QStringLiteral("SELECT COUNT(*) FROM collections WHERE kind = 'tag'")));
  s.shelves = int(scalar(QStringLiteral("SELECT COUNT(*) FROM collections WHERE kind = 'shelf'")));
  s.bookmarks = int(scalar(QStringLiteral("SELECT COUNT(*) FROM bookmarks")));
  s.watchFolders = int(scalar(QStringLiteral("SELECT COUNT(*) FROM watch_folders")));
  s.booksBytes = scalar(QStringLiteral("SELECT COALESCE(SUM(size), 0) FROM books"));
  s.indexedChunks = scalar(QStringLiteral("SELECT COUNT(*) FROM book_text_fts"));
  s.databaseBytes = QFileInfo(options_.dbPath).size();
  s.schemaVersion = schemaVersion();
  return s;
}

// ---------------------------------------------------------------- metadata editing

BookMetadata Library::metadataOf(const BookRecord& b) {
  BookMetadata m;
  m.title = b.title;
  m.author = b.author;
  m.series = b.series;
  m.seriesIndex = b.seriesIndex;
  m.language = b.language;
  m.description = b.description;
  return m;
}

namespace {

struct OriginalRow {
  BookMetadata meta;
  QString sortTitle, sortAuthor, sortSeries;  // what a fresh import would have computed
  QByteArray cover;
  bool coverGenerated = false;
};

std::optional<OriginalRow> readOriginalRow(QSqlDatabase db, qint64 id) {
  QSqlQuery q(db);
  q.prepare(QStringLiteral(
      "SELECT title, author, language, description, series, series_index, cover_blob, cover_generated, "
      "sort_title, sort_author, sort_series FROM book_meta_original WHERE book_id = ?"));
  q.addBindValue(id);
  if (!q.exec() || !q.next()) {
    return std::nullopt;
  }
  OriginalRow r;
  r.meta.title = q.value(0).toString();
  r.meta.author = q.value(1).toString();
  r.meta.language = q.value(2).toString();
  r.meta.description = q.value(3).toString();
  r.meta.series = q.value(4).toString();
  if (!q.value(5).isNull()) {
    r.meta.seriesIndex = q.value(5).toDouble();
  }
  r.cover = q.value(6).toByteArray();
  r.coverGenerated = q.value(7).toInt() != 0;
  r.sortTitle = q.value(8).toString();
  r.sortAuthor = q.value(9).toString();
  r.sortSeries = q.value(10).toString();
  return r;
}

}  // namespace

bool Library::ensureOriginal(qint64 bookId) {
  if (readOriginalRow(db(), bookId)) {
    return true;
  }
  const auto b = book(bookId);
  if (!b) {
    return fail(QStringLiteral("no such book"));
  }
  OriginalRow row;
  row.meta = metadataOf(*b);
  row.sortTitle = b->sortTitle;
  row.sortAuthor = b->sortAuthor;
  row.sortSeries = b->sortSeries;
  row.cover = cover(bookId);
  row.coverGenerated = b->coverGenerated;
  // The ePub is the authority for what the book itself says (the library may predate series support).
  if (QFileInfo::exists(b->filePath)) {
    if (auto epub = EpubBook::open(b->filePath)) {
      const EpubMetadata& m = epub->metadata();
      row.meta.title = m.title.isEmpty() ? b->title : m.title;  // no dc:title: the title chosen at import
      row.meta.author = m.author();
      row.meta.language = m.language;
      row.meta.description = m.description;
      row.meta.series = m.series;
      row.meta.seriesIndex = m.seriesIndex;
      row.sortTitle = sortKeyForTitle(row.meta.title);
      row.sortAuthor = sortKeyForAuthor(m.authors.isEmpty() ? QString() : m.authors.first());
      row.sortSeries = row.meta.series.isEmpty() ? QString() : sortKeyForTitle(row.meta.series);
      QByteArray c = scaledCoverFromImageData(epub->coverData());
      if (!c.isEmpty()) {
        row.cover = c;
        row.coverGenerated = false;
      } else {
        row.cover = generatedCoverTile(row.meta.title, row.meta.author);
        row.coverGenerated = true;
      }
    }
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO book_meta_original (book_id, title, author, language, description, series, series_index, "
      "sort_title, sort_author, sort_series, cover_blob, cover_generated) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)"));
  q.addBindValue(bookId);
  q.addBindValue(txt(row.meta.title));
  q.addBindValue(txt(row.meta.author));
  q.addBindValue(txt(row.meta.language));
  q.addBindValue(txt(row.meta.description));
  q.addBindValue(txt(row.meta.series));
  q.addBindValue(row.meta.seriesIndex ? QVariant(*row.meta.seriesIndex) : QVariant(QMetaType(QMetaType::Double)));
  q.addBindValue(txt(row.sortTitle));
  q.addBindValue(txt(row.sortAuthor));
  q.addBindValue(txt(row.sortSeries));
  q.addBindValue(row.cover);
  q.addBindValue(row.coverGenerated ? 1 : 0);
  return q.exec() || fail(q.lastError().text());
}

std::optional<BookMetadata> Library::originalMetadata(qint64 bookId) const {
  if (const auto r = readOriginalRow(db(), bookId)) {
    return r->meta;
  }
  const auto b = book(bookId);
  if (!b) {
    return std::nullopt;
  }
  BookMetadata m = metadataOf(*b);
  if (QFileInfo::exists(b->filePath)) {
    if (auto epub = EpubBook::open(b->filePath)) {
      const EpubMetadata& em = epub->metadata();
      m.title = em.title.isEmpty() ? b->title : em.title;
      m.author = em.author();
      m.language = em.language;
      m.description = em.description;
      m.series = em.series;
      m.seriesIndex = em.seriesIndex;
    }
  }
  return m;
}

QByteArray Library::originalCover(qint64 bookId) const {
  if (const auto r = readOriginalRow(db(), bookId)) {
    return r->cover;
  }
  return cover(bookId);  // never edited: the current cover is the book's own
}

void Library::refreshEditedFlag(qint64 bookId) {
  const auto b = book(bookId);
  const auto orig = readOriginalRow(db(), bookId);
  if (!b || !orig) {
    return;
  }
  const bool edited = !(metadataOf(*b) == orig->meta) || b->coverCustom;
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE books SET edited = ? WHERE id = ?"));
  q.addBindValue(edited ? 1 : 0);
  q.addBindValue(bookId);
  q.exec();
}

bool Library::updateMetadata(qint64 bookId, const BookMetadata& in) {
  const auto b = book(bookId);
  if (!b) {
    return fail(QStringLiteral("no such book"));
  }
  BookMetadata m = in;
  m.title = m.title.simplified();
  if (m.title.isEmpty()) {  // a book always has a title: the book's own
    const auto own = originalMetadata(bookId);
    m.title = own && !own->title.isEmpty() ? own->title : titleFromFileName(b->filePath);
  }
  // Authors may be typed one per line or separated by ';'. They are stored joined with ", ", like imported ones.
  QString firstAuthor;
  {
    const QStringList parts = m.author.split(QRegularExpression(QStringLiteral("[;\\n]")), Qt::SkipEmptyParts);
    if (parts.size() > 1 || m.author.contains(QLatin1Char(';')) || m.author.contains(QLatin1Char('\n'))) {
      QStringList trimmed;
      for (const QString& p : parts) {
        if (!p.trimmed().isEmpty()) {
          trimmed << p.simplified();
        }
      }
      m.author = trimmed.join(QStringLiteral(", "));
      firstAuthor = trimmed.isEmpty() ? QString() : trimmed.first();
    } else {
      m.author = m.author.simplified();
      firstAuthor = m.author;
    }
  }
  m.series = m.series.simplified();
  if (m.series.isEmpty()) {
    m.seriesIndex.reset();
  }
  m.language = m.language.trimmed();
  m.description = m.description.trimmed();
  if (metadataOf(*b) == m) {
    return true;
  }
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  if (!ensureOriginal(bookId)) {
    return false;
  }
  const BookRecord& old = *b;
  const QString sortTitle = m.title == old.title ? old.sortTitle : sortKeyForTitle(m.title);
  const QString sortAuthor = m.author == old.author ? old.sortAuthor : sortKeyForAuthor(firstAuthor);
  const QString sortSeries = m.series.isEmpty() ? QString() : (m.series == old.series ? old.sortSeries : sortKeyForTitle(m.series));
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "UPDATE books SET title = ?, sort_title = ?, author = ?, sort_author = ?, series = ?, sort_series = ?, "
      "series_index = ?, language = ?, description = ? WHERE id = ?"));
  q.addBindValue(txt(m.title));
  q.addBindValue(txt(sortTitle));
  q.addBindValue(txt(m.author));
  q.addBindValue(txt(sortAuthor));
  q.addBindValue(txt(m.series));
  q.addBindValue(txt(sortSeries));
  q.addBindValue(m.seriesIndex ? QVariant(*m.seriesIndex) : QVariant(QMetaType(QMetaType::Double)));
  q.addBindValue(txt(m.language));
  q.addBindValue(txt(m.description));
  q.addBindValue(bookId);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  q.finish();
  // A generated cover tile shows the title and author: keep it in step (a chosen or embedded cover is left alone).
  if (old.coverGenerated && !old.coverCustom && (m.title != old.title || m.author != old.author)) {
    QSqlQuery c(db());
    c.prepare(QStringLiteral("UPDATE books SET cover_blob = ? WHERE id = ?"));
    c.addBindValue(generatedCoverTile(m.title, m.author));
    c.addBindValue(bookId);
    c.exec();
  }
  // Search index: library search (title, author, series).
  {
    QSqlQuery d(db());
    d.prepare(QStringLiteral("DELETE FROM books_fts WHERE rowid = ?"));
    d.addBindValue(bookId);
    d.exec();
  }
  if (!indexBook(bookId, m.title, m.author, m.series)) {
    return false;
  }
  refreshEditedFlag(bookId);
  return tx.commit() || fail(db().lastError().text());
}

bool Library::setBookTags(qint64 bookId, const QStringList& tagNames) {
  QStringList wanted;
  for (const QString& n : tagNames) {
    const QString name = n.simplified();
    if (!name.isEmpty() && !wanted.contains(name, Qt::CaseInsensitive)) {
      wanted << name;
    }
  }
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  const QList<Collection> all = collections();
  QList<qint64> keep;
  for (const QString& name : std::as_const(wanted)) {
    qint64 id = -1;
    for (const Collection& c : all) {
      if (c.kind == CollectionKind::Tag && c.name.compare(name, Qt::CaseInsensitive) == 0) {
        id = c.id;
      }
    }
    if (id < 0) {
      id = createCollection(name, CollectionKind::Tag);
    }
    if (id < 0 || !addToCollection(bookId, id)) {
      return false;
    }
    keep << id;
  }
  for (const Collection& c : collectionsForBook(bookId)) {
    if (c.kind == CollectionKind::Tag && !keep.contains(c.id)) {
      removeFromCollection(bookId, c.id);
    }
  }
  return tx.commit() || fail(db().lastError().text());
}

int Library::bulkEdit(const QList<qint64>& bookIds, const BulkEdit& edit) {
  Tx tx(db());
  if (!tx.started()) {
    fail(db().lastError().text());
    return 0;
  }
  int changed = 0;
  for (qint64 id : bookIds) {
    const auto b = book(id);
    if (!b) {
      continue;
    }
    BookMetadata m = metadataOf(*b);
    bool touched = false;
    if (edit.author) {
      m.author = *edit.author;
      touched = true;
    }
    if (edit.series) {
      m.series = *edit.series;
      touched = true;
    }
    if (edit.language) {
      m.language = *edit.language;
      touched = true;
    }
    bool ok = !touched || updateMetadata(id, m);
    if (!edit.addTags.isEmpty() || !edit.removeTags.isEmpty()) {
      QStringList names;
      for (const Collection& c : collectionsForBook(id)) {
        if (c.kind == CollectionKind::Tag) {
          names << c.name;
        }
      }
      for (const QString& r : edit.removeTags) {
        names.removeAll(r.simplified());
      }
      for (const QString& n : edit.addTags) {
        if (!names.contains(n.simplified(), Qt::CaseInsensitive)) {
          names << n;
        }
      }
      ok = setBookTags(id, names) && ok;
      touched = true;
    }
    if (ok && touched) {
      ++changed;
    }
  }
  if (!tx.commit()) {
    fail(db().lastError().text());
    return 0;
  }
  return changed;
}

bool Library::setCover(qint64 bookId, const QByteArray& imageData) {
  const QByteArray scaled = scaledCoverFromImageData(imageData);
  if (scaled.isEmpty()) {
    return fail(QStringLiteral("not an image Qt can read"));
  }
  Tx tx(db());
  if (!tx.started() || !ensureOriginal(bookId)) {
    return false;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE books SET cover_blob = ?, cover_generated = 0, cover_custom = 1, edited = 1 WHERE id = ?"));
  q.addBindValue(scaled);
  q.addBindValue(bookId);
  if (!q.exec() || q.numRowsAffected() == 0) {
    return fail(q.lastError().text().isEmpty() ? QStringLiteral("no such book") : q.lastError().text());
  }
  return tx.commit() || fail(db().lastError().text());
}

bool Library::resetCover(qint64 bookId) {
  const auto orig = readOriginalRow(db(), bookId);
  if (!orig) {
    return book(bookId).has_value();  // never edited: still the book's own cover
  }
  Tx tx(db());
  if (!tx.started()) {
    return false;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE books SET cover_blob = ?, cover_generated = ?, cover_custom = 0 WHERE id = ?"));
  q.addBindValue(orig->cover);
  q.addBindValue(orig->coverGenerated ? 1 : 0);
  q.addBindValue(bookId);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  q.finish();
  refreshEditedFlag(bookId);
  return tx.commit() || fail(db().lastError().text());
}

bool Library::resetMetadata(qint64 bookId) {
  const auto orig = readOriginalRow(db(), bookId);
  if (!orig) {
    return book(bookId).has_value();  // never edited
  }
  if (!resetCover(bookId)) {
    return false;
  }
  // Writing the original values back through updateMetadata keeps sort keys and the index consistent;
  // the original row stays (it is the book's own data and costs nothing), and the edited flag clears.
  BookMetadata m = orig->meta;
  const auto b = book(bookId);
  if (!b) {
    return false;
  }
  if (!updateMetadata(bookId, m)) {
    return false;
  }
  // updateMetadata() may have recomputed sort keys from the (possibly multi-author) string: that is the
  // same rule the importer uses, so the book is back to exactly what a fresh import would give.
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "UPDATE books SET edited = 0, cover_custom = 0, sort_title = ?, sort_author = ?, sort_series = ? WHERE id = ?"));
  q.addBindValue(txt(orig->sortTitle));
  q.addBindValue(txt(orig->sortAuthor));
  q.addBindValue(txt(orig->sortSeries));
  q.addBindValue(bookId);
  return q.exec() || fail(q.lastError().text());
}

QList<NameCount> Library::authors() const {
  QList<NameCount> out;
  QSqlQuery q(db());
  if (!q.exec(QStringLiteral("SELECT author, COUNT(*), MIN(sort_author) FROM books WHERE author <> '' "
                             "GROUP BY author ORDER BY MIN(sort_author) COLLATE NOCASE, author COLLATE NOCASE"))) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append({q.value(0).toString(), q.value(1).toInt()});
  }
  return out;
}

QList<NameCount> Library::seriesList() const {
  QList<NameCount> out;
  QSqlQuery q(db());
  if (!q.exec(QStringLiteral("SELECT series, COUNT(*) FROM books WHERE series <> '' "
                             "GROUP BY series ORDER BY MIN(sort_series) COLLATE NOCASE, series COLLATE NOCASE"))) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append({q.value(0).toString(), q.value(1).toInt()});
  }
  return out;
}

// ---------------------------------------------------------------- listing / search

std::optional<BookRecord> Library::book(qint64 id) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT %1 FROM books b WHERE b.id = ?").arg(QLatin1String(kBookCols)));
  q.addBindValue(id);
  if (q.exec() && q.next()) {
    return rowToBook(q);
  }
  return std::nullopt;
}

std::optional<BookRecord> Library::bookByHash(const QString& contentHash) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT %1 FROM books b WHERE b.content_hash = ? OR b.id IN "
                           "(SELECT book_id FROM book_formats WHERE content_hash = ?)").arg(QLatin1String(kBookCols)));
  q.addBindValue(contentHash);
  q.addBindValue(contentHash);
  if (q.exec() && q.next()) {
    return rowToBook(q);
  }
  return std::nullopt;
}

int Library::bookCount() const {
  QSqlQuery q(db());
  if (q.exec(QStringLiteral("SELECT COUNT(*) FROM books")) && q.next()) {
    return q.value(0).toInt();
  }
  return 0;
}

QByteArray Library::cover(qint64 id) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT cover_blob FROM books WHERE id = ?"));
  q.addBindValue(id);
  if (q.exec() && q.next()) {
    return q.value(0).toByteArray();
  }
  return {};
}

QList<BookRecord> Library::listBooks(const ListOptions& o) const {
  QList<BookRecord> out;
  const bool searching = !o.search.trimmed().isEmpty();
  QString match;
  if (searching) {
    match = ftsQueryFromText(o.search);
    if (match.isEmpty()) {
      return out;  // only punctuation: nothing can match
    }
  }
  const QString dir = (o.order == Qt::AscendingOrder) ? QStringLiteral("ASC") : QStringLiteral("DESC");
  QString sql = QStringLiteral("SELECT %1 FROM books b").arg(QLatin1String(kBookCols));
  if (searching) {
    sql += QStringLiteral(
        " JOIN (SELECT rowid AS rid, rank AS score FROM books_fts WHERE books_fts MATCH :match) s ON s.rid = b.id");
  }
  if (o.collectionId) {
    sql += QStringLiteral(" JOIN book_collections bc ON bc.book_id = b.id AND bc.collection_id = :cid");
  }
  QStringList where;
  if (!o.includeMissing) {
    where << QStringLiteral("b.missing = 0");
  }
  if (!o.author.isEmpty()) {
    where << QStringLiteral("b.author = :author");
  }
  if (!o.series.isEmpty()) {
    where << QStringLiteral("b.series = :series");
  }
  if (!where.isEmpty()) {
    sql += QStringLiteral(" WHERE ") + where.join(QStringLiteral(" AND "));
  }
  SortField sort = o.sort;
  if (sort == SortField::Relevance && !searching) {
    sort = SortField::Title;
  }
  switch (sort) {
    case SortField::Title:
      sql += QStringLiteral(" ORDER BY b.sort_title COLLATE NOCASE %1, b.id %1").arg(dir);
      break;
    case SortField::Author:
      // Books without an author always sort last.
      sql += QStringLiteral(" ORDER BY (b.sort_author = '') ASC, b.sort_author COLLATE NOCASE %1, "
                            "b.sort_title COLLATE NOCASE ASC, b.id ASC").arg(dir);
      break;
    case SortField::Series:
      // Books without a series sort last; within a series by its number, then title.
      sql += QStringLiteral(" ORDER BY (b.series = '') ASC, b.sort_series COLLATE NOCASE %1, "
                            "IFNULL(b.series_index, 1e9) %1, b.sort_title COLLATE NOCASE ASC, b.id ASC").arg(dir);
      break;
    case SortField::DateAdded:
      sql += QStringLiteral(" ORDER BY b.added_at %1, b.id %1").arg(dir);
      break;
    case SortField::LastOpened:
      sql += QStringLiteral(" ORDER BY IFNULL(b.last_opened_at, 0) %1, b.id %1").arg(dir);
      break;
    case SortField::Relevance:
      sql += QStringLiteral(" ORDER BY s.score ASC, b.sort_title COLLATE NOCASE ASC, b.id ASC");
      break;
  }
  sql += QStringLiteral(" LIMIT :limit OFFSET :offset");
  QSqlQuery q(db());
  q.prepare(sql);
  if (searching) {
    q.bindValue(QStringLiteral(":match"), match);
  }
  if (o.collectionId) {
    q.bindValue(QStringLiteral(":cid"), *o.collectionId);
  }
  if (!o.author.isEmpty()) {
    q.bindValue(QStringLiteral(":author"), o.author);
  }
  if (!o.series.isEmpty()) {
    q.bindValue(QStringLiteral(":series"), o.series);
  }
  q.bindValue(QStringLiteral(":limit"), o.limit);
  q.bindValue(QStringLiteral(":offset"), o.offset);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append(rowToBook(q));
  }
  return out;
}

QList<BookRecord> Library::continueReading(int limit) const {
  QList<BookRecord> out;
  QSqlQuery q(db());
  // A book is "in progress" by its ePub position or its PDF position, whichever was saved last.
  q.prepare(QStringLiteral("SELECT %1 FROM books b JOIN ("
                           " SELECT book_id, MAX(updated_at) AS u FROM ("
                           "  SELECT book_id, updated_at FROM reading_state WHERE finished = 0"
                           "  UNION ALL SELECT book_id, updated_at FROM pdf_state WHERE finished = 0)"
                           " GROUP BY book_id) rs ON rs.book_id = b.id "
                           "WHERE b.missing = 0 "
                           "ORDER BY rs.u DESC, b.id DESC LIMIT ?").arg(QLatin1String(kBookCols)));
  q.addBindValue(limit);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append(rowToBook(q));
  }
  return out;
}

// ---------------------------------------------------------------- reading state / bookmarks

bool Library::saveReadingState(const ReadingState& s) {
  const qint64 now = nowMs();
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO reading_state (book_id, spine_href, char_offset, progress, finished, updated_at) "
      "VALUES (?,?,?,?,?,?) "
      "ON CONFLICT(book_id) DO UPDATE SET spine_href = excluded.spine_href, "
      "char_offset = excluded.char_offset, progress = excluded.progress, "
      "finished = excluded.finished, updated_at = excluded.updated_at"));
  q.addBindValue(s.bookId);
  q.addBindValue(s.spineHref);
  q.addBindValue(s.charOffset);
  q.addBindValue(qBound(0.0, s.progress, 1.0));
  q.addBindValue(s.finished ? 1 : 0);
  q.addBindValue(now);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  QSqlQuery u(db());
  u.prepare(QStringLiteral("UPDATE books SET last_opened_at = ? WHERE id = ?"));
  u.addBindValue(now);
  u.addBindValue(s.bookId);
  if (!u.exec()) {
    return fail(u.lastError().text());
  }
  return tx.commit() || fail(db().lastError().text());
}

std::optional<ReadingState> Library::readingState(qint64 bookId) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT book_id, spine_href, char_offset, progress, finished, updated_at FROM reading_state WHERE book_id = ?"));
  q.addBindValue(bookId);
  if (!q.exec() || !q.next()) {
    return std::nullopt;
  }
  ReadingState s;
  s.bookId = q.value(0).toLongLong();
  s.spineHref = q.value(1).toString();
  s.charOffset = q.value(2).toLongLong();
  s.progress = q.value(3).toDouble();
  s.finished = q.value(4).toInt() != 0;
  s.updatedAt = q.value(5).toLongLong();
  return s;
}

bool Library::markOpened(qint64 bookId) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE books SET last_opened_at = ? WHERE id = ?"));
  q.addBindValue(nowMs());
  q.addBindValue(bookId);
  return q.exec() || fail(q.lastError().text());
}

qint64 Library::addBookmark(const Bookmark& b) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO bookmarks (book_id, spine_href, char_offset, snippet, label, note, created_at) VALUES (?,?,?,?,?,?,?)"));
  q.addBindValue(b.bookId);
  q.addBindValue(b.spineHref);
  q.addBindValue(b.charOffset);
  q.addBindValue(txt(b.snippet));
  q.addBindValue(txt(b.label));
  q.addBindValue(txt(b.note));
  q.addBindValue(nowMs());
  if (!q.exec()) {
    fail(q.lastError().text());
    return -1;
  }
  return q.lastInsertId().toLongLong();
}

QList<Bookmark> Library::bookmarks(qint64 bookId) const {
  QList<Bookmark> out;
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT id, book_id, spine_href, char_offset, snippet, label, created_at, note FROM bookmarks "
      "WHERE book_id = ? AND spine_href NOT LIKE 'pdf:%' ORDER BY created_at, id"));
  q.addBindValue(bookId);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Bookmark b;
    b.id = q.value(0).toLongLong();
    b.bookId = q.value(1).toLongLong();
    b.spineHref = q.value(2).toString();
    b.charOffset = q.value(3).toLongLong();
    b.snippet = q.value(4).toString();
    b.label = q.value(5).toString();
    b.createdAt = q.value(6).toLongLong();
    b.note = q.value(7).toString();
    out.append(b);
  }
  return out;
}

bool Library::updateBookmark(qint64 id, const QString& label, const QString& note) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE bookmarks SET label = ?, note = ? WHERE id = ?"));
  q.addBindValue(txt(label.simplified()));
  q.addBindValue(txt(note.trimmed()));
  q.addBindValue(id);
  return q.exec() || fail(q.lastError().text());
}

std::optional<Bookmark> Library::bookmarkNear(qint64 bookId, const QString& spineHref, qint64 offset,
                                              qint64 radius) const {
  std::optional<Bookmark> best;
  qint64 bestDist = radius + 1;
  for (const Bookmark& b : bookmarks(bookId)) {
    if (b.spineHref != spineHref) {
      continue;
    }
    const qint64 d = std::llabs(b.charOffset - offset);
    if (d <= radius && d < bestDist) {
      best = b;
      bestDist = d;
    }
  }
  return best;
}

QList<Bookmark> Library::allBookmarks(const QString& filter) const {
  QList<Bookmark> out;
  QSqlQuery q(db());
  QString sql = QStringLiteral(
      "SELECT m.id, m.book_id, m.spine_href, m.char_offset, m.snippet, m.label, m.created_at, m.note, b.title "
      "FROM bookmarks m JOIN books b ON b.id = m.book_id");
  const QString f = filter.trimmed();
  if (!f.isEmpty()) {
    sql += QStringLiteral(" WHERE m.label LIKE ? ESCAPE '\\' OR m.snippet LIKE ? ESCAPE '\\' OR m.note LIKE ? ESCAPE '\\' "
                          "OR b.title LIKE ? ESCAPE '\\'");
  }
  sql += QStringLiteral(" ORDER BY m.created_at DESC, m.id DESC");
  q.prepare(sql);
  if (!f.isEmpty()) {
    QString esc = f;
    esc.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('%'), QStringLiteral("\\%")).replace(QLatin1Char('_'), QStringLiteral("\\_"));
    const QString like = QStringLiteral("%") + esc + QStringLiteral("%");
    for (int i = 0; i < 4; ++i) {
      q.addBindValue(like);
    }
  }
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Bookmark b;
    b.id = q.value(0).toLongLong();
    b.bookId = q.value(1).toLongLong();
    b.spineHref = q.value(2).toString();
    b.charOffset = q.value(3).toLongLong();
    b.snippet = q.value(4).toString();
    b.label = q.value(5).toString();
    b.createdAt = q.value(6).toLongLong();
    b.note = q.value(7).toString();
    b.bookTitle = q.value(8).toString();
    out.append(b);
  }
  return out;
}

// ---- highlights and notes ----

namespace {
Annotation annotationFromRow(const QSqlQuery& q) {
  Annotation a;
  a.id = q.value(0).toLongLong();
  a.bookId = q.value(1).toLongLong();
  a.spineHref = q.value(2).toString();
  a.spineIndex = q.value(3).toInt();
  a.start = q.value(4).toLongLong();
  a.end = q.value(5).toLongLong();
  a.quote = q.value(6).toString();
  a.prefix = q.value(7).toString();
  a.suffix = q.value(8).toString();
  a.color = q.value(9).toString();
  a.note = q.value(10).toString();
  a.createdAt = q.value(11).toLongLong();
  a.updatedAt = q.value(12).toLongLong();
  return a;
}
const char* kAnnotationColumns =
    "a.id, a.book_id, a.spine_href, a.spine_index, a.start_offset, a.end_offset, a.quote, a.prefix, a.suffix, "
    "a.color, a.note, a.created_at, a.updated_at";
}  // namespace

qint64 Library::addAnnotation(const Annotation& a) {
  if (a.quote.isEmpty() || a.end <= a.start) {
    fail(QStringLiteral("empty annotation"));
    return -1;
  }
  Tx tx(db());
  if (!tx.started()) {
    fail(db().lastError().text());
    return -1;
  }
  const qint64 now = nowMs();
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO annotations (book_id, spine_href, spine_index, start_offset, end_offset, quote, prefix, suffix, "
      "color, note, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)"));
  q.addBindValue(a.bookId);
  q.addBindValue(a.spineHref);
  q.addBindValue(a.spineIndex);
  q.addBindValue(a.start);
  q.addBindValue(a.end);
  q.addBindValue(txt(a.quote));
  q.addBindValue(txt(a.prefix));
  q.addBindValue(txt(a.suffix));
  q.addBindValue(a.color.isEmpty() ? QStringLiteral("yellow") : a.color);
  q.addBindValue(txt(a.note.trimmed()));
  q.addBindValue(now);
  q.addBindValue(now);
  if (!q.exec()) {
    fail(q.lastError().text());
    return -1;
  }
  const qint64 id = q.lastInsertId().toLongLong();
  QSqlQuery f(db());
  f.prepare(QStringLiteral("INSERT INTO annotation_fts (rowid, note, quote) VALUES (?,?,?)"));
  f.addBindValue(id);
  f.addBindValue(txt(a.note.trimmed()));
  f.addBindValue(txt(a.quote));
  if (!f.exec() || !tx.commit()) {
    fail(f.lastError().text());
    return -1;
  }
  return id;
}

std::optional<Annotation> Library::annotation(qint64 id) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT %1 FROM annotations a WHERE a.id = ?").arg(QLatin1String(kAnnotationColumns)));
  q.addBindValue(id);
  if (q.exec() && q.next()) {
    return annotationFromRow(q);
  }
  return std::nullopt;
}

QList<Annotation> Library::annotations(qint64 bookId, const QString& spineHref) const {
  QList<Annotation> out;
  QSqlQuery q(db());
  QString sql = QStringLiteral("SELECT %1 FROM annotations a WHERE a.book_id = ?").arg(QLatin1String(kAnnotationColumns));
  sql += spineHref.isEmpty() ? QStringLiteral(" AND a.spine_href NOT LIKE 'pdf:%'") : QStringLiteral(" AND a.spine_href = ?");
  sql += QStringLiteral(" ORDER BY a.spine_index, a.start_offset, a.id");
  q.prepare(sql);
  q.addBindValue(bookId);
  if (!spineHref.isEmpty()) {
    q.addBindValue(spineHref);
  }
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append(annotationFromRow(q));
  }
  return out;
}

QList<Annotation> Library::pdfAnnotations(qint64 bookId) const {
  QList<Annotation> out;
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT %1 FROM annotations a WHERE a.book_id = ? AND a.spine_href LIKE 'pdf:%' "
                           "ORDER BY a.spine_index, a.start_offset, a.id")
                .arg(QLatin1String(kAnnotationColumns)));
  q.addBindValue(bookId);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append(annotationFromRow(q));
  }
  return out;
}

bool Library::updateAnnotation(qint64 id, const QString& color, const QString& note) {
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  const auto cur = annotation(id);
  if (!cur) {
    return fail(QStringLiteral("no such annotation"));
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE annotations SET color = ?, note = ?, updated_at = ? WHERE id = ?"));
  q.addBindValue(color.isEmpty() ? cur->color : color);
  q.addBindValue(txt(note.trimmed()));
  q.addBindValue(nowMs());
  q.addBindValue(id);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  QSqlQuery f(db());
  f.prepare(QStringLiteral("UPDATE annotation_fts SET note = ? WHERE rowid = ?"));
  f.addBindValue(txt(note.trimmed()));
  f.addBindValue(id);
  if (!f.exec()) {
    return fail(f.lastError().text());
  }
  return tx.commit() || fail(db().lastError().text());
}

bool Library::moveAnnotation(qint64 id, qint64 start, qint64 end, const QString& quote, const QString& prefix,
                             const QString& suffix) {
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "UPDATE annotations SET start_offset = ?, end_offset = ?, quote = ?, prefix = ?, suffix = ? WHERE id = ?"));
  q.addBindValue(start);
  q.addBindValue(end);
  q.addBindValue(txt(quote));
  q.addBindValue(txt(prefix));
  q.addBindValue(txt(suffix));
  q.addBindValue(id);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  QSqlQuery f(db());
  f.prepare(QStringLiteral("UPDATE annotation_fts SET quote = ? WHERE rowid = ?"));
  f.addBindValue(txt(quote));
  f.addBindValue(id);
  if (!f.exec()) {
    return fail(f.lastError().text());
  }
  return tx.commit() || fail(db().lastError().text());
}

bool Library::removeAnnotation(qint64 id) {
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  QSqlQuery f(db());
  f.prepare(QStringLiteral("DELETE FROM annotation_fts WHERE rowid = ?"));
  f.addBindValue(id);
  f.exec();
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM annotations WHERE id = ?"));
  q.addBindValue(id);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  return tx.commit() || fail(db().lastError().text());
}

int Library::annotationCount(qint64 bookId) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT COUNT(*) FROM annotations WHERE book_id = ?"));
  q.addBindValue(bookId);
  return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

QList<Annotation> Library::allAnnotations(const QString& search) const {
  QList<Annotation> out;
  QSqlQuery q(db());
  const bool searching = !search.trimmed().isEmpty();
  const QString words = searching ? ftsQueryFromText(search) : QString();
  if (searching && words.isEmpty()) {
    return out;  // only punctuation: nothing can match
  }
  QString sql = QStringLiteral("SELECT %1, b.title FROM annotations a JOIN books b ON b.id = a.book_id")
                    .arg(QLatin1String(kAnnotationColumns));
  if (!words.isEmpty()) {
    sql += QStringLiteral(" WHERE a.id IN (SELECT rowid FROM annotation_fts WHERE annotation_fts MATCH ?)");
  }
  sql += QStringLiteral(" ORDER BY b.sort_title COLLATE NOCASE, a.book_id, a.spine_index, a.start_offset, a.id");
  q.prepare(sql);
  if (!words.isEmpty()) {
    q.addBindValue(words);
  }
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Annotation a = annotationFromRow(q);
    a.bookTitle = q.value(13).toString();
    out.append(a);
  }
  return out;
}

bool Library::removeBookmark(qint64 id) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM bookmarks WHERE id = ?"));
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(QStringLiteral("no such bookmark"));
}

// ---------------------------------------------------------------- collections

qint64 Library::createCollection(const QString& name, CollectionKind kind) {
  const QString n = name.simplified();
  if (n.isEmpty()) {
    fail(QStringLiteral("collection name is empty"));
    return -1;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("INSERT INTO collections (name, kind) VALUES (?, ?)"));
  q.addBindValue(n);
  q.addBindValue(kindToString(kind));
  if (!q.exec()) {
    fail(q.lastError().text());
    return -1;
  }
  return q.lastInsertId().toLongLong();
}

bool Library::renameCollection(qint64 id, const QString& name) {
  const QString n = name.simplified();
  if (n.isEmpty()) {
    return fail(QStringLiteral("collection name is empty"));
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE collections SET name = ? WHERE id = ?"));
  q.addBindValue(n);
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(q.lastError().text().isEmpty()
                                                          ? QStringLiteral("no such collection")
                                                          : q.lastError().text());
}

bool Library::deleteCollection(qint64 id) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM collections WHERE id = ?"));
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(QStringLiteral("no such collection"));
}

QList<Collection> Library::collections() const {
  QList<Collection> out;
  QSqlQuery q(db());
  if (!q.exec(QStringLiteral(
          "SELECT c.id, c.name, c.kind, (SELECT COUNT(*) FROM book_collections bc WHERE bc.collection_id = c.id) "
          "FROM collections c ORDER BY c.kind, c.name COLLATE NOCASE"))) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Collection c;
    c.id = q.value(0).toLongLong();
    c.name = q.value(1).toString();
    c.kind = kindFromString(q.value(2).toString());
    c.bookCount = q.value(3).toInt();
    out.append(c);
  }
  return out;
}

bool Library::addToCollection(qint64 bookId, qint64 collectionId) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("INSERT OR IGNORE INTO book_collections (book_id, collection_id) VALUES (?, ?)"));
  q.addBindValue(bookId);
  q.addBindValue(collectionId);
  return q.exec() || fail(q.lastError().text());
}

bool Library::removeFromCollection(qint64 bookId, qint64 collectionId) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM book_collections WHERE book_id = ? AND collection_id = ?"));
  q.addBindValue(bookId);
  q.addBindValue(collectionId);
  return q.exec() || fail(q.lastError().text());
}

QList<Collection> Library::collectionsForBook(qint64 bookId) const {
  QList<Collection> out;
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT c.id, c.name, c.kind, (SELECT COUNT(*) FROM book_collections x WHERE x.collection_id = c.id) "
      "FROM collections c JOIN book_collections bc ON bc.collection_id = c.id WHERE bc.book_id = ? "
      "ORDER BY c.kind, c.name COLLATE NOCASE"));
  q.addBindValue(bookId);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Collection c;
    c.id = q.value(0).toLongLong();
    c.name = q.value(1).toString();
    c.kind = kindFromString(q.value(2).toString());
    c.bookCount = q.value(3).toInt();
    out.append(c);
  }
  return out;
}

// ---------------------------------------------------------------- in-book search

QList<TextHit> Library::searchInBook(qint64 bookId, const QString& query, int limit) const {
  QList<TextHit> out;
  const QString terms = ftsQueryFromText(query);
  if (terms.isEmpty()) {
    return out;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT spine_href, CAST(spine_index AS INTEGER) AS si, CAST(char_offset AS INTEGER) AS co, "
      "snippet(book_text_fts, 0, ?, ?, '\u2026', 24) "
      "FROM book_text_fts WHERE book_text_fts MATCH ? ORDER BY si, co LIMIT ?"));
  q.addBindValue(QString(kHitStart));
  q.addBindValue(QString(kHitEnd));
  q.addBindValue(QStringLiteral("scope : \"b%1\" AND body : (%2)").arg(bookId).arg(terms));
  q.addBindValue(limit);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    TextHit h;
    h.bookId = bookId;
    h.spineHref = q.value(0).toString();
    h.spineIndex = q.value(1).toInt();
    h.charOffset = q.value(2).toLongLong();
    h.snippet = q.value(3).toString();
    out.append(h);
  }
  return out;
}

// ---------------------------------------------------------------- watch folders

namespace {
WatchFolder rowToWatchFolder(const QSqlQuery& q) {
  WatchFolder w;
  w.id = q.value(0).toLongLong();
  w.path = q.value(1).toString();
  w.recursive = q.value(2).toInt() != 0;
  w.enabled = q.value(3).toInt() != 0;
  w.lastScan = q.value(4).toLongLong();
  w.requireMount = q.value(5).toInt() != 0;
  return w;
}
const char kWatchCols[] = "id, path, recursive, enabled, last_scan, require_mount";
}  // namespace

qint64 Library::addWatchFolder(const QString& path, bool recursive, bool requireMount) {
  const QString norm = QDir::cleanPath(QDir(path).absolutePath());
  QSqlQuery find(db());
  find.prepare(QStringLiteral("SELECT id FROM watch_folders WHERE path = ?"));
  find.addBindValue(norm);
  if (find.exec() && find.next()) {
    return find.value(0).toLongLong();
  }
  find.finish();
  QSqlQuery q(db());
  q.prepare(QStringLiteral("INSERT INTO watch_folders (path, recursive, enabled, require_mount) VALUES (?,?,1,?)"));
  q.addBindValue(norm);
  q.addBindValue(recursive ? 1 : 0);
  q.addBindValue(requireMount ? 1 : 0);
  if (!q.exec()) {
    fail(q.lastError().text());
    return -1;
  }
  return q.lastInsertId().toLongLong();
}

QList<WatchFolder> Library::watchFolders() const {
  QList<WatchFolder> out;
  QSqlQuery q(db());
  if (!q.exec(QStringLiteral("SELECT %1 FROM watch_folders ORDER BY id").arg(QLatin1String(kWatchCols)))) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    out.append(rowToWatchFolder(q));
  }
  return out;
}

std::optional<WatchFolder> Library::watchFolder(qint64 id) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT %1 FROM watch_folders WHERE id = ?").arg(QLatin1String(kWatchCols)));
  q.addBindValue(id);
  if (q.exec() && q.next()) {
    return rowToWatchFolder(q);
  }
  return std::nullopt;
}

bool Library::setWatchFolderEnabled(qint64 id, bool enabled) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE watch_folders SET enabled = ? WHERE id = ?"));
  q.addBindValue(enabled ? 1 : 0);
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(QStringLiteral("no such watch folder"));
}

bool Library::setWatchFolderOptions(qint64 id, bool recursive, bool requireMount) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE watch_folders SET recursive = ?, require_mount = ? WHERE id = ?"));
  q.addBindValue(recursive ? 1 : 0);
  q.addBindValue(requireMount ? 1 : 0);
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(QStringLiteral("no such watch folder"));
}

bool Library::removeWatchFolder(qint64 id) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("DELETE FROM watch_folders WHERE id = ?"));
  q.addBindValue(id);
  return (q.exec() && q.numRowsAffected() > 0) || fail(QStringLiteral("no such watch folder"));
}

bool Library::setWatchFolderLastScan(qint64 id, qint64 whenMs) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("UPDATE watch_folders SET last_scan = ? WHERE id = ?"));
  q.addBindValue(whenMs);
  q.addBindValue(id);
  return q.exec() || fail(q.lastError().text());
}

std::optional<WatchFileRecord> Library::watchFile(qint64 folderId, const QString& path) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT path, mtime, size, book_id, status, error FROM watch_files WHERE folder_id = ? AND path = ?"));
  q.addBindValue(folderId);
  q.addBindValue(path);
  if (!q.exec() || !q.next()) {
    return std::nullopt;
  }
  WatchFileRecord r;
  r.path = q.value(0).toString();
  r.mtime = q.value(1).toLongLong();
  r.size = q.value(2).toLongLong();
  if (!q.value(3).isNull()) {
    r.bookId = q.value(3).toLongLong();
  }
  r.status = q.value(4).toString();
  r.error = q.value(5).toString();
  return r;
}

bool Library::recordWatchFile(qint64 folderId, const WatchFileRecord& r) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO watch_files (folder_id, path, mtime, size, book_id, status, error) VALUES (?,?,?,?,?,?,?) "
      "ON CONFLICT(folder_id, path) DO UPDATE SET mtime = excluded.mtime, size = excluded.size, "
      "book_id = excluded.book_id, status = excluded.status, error = excluded.error"));
  q.addBindValue(folderId);
  q.addBindValue(r.path);
  q.addBindValue(r.mtime);
  q.addBindValue(r.size);
  q.addBindValue(r.bookId ? QVariant(*r.bookId) : QVariant(QMetaType(QMetaType::LongLong)));
  q.addBindValue(r.status);
  q.addBindValue(txt(r.error));
  return q.exec() || fail(q.lastError().text());
}

// ---------------------------------------------------------------- PDF books and linked formats (schema 5)

QList<BookFile> Library::bookFiles(qint64 bookId) const {
  QList<BookFile> out;
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT book_id, format, file_path, content_hash, size, page_count, added_at "
                           "FROM book_formats WHERE book_id = ? ORDER BY format"));
  q.addBindValue(bookId);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    BookFile f;
    f.bookId = q.value(0).toLongLong();
    f.format = q.value(1).toString();
    f.filePath = q.value(2).toString();
    f.contentHash = q.value(3).toString();
    f.size = q.value(4).toLongLong();
    f.pageCount = q.value(5).toInt();
    f.addedAt = q.value(6).toLongLong();
    out.append(f);
  }
  return out;
}

std::optional<BookFile> Library::bookFile(qint64 bookId, const QString& format) const {
  for (const BookFile& f : bookFiles(bookId)) {
    if (f.format == format) {
      return f;
    }
  }
  return std::nullopt;
}

std::optional<qint64> Library::linkTargetFor(const QString& title, const QString& author,
                                             const QString& format) const {
  const QString key = sortKeyForTitle(title);
  if (key.size() < 3) {
    return std::nullopt;  // "A", "1": too weak to link on
  }
  const QString authorKey = foldKey(author);
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT b.id, b.author FROM books b WHERE b.sort_title = ? AND NOT EXISTS "
                           "(SELECT 1 FROM book_formats f WHERE f.book_id = b.id AND f.format = ?) ORDER BY b.id"));
  q.addBindValue(key);
  q.addBindValue(format);
  if (!q.exec()) {
    return std::nullopt;
  }
  while (q.next()) {
    const QString other = foldKey(q.value(1).toString());
    // Same author, or one side does not say (PDF metadata often has no author).
    if (other.isEmpty() || authorKey.isEmpty() || other == authorKey) {
      return q.value(0).toLongLong();
    }
  }
  return std::nullopt;
}

bool Library::attachFormat(qint64 bookId, const BookFile& f, bool makePrimary) {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("INSERT INTO book_formats (book_id, format, file_path, content_hash, size, page_count, "
                           "added_at) VALUES (?,?,?,?,?,?,?)"));
  q.addBindValue(bookId);
  q.addBindValue(f.format);
  q.addBindValue(f.filePath);
  q.addBindValue(f.contentHash);
  q.addBindValue(f.size);
  q.addBindValue(f.pageCount);
  q.addBindValue(f.addedAt ? f.addedAt : nowMs());
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  if (f.format == QLatin1String("pdf")) {
    QSqlQuery u(db());
    u.prepare(QStringLiteral("UPDATE books SET page_count = ? WHERE id = ?"));
    u.addBindValue(f.pageCount);
    u.addBindValue(bookId);
    u.exec();
  }
  if (makePrimary) {
    QSqlQuery u(db());
    u.prepare(QStringLiteral("UPDATE books SET file_path = ?, content_hash = ?, size = ?, format = ?, missing = 0 "
                             "WHERE id = ?"));
    u.addBindValue(f.filePath);
    u.addBindValue(f.contentHash);
    u.addBindValue(f.size);
    u.addBindValue(f.format);
    u.addBindValue(bookId);
    if (!u.exec()) {
      return fail(u.lastError().text());
    }
  }
  return true;
}

ImportResult Library::importPdfFile(QString* tmpPath, const QString& srcPath, const QString& hex, qint64 total,
                                    std::optional<qint64> sourceId, bool linkMatching) {
  ImportResult res;
  auto failWith = [&](const QString& msg) {
    res.status = ImportResult::Status::Failed;
    res.error = msg;
    lastError_ = msg;
    return res;
  };
  const QFileInfo srcInfo(srcPath);
  QString parseError;
  auto pdf = PdfBook::open(*tmpPath, &parseError);
  if (!pdf) {
    return failWith(QStringLiteral("cannot import %1: %2").arg(srcInfo.fileName(), parseError));
  }
  const PdfMetadata meta = pdf->metadata();
  // PDF titles are often junk ("Microsoft Word - draft3.doc", "untitled"): fall back to the file name.
  QString title = meta.title;
  if (title.isEmpty() || title.startsWith(QLatin1String("Microsoft Word")) ||
      title.compare(QLatin1String("untitled"), Qt::CaseInsensitive) == 0) {
    title = titleFromFileName(srcPath);
  }
  const QString author = meta.author;
  const int pages = pdf->pageCount();
  QByteArray coverBytes;
  {
    const QImage cover = pdf->coverImage();
    if (!cover.isNull()) {
      QByteArray png;
      QBuffer b(&png);
      b.open(QIODevice::WriteOnly);
      cover.save(&b, "PNG");
      coverBytes = scaledCoverFromImageData(png);
    }
  }
  bool coverGenerated = false;
  if (coverBytes.isEmpty()) {
    coverBytes = generatedCoverTile(title, author);
    coverGenerated = true;
  }
  qint64 wordCount = 0;
  const QList<ChunkRow> rows = pdfChunkRows(*pdf, &wordCount);
  pdf.reset();
  const std::optional<qint64> linkTo =
      linkMatching ? linkTargetFor(title, author, QStringLiteral("pdf")) : std::nullopt;

  const QString dest = QDir(options_.booksDir)
                           .filePath(hex.left(16) + QLatin1Char('-') + safeFileStem(srcInfo.completeBaseName()) +
                                     QStringLiteral(".pdf"));
  if (QFile::exists(dest)) {
    QFile::remove(dest);
  }
  if (!QFile::rename(*tmpPath, dest)) {
    return failWith(QStringLiteral("cannot store %1").arg(dest));
  }
  tmpPath->clear();

  Tx tx(db());
  if (!tx.started()) {
    QFile::remove(dest);
    return failWith(QStringLiteral("cannot start transaction: %1").arg(db().lastError().text()));
  }
  BookFile f;
  f.format = QStringLiteral("pdf");
  f.filePath = dest;
  f.contentHash = hex;
  f.size = total;
  f.pageCount = pages;
  f.addedAt = nowMs();
  qint64 bookId = 0;
  if (linkTo) {
    bookId = *linkTo;
    f.bookId = bookId;
    if (!attachFormat(bookId, f, false)) {
      const QString why = lastError_;
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot link the PDF: %1").arg(why));
    }
    res.linked = true;
  } else {
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "INSERT INTO books (uuid, content_hash, file_path, title, sort_title, author, sort_author, "
        " description, cover_blob, cover_generated, size, added_at, source_id, missing, word_count, format, page_count)"
        " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,0,?,'pdf',?)"));
    q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    q.addBindValue(hex);
    q.addBindValue(dest);
    q.addBindValue(txt(title));
    q.addBindValue(txt(sortKeyForTitle(title)));
    q.addBindValue(txt(author));
    q.addBindValue(txt(sortKeyForAuthor(author.section(QLatin1Char(','), 0, 0).trimmed())));
    q.addBindValue(txt(meta.subject));
    q.addBindValue(coverBytes);
    q.addBindValue(coverGenerated ? 1 : 0);
    q.addBindValue(total);
    q.addBindValue(nowMs());
    q.addBindValue(sourceId ? QVariant(*sourceId) : QVariant(QMetaType(QMetaType::LongLong)));
    q.addBindValue(std::max<qint64>(wordCount, 1));
    q.addBindValue(pages);
    if (!q.exec()) {
      const QString why = q.lastError().text();
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot add book: %1").arg(why));
    }
    bookId = q.lastInsertId().toLongLong();
    q.finish();
    f.bookId = bookId;
    QSqlQuery fq(db());
    fq.prepare(QStringLiteral("INSERT INTO book_formats (book_id, format, file_path, content_hash, size, page_count, "
                              "added_at) VALUES (?,?,?,?,?,?,?)"));
    for (const QVariant& v : {QVariant(bookId), QVariant(f.format), QVariant(dest), QVariant(hex), QVariant(total),
                              QVariant(pages), QVariant(f.addedAt)}) {
      fq.addBindValue(v);
    }
    if (!fq.exec() || !indexBook(bookId, title, author, QString())) {
      const QString why = fq.lastError().text().isEmpty() ? lastError_ : fq.lastError().text();
      QFile::remove(dest);
      return failWith(QStringLiteral("cannot add book: %1").arg(why));
    }
  }
  if (importProgress_) {
    importProgress_(ImportPhase::Indexing, title);
  }
  QString err;
  if (!insertChunkRowsScoped(db(), QStringLiteral("p%1").arg(bookId), rows, &err) || !tx.commit()) {
    QFile::remove(dest);
    return failWith(QStringLiteral("cannot index book: %1").arg(err.isEmpty() ? db().lastError().text() : err));
  }
  res.status = ImportResult::Status::Imported;
  res.bookId = bookId;
  return res;
}

bool Library::linkBooks(qint64 keep, qint64 other) {
  if (keep == other) {
    return fail(QStringLiteral("cannot link a book to itself"));
  }
  const auto a = book(keep);
  const auto b = book(other);
  if (!a || !b) {
    return fail(QStringLiteral("no such book"));
  }
  for (const QString& f : b->formats) {
    if (a->hasFormat(f)) {
      return fail(QStringLiteral("both books have a %1").arg(f.toUpper()));
    }
  }
  const QList<BookFile> moving = bookFiles(other);
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  QSqlQuery q(db());
  auto run = [&](const QString& sql) {
    q.prepare(sql);
    q.addBindValue(keep);
    q.addBindValue(other);
    return q.exec();
  };
  bool ok = run(QStringLiteral("UPDATE book_formats SET book_id = ? WHERE book_id = ?")) &&
            run(QStringLiteral("UPDATE bookmarks SET book_id = ? WHERE book_id = ?")) &&
            run(QStringLiteral("UPDATE annotations SET book_id = ? WHERE book_id = ?")) &&
            run(QStringLiteral("INSERT OR IGNORE INTO book_collections (book_id, collection_id) "
                               "SELECT ?, collection_id FROM book_collections WHERE book_id = ?"));
  // Positions: the moved format's own state follows it, unless keep already has one.
  if (ok && b->hasFormat(QStringLiteral("pdf"))) {
    ok = run(QStringLiteral("INSERT OR IGNORE INTO pdf_state (book_id, page, page_y, zoom, fit, progress, finished, "
                            "updated_at) SELECT ?, page, page_y, zoom, fit, progress, finished, updated_at "
                            "FROM pdf_state WHERE book_id = ?"));
  }
  if (ok && b->hasFormat(QStringLiteral("epub"))) {
    ok = run(QStringLiteral("INSERT OR IGNORE INTO reading_state (book_id, spine_href, char_offset, progress, "
                            "finished, updated_at) SELECT ?, spine_href, char_offset, progress, finished, updated_at "
                            "FROM reading_state WHERE book_id = ?"));
  }
  if (!ok) {
    return fail(q.lastError().text());
  }
  // Text index rows: re-scope the other book's ePub ("b") / PDF ("p") text to keep.
  for (const QString& prefix : {QStringLiteral("b"), QStringLiteral("p")}) {
    QSqlQuery t(db());
    t.prepare(QStringLiteral("UPDATE book_text_fts SET scope = ? WHERE rowid IN "
                             "(SELECT rowid FROM book_text_fts WHERE book_text_fts MATCH ?)"));
    t.addBindValue(prefix + QString::number(keep));
    t.addBindValue(QStringLiteral("scope : \"%1%2\"").arg(prefix).arg(other));
    if (!t.exec()) {
      return fail(t.lastError().text());
    }
  }
  for (const BookFile& f : moving) {
    if (f.format == QLatin1String("pdf")) {
      QSqlQuery u(db());
      u.prepare(QStringLiteral("UPDATE books SET page_count = ? WHERE id = ?"));
      u.addBindValue(f.pageCount);
      u.addBindValue(keep);
      u.exec();
    } else if (f.format == QLatin1String("epub")) {
      // The ePub becomes the primary file (see schema 5).
      QSqlQuery u(db());
      u.prepare(QStringLiteral("UPDATE books SET file_path = ?, content_hash = ?, size = ?, format = 'epub' "
                               "WHERE id = ?"));
      u.addBindValue(f.filePath);
      u.addBindValue(QStringLiteral("linked:") + f.contentHash);  // books.content_hash is UNIQUE; freed below
      u.addBindValue(f.size);
      u.addBindValue(keep);
      if (!u.exec()) {
        return fail(u.lastError().text());
      }
    }
  }
  {
    QSqlQuery d(db());
    d.prepare(QStringLiteral("DELETE FROM books_fts WHERE rowid = ?"));
    d.addBindValue(other);
    d.exec();
    QSqlQuery r(db());
    r.prepare(QStringLiteral("DELETE FROM books WHERE id = ?"));
    r.addBindValue(other);
    if (!r.exec()) {
      return fail(r.lastError().text());
    }
  }
  for (const BookFile& f : moving) {
    if (f.format == QLatin1String("epub")) {
      QSqlQuery u(db());
      u.prepare(QStringLiteral("UPDATE books SET content_hash = ? WHERE id = ?"));
      u.addBindValue(f.contentHash);
      u.addBindValue(keep);
      if (!u.exec()) {
        return fail(u.lastError().text());
      }
    }
  }
  return tx.commit() || fail(db().lastError().text());
}

bool Library::savePdfState(const PdfState& s) {
  const qint64 now = nowMs();
  Tx tx(db());
  if (!tx.started()) {
    return fail(db().lastError().text());
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "INSERT INTO pdf_state (book_id, page, page_y, zoom, fit, progress, finished, updated_at) "
      "VALUES (?,?,?,?,?,?,?,?) ON CONFLICT(book_id) DO UPDATE SET page = excluded.page, page_y = excluded.page_y, "
      "zoom = excluded.zoom, fit = excluded.fit, progress = excluded.progress, finished = excluded.finished, "
      "updated_at = excluded.updated_at"));
  q.addBindValue(s.bookId);
  q.addBindValue(std::max(0, s.page));
  q.addBindValue(qBound(0.0, s.pageY, 1.0));
  q.addBindValue(qBound(0.1, s.zoom, 8.0));
  q.addBindValue(s.fit.isEmpty() ? QStringLiteral("width") : s.fit);
  q.addBindValue(qBound(0.0, s.progress, 1.0));
  q.addBindValue(s.finished ? 1 : 0);
  q.addBindValue(now);
  if (!q.exec()) {
    return fail(q.lastError().text());
  }
  QSqlQuery u(db());
  u.prepare(QStringLiteral("UPDATE books SET last_opened_at = ? WHERE id = ?"));
  u.addBindValue(now);
  u.addBindValue(s.bookId);
  u.exec();
  return tx.commit() || fail(db().lastError().text());
}

std::optional<PdfState> Library::pdfState(qint64 bookId) const {
  QSqlQuery q(db());
  q.prepare(QStringLiteral("SELECT book_id, page, page_y, zoom, fit, progress, finished, updated_at FROM pdf_state "
                           "WHERE book_id = ?"));
  q.addBindValue(bookId);
  if (!q.exec() || !q.next()) {
    return std::nullopt;
  }
  PdfState s;
  s.bookId = q.value(0).toLongLong();
  s.page = q.value(1).toInt();
  s.pageY = q.value(2).toDouble();
  s.zoom = q.value(3).toDouble();
  s.fit = q.value(4).toString();
  s.progress = q.value(5).toDouble();
  s.finished = q.value(6).toInt() != 0;
  s.updatedAt = q.value(7).toLongLong();
  return s;
}

QList<TextHit> Library::searchInPdf(qint64 bookId, const QString& query, int limit) const {
  QList<TextHit> out;
  const QString terms = ftsQueryFromText(query);
  if (terms.isEmpty()) {
    return out;
  }
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT spine_href, CAST(spine_index AS INTEGER) AS si, CAST(char_offset AS INTEGER) AS co, "
      "snippet(book_text_fts, 0, ?, ?, '\u2026', 24) "
      "FROM book_text_fts WHERE book_text_fts MATCH ? ORDER BY si, co LIMIT ?"));
  q.addBindValue(QString(kHitStart));
  q.addBindValue(QString(kHitEnd));
  q.addBindValue(QStringLiteral("scope : \"p%1\" AND body : (%2)").arg(bookId).arg(terms));
  q.addBindValue(limit);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    TextHit h;
    h.bookId = bookId;
    h.spineHref = q.value(0).toString();
    h.spineIndex = q.value(1).toInt();
    h.charOffset = q.value(2).toLongLong();
    h.snippet = q.value(3).toString();
    out.append(h);
  }
  return out;
}

QList<Bookmark> Library::pdfBookmarks(qint64 bookId) const {
  QList<Bookmark> out;
  QSqlQuery q(db());
  q.prepare(QStringLiteral(
      "SELECT id, book_id, spine_href, char_offset, snippet, label, created_at, note FROM bookmarks "
      "WHERE book_id = ? AND spine_href LIKE 'pdf:%' ORDER BY created_at, id"));
  q.addBindValue(bookId);
  if (!q.exec()) {
    fail(q.lastError().text());
    return out;
  }
  while (q.next()) {
    Bookmark b;
    b.id = q.value(0).toLongLong();
    b.bookId = q.value(1).toLongLong();
    b.spineHref = q.value(2).toString();
    b.charOffset = q.value(3).toLongLong();
    b.snippet = q.value(4).toString();
    b.label = q.value(5).toString();
    b.createdAt = q.value(6).toLongLong();
    b.note = q.value(7).toString();
    out.append(b);
  }
  std::sort(out.begin(), out.end(), [](const Bookmark& x, const Bookmark& y) {
    return pdfPageFromHref(x.spineHref) < pdfPageFromHref(y.spineHref);
  });
  return out;
}

}  // namespace zreader
