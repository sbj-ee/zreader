#pragma once

#include <QByteArray>
#include <QChar>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace zreader {

// Markers around matched terms in search snippets (private-use characters, so
// they cannot clash with book text). The UI escapes the text, then swaps them
// for its own highlight markup.
inline constexpr QChar kHitStart = QChar(0xE000);
inline constexpr QChar kHitEnd = QChar(0xE001);

struct BookRecord {
  qint64 id = 0;
  QString uuid;
  QString contentHash;  // sha256 hex of the ePub file
  QString filePath;     // the managed copy inside the books dir
  QString title;
  QString sortTitle;
  QString author;       // authors joined with ", "; empty when unknown
  QString sortAuthor;
  QString language;
  QString publisher;
  QString description;
  QString identifier;
  bool coverGenerated = false;  // true when the cover is a generated tile
  qint64 size = 0;
  qint64 addedAt = 0;                 // ms since epoch
  std::optional<qint64> lastOpenedAt;  // ms since epoch
  std::optional<qint64> sourceId;      // watch folder it came from; none for a manual import
  bool missing = false;                // the managed file has disappeared
  QString series;                      // empty when none
  QString sortSeries;
  std::optional<double> seriesIndex;   // position in the series (2, 2.5 ...)
  bool edited = false;                 // metadata or cover differs from the ePub's own (see resetMetadata)
  bool coverCustom = false;            // the cover was chosen by the user
  qint64 wordCount = 0;                // words in the book (0 = not measured yet); sets a spine's thickness
  QString format = QStringLiteral("epub");  // the primary file's format: "epub" when the book has one, else "pdf"
  int pageCount = 0;                   // pages of the PDF, when the book has one
  QStringList formats;                 // every format the book has ("epub", "pdf"), ePub first
  bool hasFormat(const QString& f) const { return formats.contains(f); }
};

// One file of a book (schema 5): a book has at most one per format.
struct BookFile {
  qint64 bookId = 0;
  QString format;  // "epub" or "pdf"
  QString filePath;
  QString contentHash;
  qint64 size = 0;
  int pageCount = 0;
  qint64 addedAt = 0;
};

// Where a PDF was left (schema 5, pdf_state).
struct PdfState {
  qint64 bookId = 0;
  int page = 0;          // 0-based
  double pageY = 0.0;    // 0..1 down the page at the top of the view
  double zoom = 1.0;     // only used with fit "custom"
  QString fit = QStringLiteral("width");  // "width", "page" or "custom"
  double progress = 0.0;
  bool finished = false;
  qint64 updatedAt = 0;
};

// The spine_href of a PDF bookmark / search hit on a 0-based page, and back (-1 when it is not one).
QString pdfPageHref(int page);
int pdfPageFromHref(const QString& href);

// The metadata a user can edit. Stored in the library database only; the ePub copy is never modified.
struct BookMetadata {
  QString title;
  QString author;       // authors joined with ", "
  QString series;
  std::optional<double> seriesIndex;
  QString language;
  QString description;
  bool operator==(const BookMetadata& o) const = default;
};

// One change applied to several books at once (set fields are written, unset ones left alone).
struct BulkEdit {
  std::optional<QString> author;
  std::optional<QString> series;
  std::optional<QString> language;
  QStringList addTags;     // tag names; a missing tag is created
  QStringList removeTags;
};

struct NameCount {
  QString name;
  int count = 0;
};

enum class SortField { Title, Author, DateAdded, LastOpened, Series, Relevance };

struct ListOptions {
  SortField sort = SortField::Title;
  Qt::SortOrder order = Qt::AscendingOrder;
  QString search;                          // title/author search; empty = everything
  std::optional<qint64> collectionId;      // restrict to a tag/shelf
  QString author;                          // restrict to this exact author string (empty = any)
  QString series;                          // restrict to this series (empty = any)
  bool includeMissing = true;
  int limit = -1;
  int offset = 0;
};

struct ReadingState {
  qint64 bookId = 0;
  QString spineHref;     // zip path of the spine item
  qint64 charOffset = 0;  // offset into that chapter's extracted text
  double progress = 0.0;  // 0..1 across the whole book
  bool finished = false;
  qint64 updatedAt = 0;   // set by the library on save
};

struct Bookmark {
  qint64 id = 0;
  qint64 bookId = 0;
  QString spineHref;
  qint64 charOffset = 0;
  QString snippet;
  QString label;
  qint64 createdAt = 0;
  QString note;       // the reader's own note on the bookmark
  QString bookTitle;  // filled by the library-wide lists only
};

