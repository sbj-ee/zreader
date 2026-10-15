#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace zreader {

// One forward-only schema step. `version` numbers start at 1 and are contiguous.
struct Migration {
  int version = 0;
  QStringList statements;  // executed one by one, inside one transaction
};

// The library database's migrations, oldest first. Later schema changes are
// appended here; never edit a released migration.
const QList<Migration>& libraryMigrations();

// The version of the newest migration in libraryMigrations().
int latestSchemaVersion();

// The version recorded in the database's schema_version table (0 when the
// table does not exist or is empty).
int currentSchemaVersion(QSqlDatabase db);

// Brings the database up to date: creates schema_version if needed and applies
// every migration newer than the recorded version, each in its own transaction
// (a failing migration is rolled back and the recorded version is unchanged).
// Refuses (returns false) when the database is newer than `migrations`.
bool migrateSchema(QSqlDatabase db, const QList<Migration>& migrations, QString* error = nullptr);

}  // namespace zreader
