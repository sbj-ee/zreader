#include "Schema.hpp"

#include <QSqlError>
#include <QSqlQuery>

namespace zreader {

const QList<Migration>& libraryMigrations() {
  static const QList<Migration> migrations = {
      Migration{
          1,
          {
              QStringLiteral(
                  "CREATE TABLE watch_folders ("
                  " id INTEGER PRIMARY KEY,"
                  " path TEXT NOT NULL UNIQUE,"
                  " recursive INTEGER NOT NULL DEFAULT 1,"
                  " enabled INTEGER NOT NULL DEFAULT 1,"
                  " last_scan INTEGER NOT NULL DEFAULT 0,"
                  " require_mount INTEGER NOT NULL DEFAULT 0)"),
              QStringLiteral(
                  "CREATE TABLE books ("
                  " id INTEGER PRIMARY KEY,"
                  " uuid TEXT NOT NULL UNIQUE,"
                  " content_hash TEXT NOT NULL UNIQUE,"
                  " file_path TEXT NOT NULL,"
                  " title TEXT NOT NULL,"
                  " sort_title TEXT NOT NULL,"
                  " author TEXT NOT NULL DEFAULT '',"
                  " sort_author TEXT NOT NULL DEFAULT '',"
                  " language TEXT NOT NULL DEFAULT '',"
                  " publisher TEXT NOT NULL DEFAULT '',"
                  " description TEXT NOT NULL DEFAULT '',"
                  " identifier TEXT NOT NULL DEFAULT '',"
                  " cover_blob BLOB,"
                  " cover_generated INTEGER NOT NULL DEFAULT 0,"
                  " size INTEGER NOT NULL DEFAULT 0,"
                  " added_at INTEGER NOT NULL,"
                  " last_opened_at INTEGER,"
                  " source_id INTEGER REFERENCES watch_folders(id) ON DELETE SET NULL,"
                  " missing INTEGER NOT NULL DEFAULT 0)"),
              QStringLiteral("CREATE INDEX idx_books_sort_title ON books(sort_title)"),
              QStringLiteral("CREATE INDEX idx_books_sort_author ON books(sort_author)"),
              QStringLiteral("CREATE INDEX idx_books_added_at ON books(added_at)"),
              QStringLiteral(
                  "CREATE TABLE reading_state ("
                  " book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,"
                  " spine_href TEXT NOT NULL,"
                  " char_offset INTEGER NOT NULL DEFAULT 0,"
                  " progress REAL NOT NULL DEFAULT 0,"
                  " finished INTEGER NOT NULL DEFAULT 0,"
                  " updated_at INTEGER NOT NULL)"),
              QStringLiteral(
                  "CREATE TABLE bookmarks ("
                  " id INTEGER PRIMARY KEY,"
                  " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                  " spine_href TEXT NOT NULL,"
                  " char_offset INTEGER NOT NULL DEFAULT 0,"
                  " snippet TEXT NOT NULL DEFAULT '',"
                  " label TEXT NOT NULL DEFAULT '',"
                  " created_at INTEGER NOT NULL)"),
              QStringLiteral("CREATE INDEX idx_bookmarks_book ON bookmarks(book_id)"),
              QStringLiteral(
                  "CREATE TABLE collections ("
                  " id INTEGER PRIMARY KEY,"
                  " name TEXT NOT NULL COLLATE NOCASE,"
                  " kind TEXT NOT NULL CHECK (kind IN ('tag','shelf')),"
                  " UNIQUE (name, kind))"),
              QStringLiteral(
                  "CREATE TABLE book_collections ("
                  " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                  " collection_id INTEGER NOT NULL REFERENCES collections(id) ON DELETE CASCADE,"
                  " PRIMARY KEY (book_id, collection_id))"),
              QStringLiteral("CREATE INDEX idx_book_collections_coll ON book_collections(collection_id)"),
              // What the watch-folder scanner has already seen (mtime + size), so an
              // unchanged file is never re-read from the NAS. status: imported |
              // duplicate | failed.
              QStringLiteral(
                  "CREATE TABLE watch_files ("
                  " folder_id INTEGER NOT NULL REFERENCES watch_folders(id) ON DELETE CASCADE,"
                  " path TEXT NOT NULL,"
                  " mtime INTEGER NOT NULL,"
                  " size INTEGER NOT NULL,"
                  " book_id INTEGER REFERENCES books(id) ON DELETE SET NULL,"
                  " status TEXT NOT NULL,"
                  " error TEXT NOT NULL DEFAULT '',"
                  " PRIMARY KEY (folder_id, path))"),
              // Library search box: title and author. rowid = books.id.
              QStringLiteral(
                  "CREATE VIRTUAL TABLE books_fts USING fts5("
                  " title, author, tokenize = 'unicode61 remove_diacritics 2')"),
              // In-book search: paragraph-sized chunks of chapter text. `scope` holds the
              // token "b<book id>" so a query can be restricted to one book through the
              // index instead of scanning every book's text.
              QStringLiteral(
                  "CREATE VIRTUAL TABLE book_text_fts USING fts5("
                  " body, scope, spine_href UNINDEXED, spine_index UNINDEXED, char_offset UNINDEXED,"
                  " tokenize = 'unicode61 remove_diacritics 2')"),
          }},
      // Version 2: series, edited metadata. `edited` marks a book whose metadata differs from what its ePub
      // says; book_meta_original holds the ePub's own values (taken from the file when the first edit is made),
      // so "reset to the book's metadata" always works. books_fts gains the series column (rebuilt in place).
      {2, {
              QStringLiteral("ALTER TABLE books ADD COLUMN series TEXT NOT NULL DEFAULT ''"),
              QStringLiteral("ALTER TABLE books ADD COLUMN sort_series TEXT NOT NULL DEFAULT ''"),
              QStringLiteral("ALTER TABLE books ADD COLUMN series_index REAL"),
              QStringLiteral("ALTER TABLE books ADD COLUMN edited INTEGER NOT NULL DEFAULT 0"),
              QStringLiteral("ALTER TABLE books ADD COLUMN cover_custom INTEGER NOT NULL DEFAULT 0"),
              QStringLiteral("CREATE INDEX idx_books_sort_series ON books(sort_series)"),
              QStringLiteral(
                  "CREATE TABLE book_meta_original ("
                  " book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,"
                  " title TEXT NOT NULL,"
                  " author TEXT NOT NULL,"
                  " language TEXT NOT NULL DEFAULT '',"
                  " description TEXT NOT NULL DEFAULT '',"
                  " series TEXT NOT NULL DEFAULT '',"
                  " series_index REAL,"
                  " sort_title TEXT NOT NULL DEFAULT '',"
                  " sort_author TEXT NOT NULL DEFAULT '',"
                  " sort_series TEXT NOT NULL DEFAULT '',"
                  " cover_blob BLOB,"
                  " cover_generated INTEGER NOT NULL DEFAULT 0)"),
              QStringLiteral("DROP TABLE books_fts"),
              QStringLiteral(
                  "CREATE VIRTUAL TABLE books_fts USING fts5("
                  " title, author, series, tokenize = 'unicode61 remove_diacritics 2')"),
              QStringLiteral("INSERT INTO books_fts (rowid, title, author, series) SELECT id, title, author, series FROM books"),
          }},
      // Version 3: highlights and notes (annotations), bookmark notes. An annotation is anchored by its chapter
      // (spine_href) and a text-quote anchor: UTF-16 offsets into the chapter text (the same offsets the reading
      // position uses) plus the quoted text with some text before and after it, so it can be found again by quote
      // when the offsets no longer fit. Never a pixel position. annotation_fts holds note + quote (rowid = id).
      {3, {
              QStringLiteral("ALTER TABLE bookmarks ADD COLUMN note TEXT NOT NULL DEFAULT ''"),
              QStringLiteral(
                  "CREATE TABLE annotations ("
                  " id INTEGER PRIMARY KEY,"
                  " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                  " spine_href TEXT NOT NULL,"
                  " spine_index INTEGER NOT NULL DEFAULT 0,"
                  " start_offset INTEGER NOT NULL,"
                  " end_offset INTEGER NOT NULL,"
                  " quote TEXT NOT NULL,"
                  " prefix TEXT NOT NULL DEFAULT '',"
                  " suffix TEXT NOT NULL DEFAULT '',"
                  " color TEXT NOT NULL DEFAULT 'yellow',"
                  " note TEXT NOT NULL DEFAULT '',"
                  " created_at INTEGER NOT NULL,"
                  " updated_at INTEGER NOT NULL)"),
              QStringLiteral("CREATE INDEX idx_annotations_book ON annotations(book_id, spine_index, start_offset)"),
              QStringLiteral(
                  "CREATE VIRTUAL TABLE annotation_fts USING fts5("
                  " note, quote, tokenize = 'unicode61 remove_diacritics 2')"),
          }},
      // Version 4: word count per book, for the shelf view (a spine's thickness follows the book's length). The
      // importer already extracts every chapter's text for the search index, so counting costs nothing there;
      // 0 means "not measured yet" (books imported before this version are measured in the background).
      {4, {
              QStringLiteral("ALTER TABLE books ADD COLUMN word_count INTEGER NOT NULL DEFAULT 0"),
          }},
      // Version 5: PDF books and linked formats. A book (one row in books, one item on the shelf) can have an ePub,
      // a PDF or both; book_formats holds one row per file (backfilled with every existing ePub). books.file_path /
      // content_hash / format stay the primary file: the ePub when the book has one (so every ePub path is
      // unchanged), else the PDF. A PDF's reading position (page, place on the page, zoom, fit) lives in pdf_state,
      // beside the ePub's reading_state, so a linked book keeps both. PDF bookmarks reuse bookmarks with
      // spine_href "pdf:page:<n>"; PDF page text goes into book_text_fts under scope "p<id>" (ePub text is "b<id>").
      {5, {
              QStringLiteral("ALTER TABLE books ADD COLUMN format TEXT NOT NULL DEFAULT 'epub'"),
              QStringLiteral("ALTER TABLE books ADD COLUMN page_count INTEGER NOT NULL DEFAULT 0"),
              QStringLiteral(
                  "CREATE TABLE book_formats ("
                  " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                  " format TEXT NOT NULL,"
                  " file_path TEXT NOT NULL,"
                  " content_hash TEXT NOT NULL UNIQUE,"
                  " size INTEGER NOT NULL DEFAULT 0,"
                  " page_count INTEGER NOT NULL DEFAULT 0,"
                  " added_at INTEGER NOT NULL,"
                  " PRIMARY KEY (book_id, format))"),
              QStringLiteral(
                  "INSERT INTO book_formats (book_id, format, file_path, content_hash, size, page_count, added_at)"
                  " SELECT id, 'epub', file_path, content_hash, size, 0, added_at FROM books"),
              QStringLiteral(
                  "CREATE TABLE pdf_state ("
                  " book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,"
                  " page INTEGER NOT NULL DEFAULT 0,"
                  " page_y REAL NOT NULL DEFAULT 0,"
                  " zoom REAL NOT NULL DEFAULT 1,"
                  " fit TEXT NOT NULL DEFAULT 'width',"
                  " progress REAL NOT NULL DEFAULT 0,"
                  " finished INTEGER NOT NULL DEFAULT 0,"
                  " updated_at INTEGER NOT NULL DEFAULT 0)"),
          }},
  };
  return migrations;
}

int latestSchemaVersion() {
  return libraryMigrations().isEmpty() ? 0 : libraryMigrations().last().version;
}

int currentSchemaVersion(QSqlDatabase db) {
  QSqlQuery q(db);
  if (!q.exec(QStringLiteral("SELECT MAX(version) FROM schema_version"))) {
    return 0;  // no such table yet
  }
  if (q.next() && !q.value(0).isNull()) {
    return q.value(0).toInt();
  }
  return 0;
}

bool migrateSchema(QSqlDatabase db, const QList<Migration>& migrations, QString* error) {
  auto fail = [&](const QString& msg) {
    if (error) {
      *error = msg;
    }
    return false;
  };
  {
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)"))) {
      return fail(QStringLiteral("cannot create schema_version: %1").arg(q.lastError().text()));
    }
  }
  const int current = currentSchemaVersion(db);
  const int latest = migrations.isEmpty() ? 0 : migrations.last().version;
  if (current > latest) {
    return fail(QStringLiteral("library database is schema version %1, newer than this build supports (%2)")
                    .arg(current)
                    .arg(latest));
  }
  for (const Migration& m : migrations) {
    if (m.version <= current) {
      continue;
    }
    if (!db.transaction()) {
      return fail(QStringLiteral("cannot start migration %1: %2").arg(m.version).arg(db.lastError().text()));
    }
    bool ok = true;
    QString why;
    {
      QSqlQuery q(db);
      for (const QString& sql : m.statements) {
        if (!q.exec(sql)) {
          ok = false;
          why = q.lastError().text();
          break;
        }
      }
      if (ok) {
        ok = q.exec(QStringLiteral("DELETE FROM schema_version")) &&
             q.exec(QStringLiteral("INSERT INTO schema_version (version) VALUES (%1)").arg(m.version));
        if (!ok) {
          why = q.lastError().text();
        }
      }
    }
    if (!ok) {
      db.rollback();
      return fail(QStringLiteral("migration %1 failed: %2").arg(m.version).arg(why));
    }
    if (!db.commit()) {
      return fail(QStringLiteral("cannot commit migration %1: %2").arg(m.version).arg(db.lastError().text()));
    }
  }
  return true;
}

}  // namespace zreader