// A highlight (with an optional note). Anchored by chapter + text quote + UTF-16 offsets in the chapter text,
// never by position on screen; see core/Anchor.hpp.
struct Annotation {
  qint64 id = 0;
  qint64 bookId = 0;
  QString spineHref;
  int spineIndex = 0;     // reading order of the chapter
  qint64 start = 0;       // UTF-16 offsets into the chapter text (end exclusive)
  qint64 end = 0;
  QString quote;          // the highlighted text
  QString prefix;         // the text just before and after it, to find it again
  QString suffix;
  QString color = QStringLiteral("yellow");
  QString note;
  qint64 createdAt = 0;
  qint64 updatedAt = 0;
  QString bookTitle;      // filled by the library-wide lists only
};

// Counts for the "Library Statistics" window.
struct LibraryStats {
  int books = 0;
  int missing = 0;            // the managed file has disappeared
  int finished = 0;
  int inProgress = 0;         // has a saved position, not finished
  int authors = 0;            // distinct non-empty author strings
  int tags = 0;
  int shelves = 0;
  int bookmarks = 0;
  int watchFolders = 0;
  qint64 booksBytes = 0;      // sum of the managed copies' sizes
  qint64 indexedChunks = 0;   // rows in the in-book text index
  qint64 databaseBytes = 0;   // library.db on disk
  int schemaVersion = 0;
};

enum class CollectionKind { Tag, Shelf };

struct Collection {
  qint64 id = 0;
  QString name;
  CollectionKind kind = CollectionKind::Tag;
  int bookCount = 0;
};

struct TextHit {
  qint64 bookId = 0;
  QString spineHref;
  int spineIndex = 0;
  qint64 charOffset = 0;  // start of the matching chunk in the chapter text
  QString snippet;        // with kHitStart/kHitEnd around matches
};

struct WatchFolder {
  qint64 id = 0;
  QString path;
  bool recursive = true;
  bool enabled = true;
  qint64 lastScan = 0;  // ms since epoch; 0 = never
  bool requireMount = false;
};

struct WatchFileRecord {
  QString path;
  qint64 mtime = 0;  // ms since epoch
  qint64 size = 0;
  std::optional<qint64> bookId;
  QString status;  // "imported", "duplicate" or "failed"
  QString error;
};

struct ImportResult {
  enum class Status { Imported, Duplicate, Failed };
  Status status = Status::Failed;
  qint64 bookId = 0;  // the new book, or the existing one for a duplicate
  QString error;
  bool linked = false;  // the file became the other format of an existing book (bookId)
  bool ok() const { return status != Status::Failed; }
};

// The managed library: a SQLite database plus a folder of copied ePubs.
// Single-threaded: use a Library from the thread that created it.
class Library {
 public:
  struct Options {
    QString dbPath;     // default: <data dir>/library.db
    QString booksDir;   // default: <data dir>/books
  };

  // ~/.local/share/zreader (Linux) or ~/Library/Application Support/zreader (macOS).
  static QString defaultDataDir();
  static QString defaultDbPath();
  static QString defaultBooksDir();

  explicit Library(Options options = {});
  ~Library();
  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

  // Creates the folders, opens the database and runs migrations.
  bool open(QString* error = nullptr);
  bool isOpen() const;
  QString lastError() const { return lastError_; }
  QString dbPath() const { return options_.dbPath; }
  QString booksDir() const { return options_.booksDir; }
  int schemaVersion() const;

  // For tests: replace the millisecond clock used for timestamps.
  void setClock(std::function<qint64()> clock) { clock_ = std::move(clock); }
  qint64 nowMs() const;

