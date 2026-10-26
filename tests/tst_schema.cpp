#include "Schema.hpp"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;

namespace {

class Conn {
 public:
  explicit Conn(const QString& path, const QString& name) : name_(name) {
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_);
    db.setDatabaseName(path);
  }
  ~Conn() {
    QSqlDatabase::database(name_, false).close();
    QSqlDatabase::removeDatabase(name_);
  }
  QSqlDatabase db() { return QSqlDatabase::database(name_, false); }
 private:
  QString name_;
};

bool tableExists(QSqlDatabase db, const QString& name) {
  QSqlQuery q(db);
  q.prepare(QStringLiteral("SELECT 1 FROM sqlite_master WHERE name = ?"));
  q.addBindValue(name);
  return q.exec() && q.next();
}

}  // namespace

class TstSchema : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }

  void sqliteHasFts5() {
    Conn c(QStringLiteral(":memory:"), QStringLiteral("fts5probe"));
    QVERIFY(c.db().open());
    QSqlQuery q(c.db());
    QVERIFY2(q.exec(QStringLiteral("CREATE VIRTUAL TABLE t USING fts5(a)")), qPrintable(q.lastError().text()));
  }

  void freshDatabaseGetsLatestSchema() {
    Conn c(dir_.filePath(QStringLiteral("fresh.db")), QStringLiteral("fresh"));
    QVERIFY(c.db().open());
    QCOMPARE(currentSchemaVersion(c.db()), 0);
    QString err;
    QVERIFY2(migrateSchema(c.db(), libraryMigrations(), &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), latestSchemaVersion());
    QVERIFY(latestSchemaVersion() >= 1);
    for (const char* t : {"books", "reading_state", "bookmarks", "collections", "book_collections",
                          "watch_folders", "watch_files", "books_fts", "book_text_fts", "schema_version",
                          "book_meta_original", "annotations", "annotation_fts"}) {
      QVERIFY2(tableExists(c.db(), QLatin1String(t)), t);
    }
  }

  void migrationIsIdempotent() {
    Conn c(dir_.filePath(QStringLiteral("idem.db")), QStringLiteral("idem"));
    QVERIFY(c.db().open());
    QString err;
    QVERIFY(migrateSchema(c.db(), libraryMigrations(), &err));
    QVERIFY(migrateSchema(c.db(), libraryMigrations(), &err));
    QSqlQuery q(c.db());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM schema_version")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);  // a single row, not one per run
  }

  void appliesOnlyNewerMigrationsInOrder() {
    Conn c(dir_.filePath(QStringLiteral("steps.db")), QStringLiteral("steps"));
    QVERIFY(c.db().open());
    const QList<Migration> v1 = {{1, {QStringLiteral("CREATE TABLE a (x INTEGER)"),
                                      QStringLiteral("INSERT INTO a VALUES (1)")}}};
    QList<Migration> v3 = v1;
    v3.append({2, {QStringLiteral("ALTER TABLE a ADD COLUMN y INTEGER DEFAULT 7")}});
    v3.append({3, {QStringLiteral("CREATE TABLE b (z TEXT)"), QStringLiteral("INSERT INTO b VALUES ('hi')")}});
    QString err;
    QVERIFY2(migrateSchema(c.db(), v1, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 1);
    // Upgrade: migration 1 must not run again (it would fail on CREATE TABLE a).
    QVERIFY2(migrateSchema(c.db(), v3, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 3);
    QSqlQuery q(c.db());
    QVERIFY(q.exec(QStringLiteral("SELECT x, y FROM a")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);   // data preserved
    QCOMPARE(q.value(1).toInt(), 7);   // new column applied
    QVERIFY(q.exec(QStringLiteral("SELECT z FROM b")));
    QVERIFY(q.next());
  }

  void failedMigrationRollsBack() {
    Conn c(dir_.filePath(QStringLiteral("fail.db")), QStringLiteral("fail"));
    QVERIFY(c.db().open());
    const QList<Migration> ok = {{1, {QStringLiteral("CREATE TABLE a (x INTEGER)")}}};
    QString err;
    QVERIFY(migrateSchema(c.db(), ok, &err));
    QList<Migration> bad = ok;
    bad.append({2, {QStringLiteral("CREATE TABLE half (x INTEGER)"), QStringLiteral("THIS IS NOT SQL")}});
    QVERIFY(!migrateSchema(c.db(), bad, &err));
    QVERIFY(err.contains(QStringLiteral("migration 2")));
    QCOMPARE(currentSchemaVersion(c.db()), 1);
    QVERIFY(!tableExists(c.db(), QStringLiteral("half")));  // rolled back
  }

  void refusesNewerDatabase() {
    Conn c(dir_.filePath(QStringLiteral("newer.db")), QStringLiteral("newer"));
    QVERIFY(c.db().open());
    QString err;
    QVERIFY(migrateSchema(c.db(), libraryMigrations(), &err));
    QSqlQuery q(c.db());
    QVERIFY(q.exec(QStringLiteral("UPDATE schema_version SET version = 999")));
    QVERIFY(!migrateSchema(c.db(), libraryMigrations(), &err));
    QVERIFY(err.contains(QStringLiteral("newer")));
  }

  void upgradeFromV1KeepsBooksAndGainsMetadataColumns() {
    Conn c(dir_.filePath(QStringLiteral("v1.db")), QStringLiteral("v1"));
    QVERIFY(c.db().open());
    const QList<Migration> all = libraryMigrations();
    QVERIFY(all.size() >= 2);
    QString err;
    QVERIFY2(migrateSchema(c.db(), {all.first()}, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 1);
    QSqlQuery q(c.db());
    QVERIFY2(q.exec(QStringLiteral(
                 "INSERT INTO books (id, uuid, content_hash, file_path, title, sort_title, author, sort_author, "
                 "added_at) VALUES (7, 'u-7', 'h-7', '/x/y.epub', 'Old Book', 'old book', 'Some Author', 'author, some', 1000)")),
             qPrintable(q.lastError().text()));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO books_fts (rowid, title, author) VALUES (7, 'Old Book', 'Some Author')")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO bookmarks (book_id, spine_href, char_offset, label, created_at) "
                                  "VALUES (7, 'c1.xhtml', 5, 'mark', 2000)")));
    // Upgrade to the latest schema.
    QVERIFY2(migrateSchema(c.db(), all, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), latestSchemaVersion());
    QVERIFY(latestSchemaVersion() >= 2);
    QVERIFY(q.exec(QStringLiteral("SELECT title, author, series, sort_series, series_index, edited, cover_custom FROM books WHERE id = 7")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("Old Book"));   // data preserved
    QCOMPARE(q.value(1).toString(), QStringLiteral("Some Author"));
    QCOMPARE(q.value(2).toString(), QString());                    // new columns have neutral defaults
    QCOMPARE(q.value(3).toString(), QString());
    QVERIFY(q.value(4).isNull());
    QCOMPARE(q.value(5).toInt(), 0);
    QCOMPARE(q.value(6).toInt(), 0);
    QVERIFY(tableExists(c.db(), QStringLiteral("book_meta_original")));
    QVERIFY(q.exec(QStringLiteral("SELECT label FROM bookmarks WHERE book_id = 7")));  // other data survives
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("mark"));
    // The title index was rebuilt with the series column and still finds the old book.
    QVERIFY(q.exec(QStringLiteral("SELECT rowid FROM books_fts WHERE books_fts MATCH 'Old'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 7);
    QVERIFY(q.exec(QStringLiteral("UPDATE books SET series = 'Zed Series' WHERE id = 7")));
    QVERIFY(q.exec(QStringLiteral("DELETE FROM books_fts WHERE rowid = 7")));
    QVERIFY2(q.exec(QStringLiteral("INSERT INTO books_fts (rowid, title, author, series) VALUES (7, 'Old Book', 'A', 'Zed Series')")),
             qPrintable(q.lastError().text()));
    // The original-metadata table follows its book when it is deleted.
    QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO book_meta_original (book_id, title, author) VALUES (7, 'Old Book', 'Some Author')")));
    QVERIFY(q.exec(QStringLiteral("DELETE FROM books WHERE id = 7")));
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM book_meta_original")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
  }

  void upgradeFromV2KeepsEverythingAndAddsAnnotations() {
    Conn c(dir_.filePath(QStringLiteral("v2.db")), QStringLiteral("v2"));
    QVERIFY(c.db().open());
    const QList<Migration> all = libraryMigrations();
    QVERIFY(all.size() >= 3);
    QString err;
    QVERIFY2(migrateSchema(c.db(), all.mid(0, 2), &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 2);
    QSqlQuery q(c.db());
    QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
    QVERIFY2(q.exec(QStringLiteral(
                 "INSERT INTO books (id, uuid, content_hash, file_path, title, sort_title, author, sort_author, added_at, series) "
                 "VALUES (3, 'u-3', 'h-3', '/x/z.epub', 'Second Book', 'second book', 'An Author', 'author, an', 1000, 'A Series')")),
             qPrintable(q.lastError().text()));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO bookmarks (book_id, spine_href, char_offset, snippet, label, created_at) "
                                  "VALUES (3, 'c1.xhtml', 5, 'snip', 'label', 2000)")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO books_fts (rowid, title, author, series) VALUES (3, 'Second Book', 'An Author', 'A Series')")));
    QVERIFY2(migrateSchema(c.db(), all, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), latestSchemaVersion());
    QVERIFY(latestSchemaVersion() >= 3);
    // Existing data intact; the bookmark gained an empty note.
    QVERIFY(q.exec(QStringLiteral("SELECT label, snippet, note FROM bookmarks WHERE book_id = 3")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("label"));
    QCOMPARE(q.value(1).toString(), QStringLiteral("snip"));
    QCOMPARE(q.value(2).toString(), QString());
    QVERIFY(q.exec(QStringLiteral("SELECT series FROM books WHERE id = 3")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("A Series"));
    QVERIFY(q.exec(QStringLiteral("SELECT rowid FROM books_fts WHERE books_fts MATCH 'Second'")));
    QVERIFY(q.next());
    // Annotations: insert, index, cascade with the book.
    QVERIFY2(q.exec(QStringLiteral(
                 "INSERT INTO annotations (book_id, spine_href, spine_index, start_offset, end_offset, quote, created_at, updated_at) "
                 "VALUES (3, 'c1.xhtml', 0, 10, 20, 'a quoted bit', 3000, 3000)")),
             qPrintable(q.lastError().text()));
    QVERIFY(q.exec(QStringLiteral("SELECT color, note, prefix FROM annotations")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("yellow"));  // defaults
    QCOMPARE(q.value(1).toString(), QString());
    QVERIFY(q.exec(QStringLiteral("INSERT INTO annotation_fts (rowid, note, quote) VALUES (1, 'my note', 'a quoted bit')")));
    QVERIFY(q.exec(QStringLiteral("SELECT rowid FROM annotation_fts WHERE annotation_fts MATCH 'quoted'")));
    QVERIFY(q.next());
    QVERIFY(q.exec(QStringLiteral("DELETE FROM books WHERE id = 3")));
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM annotations")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
  }

  void upgradeFromV3AddsWordCountWithoutTouchingBooks() {
    Conn c(dir_.filePath(QStringLiteral("v3.db")), QStringLiteral("v3"));
    QVERIFY(c.db().open());
    const QList<Migration> all = libraryMigrations();
    QVERIFY(all.size() >= 4);
    QString err;
    QVERIFY2(migrateSchema(c.db(), all.mid(0, 3), &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 3);
    QSqlQuery q(c.db());
    QVERIFY(!q.exec(QStringLiteral("SELECT word_count FROM books")));  // not there yet
    QVERIFY2(q.exec(QStringLiteral(
                 "INSERT INTO books (id, uuid, content_hash, file_path, title, sort_title, author, sort_author, added_at, size) "
                 "VALUES (9, 'u-9', 'h-9', '/x/n.epub', 'Nine', 'nine', 'An Author', 'author, an', 1000, 4242)")),
             qPrintable(q.lastError().text()));
    QVERIFY2(migrateSchema(c.db(), all, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), latestSchemaVersion());
    QVERIFY(latestSchemaVersion() >= 4);
    QVERIFY2(q.exec(QStringLiteral("SELECT word_count, title, size FROM books WHERE id = 9")), qPrintable(q.lastError().text()));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toLongLong(), qint64(0));  // "not measured yet"
    QCOMPARE(q.value(1).toString(), QStringLiteral("Nine"));
    QCOMPARE(q.value(2).toLongLong(), qint64(4242));
    // a fresh database has the column too, defaulting to 0
    Conn f(dir_.filePath(QStringLiteral("v4fresh.db")), QStringLiteral("v4fresh"));
    QVERIFY(f.db().open());
    QVERIFY(migrateSchema(f.db(), all, &err));
    QSqlQuery q2(f.db());
    QVERIFY(q2.exec(QStringLiteral("SELECT word_count FROM books")));
  }

  void upgradeFromV4AddsFormatsAndPdfStateKeepingEverything() {
    Conn c(dir_.filePath(QStringLiteral("v4.db")), QStringLiteral("v4"));
    QVERIFY(c.db().open());
    const QList<Migration> all = libraryMigrations();
    QVERIFY(all.size() >= 5);
    QString err;
    QVERIFY2(migrateSchema(c.db(), all.mid(0, 4), &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), 4);
    QSqlQuery q(c.db());
    QVERIFY(!tableExists(c.db(), QStringLiteral("book_formats")));
    for (int i = 1; i <= 3; ++i) {
      QVERIFY2(q.exec(QStringLiteral(
                   "INSERT INTO books (id, uuid, content_hash, file_path, title, sort_title, added_at, size, word_count) "
                   "VALUES (%1, 'u-%1', 'h-%1', '/b/%1.epub', 'T%1', 't%1', %2, %3, 77)").arg(i).arg(i * 1000).arg(i * 11)),
               qPrintable(q.lastError().text()));
    }
    QVERIFY(q.exec(QStringLiteral("INSERT INTO reading_state (book_id, spine_href, char_offset, progress, finished, "
                                  "updated_at) VALUES (2, 'c.xhtml', 5, 0.5, 0, 1)")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO bookmarks (book_id, spine_href, char_offset, snippet, label, created_at) "
                                  "VALUES (3, 'd.xhtml', 9, 's', 'l', 2)")));
    QVERIFY2(migrateSchema(c.db(), all, &err), qPrintable(err));
    QCOMPARE(currentSchemaVersion(c.db()), latestSchemaVersion());
    QVERIFY(latestSchemaVersion() >= 5);
    // every existing book is an ePub with one file row, same path/hash/size
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM books WHERE format = 'epub' AND page_count = 0")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 3);
    QVERIFY(q.exec(QStringLiteral("SELECT b.id FROM books b JOIN book_formats f ON f.book_id = b.id "
                                  "WHERE f.format = 'epub' AND f.file_path = b.file_path AND f.content_hash = "
                                  "b.content_hash AND f.size = b.size AND f.added_at = b.added_at ORDER BY b.id")));
    QList<int> ids;
    while (q.next()) {
      ids << q.value(0).toInt();
    }
    QCOMPARE(ids, (QList<int>{1, 2, 3}));
    QVERIFY(q.exec(QStringLiteral("SELECT word_count FROM books WHERE id = 1")) && q.next());
    QCOMPARE(q.value(0).toInt(), 77);
    QVERIFY(q.exec(QStringLiteral("SELECT char_offset FROM reading_state WHERE book_id = 2")) && q.next());
    QCOMPARE(q.value(0).toInt(), 5);
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM bookmarks")) && q.next());
    QCOMPARE(q.value(0).toInt(), 1);
    QVERIFY(tableExists(c.db(), QStringLiteral("pdf_state")));
    // a hash is one file only, across books
    QVERIFY(!q.exec(QStringLiteral("INSERT INTO book_formats (book_id, format, file_path, content_hash, added_at) "
                                   "VALUES (1, 'pdf', '/b/x.pdf', 'h-2', 0)")));
    // deleting a book drops its file rows and PDF state
    QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO pdf_state (book_id, page) VALUES (1, 3)")));
    QVERIFY(q.exec(QStringLiteral("DELETE FROM books WHERE id = 1")));
    QVERIFY(q.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM book_formats WHERE book_id = 1) + "
                                  "(SELECT COUNT(*) FROM pdf_state WHERE book_id = 1)")) && q.next());
    QCOMPARE(q.value(0).toInt(), 0);
  }

  void migrationVersionsAreContiguous() {
    int expect = 1;
    for (const Migration& m : libraryMigrations()) {
      QCOMPARE(m.version, expect++);
      QVERIFY(!m.statements.isEmpty());
    }
  }
};

QTEST_GUILESS_MAIN(TstSchema)
#include "tst_schema.moc"
