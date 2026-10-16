#include "WatchScanner.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStorageInfo>

#include <algorithm>

namespace zreader {

ScanReport& ScanReport::operator+=(const ScanReport& o) {
  foldersScanned += o.foldersScanned;
  foldersSkipped += o.foldersSkipped;
  filesSeen += o.filesSeen;
  unchanged += o.unchanged;
  deferred += o.deferred;
  imported += o.imported;
  duplicates += o.duplicates;
  failed += o.failed;
  newBookIds += o.newBookIds;
  skippedFolders += o.skippedFolders;
  errors += o.errors;
  return *this;
}

WatchScanner::WatchScanner(Library* library, QObject* parent) : WatchScanner(library, Options(), parent) {}

WatchScanner::WatchScanner(Library* library, Options options, QObject* parent)
    : QObject(parent), library_(library), options_(std::move(options)) {
  if (!options_.mountCheck) {
    options_.mountCheck = &WatchScanner::isMounted;
  }
  timer_.setSingleShot(false);
  connect(&timer_, &QTimer::timeout, this, [this] { scanAll(); });
}

bool WatchScanner::isMounted(const QString& path) {
  const QFileInfo fi(path);
  if (!fi.isDir()) {
    return false;
  }
  const QStorageInfo info(fi.absoluteFilePath());
  if (!info.isValid() || !info.isReady()) {
    return false;
  }
  return info.rootPath() != QLatin1String("/");
}

void WatchScanner::start(int intervalMs) {
  timer_.start(intervalMs);
}

void WatchScanner::stop() {
  timer_.stop();
}

ScanReport WatchScanner::scanAll() {
  ScanReport total;
  for (const WatchFolder& f : library_->watchFolders()) {
    if (f.enabled) {
      total += scanFolder(f);
    }
  }
  emit scanFinished(total);
  return total;
}

ScanReport WatchScanner::scanFolder(const WatchFolder& folder) {
  ScanReport r;
  if (folder.requireMount && !options_.mountCheck(folder.path)) {
    ++r.foldersSkipped;
    r.skippedFolders << QStringLiteral("%1: not mounted").arg(folder.path);
    return r;
  }
  if (!QFileInfo(folder.path).isDir()) {
    ++r.foldersSkipped;
    r.skippedFolders << QStringLiteral("%1: folder not found").arg(folder.path);
    return r;
  }

  // List first (sorted, so imports happen in a stable order), then process.
  QStringList files;
  QDirIterator it(folder.path, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
                  folder.recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
  while (it.hasNext()) {
    const QString p = it.next();
    // Skip dot-files and anything under a dot-folder (".hidden.epub", ".cache/", AppleDouble "._x.epub"). Qt only
    // treats dot-names as hidden on Linux; on macOS "hidden" means the UF_HIDDEN flag, so check the names ourselves.
    const QStringList parts = QDir(folder.path).relativeFilePath(p).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (std::any_of(parts.cbegin(), parts.cend(), [](const QString& c) { return c.startsWith(QLatin1Char('.')); })) {
      continue;
    }
    if (QFileInfo(p).suffix().compare(QLatin1String("epub"), Qt::CaseInsensitive) == 0) {
      files << QFileInfo(p).absoluteFilePath();
    }
  }
  std::sort(files.begin(), files.end());

  const qint64 now = library_->nowMs();
  for (const QString& path : std::as_const(files)) {
    ++r.filesSeen;
    const QFileInfo fi(path);
    const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
    const qint64 size = fi.size();

    const auto prev = library_->watchFile(folder.id, path);
    if (prev && prev->mtime == mtime && prev->size == size) {
      ++r.unchanged;
      continue;
    }
    const qint64 ageMs = now - mtime;
    if (ageMs >= 0 && ageMs < static_cast<qint64>(options_.minAgeSecs) * 1000) {
      ++r.deferred;  // maybe still being written; look again next scan
      continue;
    }

    const ImportResult res = library_->importBook(path, folder.id);
    WatchFileRecord rec;
    rec.path = path;
    rec.mtime = mtime;
    rec.size = size;
    switch (res.status) {
      case ImportResult::Status::Imported:
        ++r.imported;
        r.newBookIds << res.bookId;
        rec.bookId = res.bookId;
        rec.status = QStringLiteral("imported");
        break;
      case ImportResult::Status::Duplicate:
        ++r.duplicates;
        rec.bookId = res.bookId;
        rec.status = QStringLiteral("duplicate");
        break;
      case ImportResult::Status::Failed:
        ++r.failed;
        r.errors << QStringLiteral("%1: %2").arg(path, res.error);
        rec.status = QStringLiteral("failed");
        rec.error = res.error;
        break;
    }
    library_->recordWatchFile(folder.id, rec);
    if (res.status == ImportResult::Status::Imported) {
      emit bookImported(res.bookId);
    }
  }
  ++r.foldersScanned;
  library_->setWatchFolderLastScan(folder.id, library_->nowMs());
  return r;
}

}  // namespace zreader