  // ---- import ----
  // Progress of importBook(): "Importing" while the file is copied/parsed, then "Indexing" while the
  // title/author and chapter text go into the search index. Called on the importing thread.
  enum class ImportPhase { Importing, Indexing };
  using ImportProgress = std::function<void(ImportPhase phase, const QString& title)>;
  void setImportProgress(ImportProgress fn) { importProgress_ = std::move(fn); }
  // Copies the ePub into booksDir (read-only on the source), dedupes by sha256,
  // fills metadata (OPF, then the file name), stores a scaled cover or a
  // generated tile, and indexes title/author and chapter text.
  // Imports an ePub or a PDF (told apart by content, not by name). A PDF or ePub whose title and author match a
  // book that lacks that format is linked to it (one book, two formats) unless linkMatching is false.
  ImportResult importBook(const QString& path, std::optional<qint64> sourceId = std::nullopt,
                          bool linkMatching = true);
  // The files of a book (ePub first), and one of them.
  QList<BookFile> bookFiles(qint64 bookId) const;
  std::optional<BookFile> bookFile(qint64 bookId, const QString& format) const;
  // Makes `other` a format of `keep`: its files move to `keep` and the `other` row goes (its tags and shelves are
  // added to keep's). Fails if both have the same format. Reading positions of the moved format are kept.
  bool linkBooks(qint64 keep, qint64 other);
  // The book an import of `format` with this title/author would be linked to, if any.
  std::optional<qint64> linkTargetFor(const QString& title, const QString& author, const QString& format) const;
  bool savePdfState(const PdfState& state);  // also stamps last_opened_at
  std::optional<PdfState> pdfState(qint64 bookId) const;
  // Hits in a book's PDF text, in page order (spineIndex = 0-based page, spineHref = pdfPageHref(page)).
  QList<TextHit> searchInPdf(qint64 bookId, const QString& query, int limit = 500) const;
  // The PDF bookmarks of a book (bookmarks() lists only the ePub ones).
  QList<Bookmark> pdfBookmarks(qint64 bookId) const;
  // Removes a book and its state/bookmarks/index entries; optionally its managed file.
  bool removeBook(qint64 id, bool deleteFile = true);
  // Re-checks every managed file and updates the missing flag. Returns how many are missing.
  int refreshMissing();
  // Removes every book whose managed file has disappeared (state, bookmarks and index go with it).
  // Returns how many were removed.
  int removeMissingBooks();
  // Rebuilds the title/author index and the in-book text index from the managed ePubs. A book whose file is
  // missing keeps its text index and only gets its title/author entry rebuilt. Returns the number of books
  // processed, or -1 on a database error. progress(done, total, title) is called before each book.
  using IndexProgress = std::function<void(int done, int total, const QString& title)>;
  int rebuildSearchIndex(const IndexProgress& progress = {});
  LibraryStats statistics() const;

  // ---- metadata editing (database only; the ePub copy is never touched) ----
  // Replaces the editable fields. The first edit of a book records the ePub's own values (read from the file)
  // so resetMetadata() can restore them; sort keys and the search index follow. False when nothing could be written.
  bool updateMetadata(qint64 bookId, const BookMetadata& metadata);
  // Applies the same change to several books in one transaction. Returns how many books were changed.
  int bulkEdit(const QList<qint64>& bookIds, const BulkEdit& edit);
  // Sets exactly these tags (names) on the book: missing tags are created, other tags are removed. Shelves are untouched.
  bool setBookTags(qint64 bookId, const QStringList& tagNames);
  // Gives the book a cover from image data (any format Qt decodes, scaled like imported covers). False if undecodable.
  bool setCover(qint64 bookId, const QByteArray& imageData);
  // Back to the ePub's own cover (its embedded image, else the generated tile).
  bool resetCover(qint64 bookId);
  // Back to the ePub's own title, authors, series, language, description and cover. Tags and shelves are kept.
  bool resetMetadata(qint64 bookId);
  // What the ePub itself says (from the recorded original, else read from the file, else the current values).
  std::optional<BookMetadata> originalMetadata(qint64 bookId) const;
  // The cover the ePub itself provides (embedded image, else the generated tile).
  QByteArray originalCover(qint64 bookId) const;
  static BookMetadata metadataOf(const BookRecord& book);
  // Distinct authors / series with their book counts (A-Z, books without one left out).
  QList<NameCount> authors() const;
  QList<NameCount> seriesList() const;

  // ---- listing / search ----
  std::optional<BookRecord> book(qint64 id) const;
  std::optional<BookRecord> bookByHash(const QString& contentHash) const;
  QList<BookRecord> listBooks(const ListOptions& options = {}) const;
  int bookCount() const;
  // Word counts for the shelf view. Books imported before schema 4 have none; this measures them from their
  // files (at most `limit` books, -1 = all) and returns how many it measured. A book whose file is missing or
  // unreadable is skipped. `progress(done, total)` may return false to stop early.
  int backfillWordCounts(int limit = -1, const std::function<bool(int, int)>& progress = {});
  int booksWithoutWordCount() const;
  bool setWordCount(qint64 bookId, qint64 words);
  QByteArray cover(qint64 id) const;  // JPEG/PNG bytes (never empty for a stored book)
  // "Continue reading": unfinished books with a saved position, most recent first.
  QList<BookRecord> continueReading(int limit = 20) const;

