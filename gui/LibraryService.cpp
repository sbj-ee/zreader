#include "LibraryService.hpp"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QTimer>

#include <memory>

namespace zreader {

// Lives in the worker thread; owns that thread's Library and scanner.
class LibraryWorker : public QObject {
  Q_OBJECT
 public:
  explicit LibraryWorker(Library::Options options) : options_(std::move(options)) {}

 public slots:
  void init() {
    library_ = std::make_unique<Library>(options_);
    QString error;
    if (!library_->open(&error)) {
      emit status(QStringLiteral("Library worker could not open the database: %1").arg(error));
      library_.reset();
      return;
    }
    library_->setImportProgress([this](Library::ImportPhase phase, const QString& title) {
      const QString counter = importTotal_ > 1 ? QStringLiteral(" (%1 of %2)").arg(importIndex_).arg(importTotal_) : QString();
      emit status(phase == Library::ImportPhase::Indexing ? QStringLiteral("Indexing %1%2…").arg(title, counter)
                                                         : QStringLiteral("Importing %1%2…").arg(title, counter));
    });
    scanner_ = std::make_unique<WatchScanner>(library_.get());
    timer_ = std::make_unique<QTimer>();
    connect(timer_.get(), &QTimer::timeout, this, &LibraryWorker::timerScan);
  }
  void shutdown() {
    timer_.reset();
    scanner_.reset();
    library_.reset();
  }
  void importFiles(const QStringList& paths) {
    ImportSummary summary;
    if (!library_) {
      summary.failed = int(paths.size());
      summary.errors.append(QStringLiteral("library not open"));
    } else {
      importTotal_ = int(paths.size());
      importIndex_ = 0;
      for (const QString& path : paths) {
        ++importIndex_;
        const ImportResult r = library_->importBook(path);
        switch (r.status) {
          case ImportResult::Status::Imported:
            ++summary.imported;
            summary.newBookIds.append(r.bookId);
            summary.bookIds.append(r.bookId);
            break;
          case ImportResult::Status::Duplicate:
            ++summary.duplicates;
            summary.bookIds.append(r.bookId);
            break;
          case ImportResult::Status::Failed:
            ++summary.failed;
            summary.errors.append(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), r.error));
            break;
        }
      }
    }
    emit importDone(summary);
    emit jobDone();
  }
  void scan() {
    if (!scanner_) {
      emit jobDone();
      return;
    }
    importTotal_ = 0;
    importIndex_ = 0;
    const ScanReport report = scanner_->scanAll();
    emit scanDone(report);
    emit jobDone();
  }
  void rebuildIndex() {
    if (!library_) {
      emit indexDone(-1, QStringLiteral("library not open"));
      emit jobDone();
      return;
    }
    const int n = library_->rebuildSearchIndex([this](int done, int total, const QString& title) {
      if (!title.isEmpty()) {
        emit status(QStringLiteral("Rebuilding search index: %1 (%2 of %3)…").arg(title).arg(done + 1).arg(total));
      }
    });
    emit indexDone(n, n < 0 ? library_->lastError() : QString());
    emit jobDone();
  }
  void backfillWordCounts() {
    if (!library_) {
      emit wordCountsDone(0);
      emit jobDone();
      return;
    }
    const int n = library_->backfillWordCounts(-1, [this](int done, int total) {
      emit status(QStringLiteral("Measuring books for the shelf view (%1 of %2)…").arg(done + 1).arg(total));
      return true;
    });
    emit wordCountsDone(n);
    emit jobDone();
  }
  void timerScan() {
    emit jobBegan(QStringLiteral("Scanning watch folders…"));
    scan();
  }
  void startTimer(int intervalMs) {
    if (!timer_) {
      return;
    }
    timer_->start(intervalMs);
    QTimer::singleShot(1500, this, [this] {
      if (timer_ && timer_->isActive()) {
        timerScan();
      }
    });
  }
  void stopTimer() {
    if (timer_) {
      timer_->stop();
    }
  }

 signals:
  void status(const QString& message);
  void jobBegan(const QString& message);
  void jobDone();
  void importDone(const zreader::ImportSummary& summary);
  void scanDone(const zreader::ScanReport& report);
  void indexDone(int books, const QString& error);
  void wordCountsDone(int books);

 private:
  Library::Options options_;
  int importIndex_ = 0;
  int importTotal_ = 0;
  std::unique_ptr<Library> library_;
  std::unique_ptr<WatchScanner> scanner_;
  std::unique_ptr<QTimer> timer_;
};

