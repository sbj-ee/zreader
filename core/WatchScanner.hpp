#pragma once

#include "Library.hpp"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace zreader {

struct ScanReport {
  int foldersScanned = 0;
  int foldersSkipped = 0;  // unmounted (require_mount) or missing
  int filesSeen = 0;       // .epub files found
  int unchanged = 0;       // same mtime + size as last time: not read at all
  int deferred = 0;        // modified too recently; probably still being copied
  int imported = 0;
  int duplicates = 0;
  int failed = 0;
  QList<qint64> newBookIds;
  QStringList skippedFolders;  // "<path>: <reason>"
  QStringList errors;          // "<file>: <reason>" for failed imports

  ScanReport& operator+=(const ScanReport& o);
};

// Watch-folder scanner: periodic, read-only scan of folders (typically on a NAS)
// for new or changed .epub files, which it imports into the Library.
//
// Why a plain scan and not QFileSystemWatcher: inotify does not see changes made
// by other clients on NFS/SMB. A scan compares (mtime, size) with what the
// library recorded last time (watch_files), so unchanged files are never
// re-read, and a failed file is not retried until it changes.
//
// Read-only against the watched folders: it only lists, stats and reads files.
// Runs on the caller's thread (like Library); an import copies the file, which
// can take a while on a slow NAS.
class WatchScanner : public QObject {
  Q_OBJECT
 public:
  using MountCheck = std::function<bool(const QString&)>;

  struct Options {
    // Decides whether a require_mount folder is available. Default: isMounted().
    MountCheck mountCheck;
    // Files modified less than this long ago are left for the next scan.
    int minAgeSecs = 5;
  };

  explicit WatchScanner(Library* library, QObject* parent = nullptr);
  WatchScanner(Library* library, Options options, QObject* parent = nullptr);

  // Scans every enabled watch folder.
  ScanReport scanAll();
  ScanReport scanFolder(const WatchFolder& folder);

  // Periodic scanning: runs scanAll() every intervalMs and emits scanFinished().
  void start(int intervalMs = 5 * 60 * 1000);
  void stop();
  bool isActive() const { return timer_.isActive(); }

  // True when `path` is a directory on a separately mounted filesystem (not the
  // root one), i.e. a NAS share that is actually mounted. An unmounted mount
  // point is just an empty local directory, which is what require_mount guards
  // against.
  static bool isMounted(const QString& path);

 signals:
  void scanFinished(const zreader::ScanReport& report);
  void bookImported(qint64 bookId);

 private:
  Library* library_;
  Options options_;
  QTimer timer_;
};

}  // namespace zreader