  // ---- reading state / bookmarks ----
  bool saveReadingState(const ReadingState& state);  // also stamps last_opened_at
  std::optional<ReadingState> readingState(qint64 bookId) const;
  bool markOpened(qint64 bookId);
  qint64 addBookmark(const Bookmark& bookmark);  // returns the new id, or -1
  QList<Bookmark> bookmarks(qint64 bookId) const;
  bool removeBookmark(qint64 id);
  bool updateBookmark(qint64 id, const QString& label, const QString& note);
  // A bookmark in the same chapter within `radius` characters of `offset` (the nearest), if any.
  std::optional<Bookmark> bookmarkNear(qint64 bookId, const QString& spineHref, qint64 offset, qint64 radius) const;
  // Bookmarks of every book (newest first), optionally only those whose label, snippet, note or book title
  // contains `filter`. Each carries its book title.
  QList<Bookmark> allBookmarks(const QString& filter = QString()) const;

  // ---- highlights and notes ----
  qint64 addAnnotation(const Annotation& annotation);  // returns the new id, or -1
  std::optional<Annotation> annotation(qint64 id) const;
  // One book's annotations in reading order (chapter, then position); optionally only one chapter. Without a
  // chapter these are the ePub ones only; pdfAnnotations() lists the PDF's (spine_href "pdf:page:<n>").
  QList<Annotation> annotations(qint64 bookId, const QString& spineHref = QString()) const;
  QList<Annotation> pdfAnnotations(qint64 bookId) const;
  bool updateAnnotation(qint64 id, const QString& color, const QString& note);
  // Re-anchors (after the offsets were found to be stale): new range, quote and context.
  bool moveAnnotation(qint64 id, qint64 start, qint64 end, const QString& quote, const QString& prefix,
                      const QString& suffix);
  bool removeAnnotation(qint64 id);
  int annotationCount(qint64 bookId) const;
  // Annotations of every book, optionally those whose note or quote match the words of `search` (prefix match,
  // all words), best/newest first. Each carries its book title.
  QList<Annotation> allAnnotations(const QString& search = QString()) const;

  // ---- tags and shelves ----
  qint64 createCollection(const QString& name, CollectionKind kind);  // -1 on error/duplicate
  bool renameCollection(qint64 id, const QString& name);
  bool deleteCollection(qint64 id);
  QList<Collection> collections() const;
  bool addToCollection(qint64 bookId, qint64 collectionId);
  bool removeFromCollection(qint64 bookId, qint64 collectionId);
  QList<Collection> collectionsForBook(qint64 bookId) const;

  // ---- in-book search ----
  // Hits in reading order. Every query word must match (prefix match) in the
  // same paragraph-sized chunk.
  QList<TextHit> searchInBook(qint64 bookId, const QString& query, int limit = 500) const;

  // ---- watch folders (the scanner lives in WatchScanner) ----
  qint64 addWatchFolder(const QString& path, bool recursive = true, bool requireMount = false);
  QList<WatchFolder> watchFolders() const;
  std::optional<WatchFolder> watchFolder(qint64 id) const;
  bool setWatchFolderEnabled(qint64 id, bool enabled);
  bool setWatchFolderOptions(qint64 id, bool recursive, bool requireMount);
  bool removeWatchFolder(qint64 id);
  bool setWatchFolderLastScan(qint64 id, qint64 whenMs);
  std::optional<WatchFileRecord> watchFile(qint64 folderId, const QString& path) const;
  bool recordWatchFile(qint64 folderId, const WatchFileRecord& record);

  // ---- helpers exposed for tests / UI ----
  // Title shown when the OPF has none: the file name without extension, with
  // underscores/dots-as-spaces tidied.
  static QString titleFromFileName(const QString& path);
  // Lower-cased, accent-folded, leading-article-stripped key for sorting titles.
  static QString sortKeyForTitle(const QString& title);
  // "Ada Lovelace" -> "lovelace ada"; "Hopper, Grace" stays "hopper, grace".
  static QString sortKeyForAuthor(const QString& author);
  // FTS5 query from user text: every word becomes a quoted prefix term. Empty if no words.
  static QString ftsQueryFromText(const QString& text);

 private:
  bool fail(const QString& message) const;
  QSqlDatabase db() const;
  bool indexBook(qint64 bookId, const QString& title, const QString& author, const QString& series);
  bool ensureOriginal(qint64 bookId);
  void refreshEditedFlag(qint64 bookId);
  void unindexBook(qint64 bookId);
  ImportResult importPdfFile(QString* tmpPath, const QString& srcPath, const QString& hex, qint64 total,
                             std::optional<qint64> sourceId, bool linkMatching);
  bool attachFormat(qint64 bookId, const BookFile& file, bool makePrimary);

  Options options_;
  QString connectionName_;
  mutable QString lastError_;
  std::function<qint64()> clock_;
  ImportProgress importProgress_;
};

}  // namespace zreader