LibraryService::LibraryService(Library::Options options, QObject* parent) : QObject(parent) {
  qRegisterMetaType<zreader::ImportSummary>();
  qRegisterMetaType<zreader::ScanReport>();
  worker_ = new LibraryWorker(std::move(options));
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);

  connect(worker_, &LibraryWorker::status, this, [this](const QString& m) {
    message_ = m;
    emit statusMessage(m);
  });
  connect(worker_, &LibraryWorker::jobBegan, this, [this](const QString& m) { jobStarted(m); });
  connect(worker_, &LibraryWorker::jobDone, this, [this] { jobFinished(); });
  connect(worker_, &LibraryWorker::importDone, this, [this](const ImportSummary& s) {
    emit importFinished(s);
    if (s.imported > 0) {
      emit libraryChanged();
    }
  });
  connect(worker_, &LibraryWorker::scanDone, this, [this](const ScanReport& r) {
    emit scanFinished(r);
    if (r.imported > 0) {
      emit libraryChanged();
    }
  });
  connect(worker_, &LibraryWorker::indexDone, this, [this](int n, const QString& e) { emit indexRebuilt(n, e); });
  connect(worker_, &LibraryWorker::wordCountsDone, this, [this](int n) {
    emit wordCountsMeasured(n);
    if (n > 0) {
      emit libraryChanged();
    }
  });
  thread_.setObjectName(QStringLiteral("zreader-library-worker"));
  thread_.start();
  QMetaObject::invokeMethod(worker_, &LibraryWorker::init, Qt::QueuedConnection);
}

LibraryService::~LibraryService() {
  if (thread_.isRunning()) {
    QMetaObject::invokeMethod(worker_, &LibraryWorker::shutdown, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
  }
}

void LibraryService::jobStarted(const QString& message) {
  const bool wasIdle = pending_ == 0;
  ++pending_;
  message_ = message;
  if (wasIdle) {
    emit busyChanged(true, message);
  }
  emit statusMessage(message);
}

void LibraryService::jobFinished() {
  if (pending_ > 0) {
    --pending_;
  }
  if (pending_ == 0) {
    message_.clear();
    emit busyChanged(false, QString());
  }
}

void LibraryService::importFiles(const QStringList& paths) {
  if (paths.isEmpty()) {
    return;
  }
  jobStarted(QStringLiteral("Importing %1…").arg(paths.size() == 1 ? QFileInfo(paths.first()).fileName()
                                                                    : QStringLiteral("%1 books").arg(paths.size())));
  QMetaObject::invokeMethod(
      worker_, [w = worker_, paths] { w->importFiles(paths); }, Qt::QueuedConnection);
}

void LibraryService::scanNow() {
  jobStarted(QStringLiteral("Scanning watch folders…"));
  QMetaObject::invokeMethod(worker_, [w = worker_] { w->scan(); }, Qt::QueuedConnection);
}

void LibraryService::rebuildIndex() {
  jobStarted(QStringLiteral("Rebuilding search index…"));
  QMetaObject::invokeMethod(worker_, [w = worker_] { w->rebuildIndex(); }, Qt::QueuedConnection);
}

void LibraryService::backfillWordCounts() {
  jobStarted(QStringLiteral("Measuring books for the shelf view…"));
  QMetaObject::invokeMethod(worker_, [w = worker_] { w->backfillWordCounts(); }, Qt::QueuedConnection);
}

void LibraryService::startScanning(int intervalMs) {
  scanning_ = true;
  QMetaObject::invokeMethod(
      worker_, [w = worker_, intervalMs] { w->startTimer(intervalMs); }, Qt::QueuedConnection);
}

void LibraryService::stopScanning() {
  scanning_ = false;
  QMetaObject::invokeMethod(worker_, &LibraryWorker::stopTimer, Qt::QueuedConnection);
}

bool LibraryService::waitForIdle(int timeoutMs) {
  QDeadlineTimer deadline(timeoutMs);
  while (pending_ > 0 && !deadline.hasExpired()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QThread::msleep(5);
  }
  return pending_ == 0;
}

}  // namespace zreader

#include "LibraryService.moc"
