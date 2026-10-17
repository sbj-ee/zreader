#pragma once

#include "Library.hpp"
#include "WatchScanner.hpp"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QThread>

namespace zreader {

struct ImportSummary {
  int imported = 0;
  int duplicates = 0;
  int failed = 0;
  QList<qint64> newBookIds;
  QList<qint64> bookIds;  // every file that is now in the library (imported or already there), in input order
  QStringList errors;  // "<file>: <reason>"
};

class LibraryWorker;

// Runs the slow library jobs (importing ePubs, scanning watch folders, which
// also indexes the text) on a worker thread with its own Library connection, so
// the UI stays responsive. Library itself is single-threaded; the UI keeps its
// own Library on the main thread for reading and small edits (SQLite WAL lets
// both work at the same time).
//
// busyChanged() drives the InfinitySpinner. All signals arrive on the thread
// that created the service.
class LibraryService : public QObject {
  Q_OBJECT
 public:
  explicit LibraryService(Library::Options options, QObject* parent = nullptr);
  ~LibraryService() override;

  // Imports the given .epub files (read-only on the sources).
  void importFiles(const QStringList& paths);
  // Scans every enabled watch folder once, now.
  void scanNow();
  // Rebuilds the title/author and in-book text indexes from the stored ePubs. Emits indexRebuilt().
  void rebuildIndex();
  // Measures the books that have no word count yet (imported before schema 4) so the shelf view can size their
  // spines. Emits wordCountsMeasured() and, when something was measured, libraryChanged().
  void backfillWordCounts();
  // Periodic scanning (default every 5 minutes); the first scan runs shortly after.
  void startScanning(int intervalMs = 5 * 60 * 1000);
  void stopScanning();
  bool isScanning() const { return scanning_; }

  bool isBusy() const { return pending_ > 0; }
  QString busyMessage() const { return message_; }

  // Blocks until every queued job is done (for tests and shutdown).
  bool waitForIdle(int timeoutMs = 60000);

 signals:
  void busyChanged(bool busy, const QString& message);
  void statusMessage(const QString& message);  // progress text while busy
  void importFinished(const zreader::ImportSummary& summary);
  void scanFinished(const zreader::ScanReport& report);
  // rebuildIndex() finished: the number of books processed, or -1 when it failed.
  void indexRebuilt(int books, const QString& error);
  // backfillWordCounts() finished: how many books were measured.
  void wordCountsMeasured(int books);
  // Something in the library changed (books were added): refresh the views.
  void libraryChanged();

 private:
  friend class LibraryWorker;
  void jobStarted(const QString& message);
  void jobFinished();

  QThread thread_;
  LibraryWorker* worker_ = nullptr;
  int pending_ = 0;
  QString message_;
  bool scanning_ = false;
};

}  // namespace zreader

Q_DECLARE_METATYPE(zreader::ImportSummary)
Q_DECLARE_METATYPE(zreader::ScanReport)
