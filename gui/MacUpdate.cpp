#include "MacUpdate.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QVersionNumber>

#include <cerrno>
#include <cstdio>
#include <cstring>
#ifdef Q_OS_MACOS
#include <sys/stdio.h>
#endif

namespace zreader {

namespace {
// Absolute paths: never whatever $PATH finds first.
const QString kHdiutil = QStringLiteral("/usr/bin/hdiutil");
const QString kDitto = QStringLiteral("/usr/bin/ditto");
const QString kPlutil = QStringLiteral("/usr/bin/plutil");
const QString kCodesign = QStringLiteral("/usr/bin/codesign");
const QString kBundleId = QStringLiteral("com.sbj-ee.zreader");
const QString kAppName = QStringLiteral("zreader.app");
}  // namespace

MacUpdate::MacUpdate(const QString& bundle, const QString& version, QObject* parent)
    : QObject(parent), bundle_(QDir::cleanPath(bundle)), version_(version) {}

MacUpdate::~MacUpdate() {
  if (process_) {
    process_->disconnect(this);
    process_->kill();
    process_->waitForFinished(5000);
  }
  if (mounted_) {
    QProcess::execute(kHdiutil, {QStringLiteral("detach"), mount_->path(), QStringLiteral("-force"), QStringLiteral("-quiet")});
  }
}

QString MacUpdate::bundleOf(const QString& executable) {
  static const QString kInside = QStringLiteral("/Contents/MacOS");
  const QString dir = QFileInfo(executable).path();
  if (!dir.endsWith(QStringLiteral(".app") + kInside)) {
    return {};
  }
  return dir.left(dir.size() - kInside.size());
}

QString MacUpdate::whyNot(const QString& bundle) {
  if (bundle.isEmpty() || !QFileInfo(bundle).isDir()) {
    return tr("This zreader is not running from an app bundle.");
  }
  if (bundle.contains(QStringLiteral("/AppTranslocation/")) || bundle.startsWith(QStringLiteral("/Volumes/"))) {
    return tr("zreader is running from a disk image or a temporary copy. Drag it to Applications first.");
  }
  const QFileInfo info(bundle);
  if (info.isSymLink()) {
    return tr("%1 is a link to another place.").arg(bundle);
  }
  if (!info.isWritable() || !QFileInfo(info.path()).isWritable()) {
    return tr("You don't have permission to change %1.").arg(bundle);
  }
  return {};
}

QString MacUpdate::checkInfo(const QByteArray& json, const QString& bundleId, const QString& version,
                             const QString& systemVersion) {
  const QJsonObject o = QJsonDocument::fromJson(json).object();
  const QString id = o.value(QStringLiteral("CFBundleIdentifier")).toString();
  if (id != bundleId) {
    return tr("The disk image doesn't contain zreader.");
  }
  const QString found = o.value(QStringLiteral("CFBundleShortVersionString")).toString();
  if (found != version) {
    return tr("The disk image contains zreader %1, not %2.").arg(found, version);
  }
  const QString min = o.value(QStringLiteral("LSMinimumSystemVersion")).toString();
  if (QVersionNumber::compare(QVersionNumber::fromString(min), QVersionNumber::fromString(systemVersion)) > 0) {
    return tr("zreader %1 needs macOS %2 or later.").arg(version, min);
  }
  return {};
}

void MacUpdate::run(const QString& program, const QStringList& args, Then then) {
  auto* p = new QProcess(this);
  process_ = p;
  const auto done = [this, p, program, then = std::move(then)](bool ok) {
    if (process_ != p) {
      return;  // already reported
    }
    process_ = nullptr;
    const QByteArray out = p->readAllStandardOutput();
    const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
    p->deleteLater();
    then(ok, out, ok ? QString() : tr("%1 failed: %2").arg(QFileInfo(program).fileName(), err.isEmpty() ? tr("no details") : err.right(400)));
  };
  connect(p, &QProcess::finished, this, [done](int code, QProcess::ExitStatus st) { done(code == 0 && st == QProcess::NormalExit); });
  connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) {
      done(false);
    }
  });
  p->start(program, args);  // argv list, no shell
}

void MacUpdate::prepare(const QString& dmg) {
  ready_ = false;
  const QString dir = QFileInfo(bundle_).path();
  // A copy left behind by a crash, or by a forced quit, during an earlier update.
  for (const QFileInfo& old : QDir(dir).entryInfoList({QStringLiteral(".zreader-update-*")}, QDir::Dirs | QDir::Hidden | QDir::NoSymLinks)) {
    if (old.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 60 * 60) {
      QDir(old.filePath()).removeRecursively();
    }
  }
  // Same volume as the installed app, so the swap is a rename; QTemporaryDir makes it private (0700).
  staging_ = std::make_unique<QTemporaryDir>(dir + QStringLiteral("/.zreader-update-XXXXXX"));
  mount_ = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/zreader-mount-XXXXXX"));
  if (!staging_->isValid() || !mount_->isValid()) {
    finish(tr("Couldn't create a folder in %1.").arg(staging_->isValid() ? QDir::tempPath() : dir));
    return;
  }
  staged_ = staging_->filePath(kAppName);
  const QString source = QDir(mount_->path()).filePath(kAppName);
  run(kHdiutil,
      {QStringLiteral("attach"), dmg, QStringLiteral("-readonly"), QStringLiteral("-nobrowse"), QStringLiteral("-noautoopen"),
       QStringLiteral("-mountpoint"), mount_->path()},
      [this, source](bool ok, const QByteArray&, const QString& why) {
        if (!ok) {
          finish(why);
          return;
        }
        mounted_ = true;
        const QFileInfo app(source);
        if (!app.isDir() || app.isSymLink()) {
          finish(tr("The disk image doesn't contain zreader."));
          return;
        }
        run(kDitto, {source, staged_}, [this](bool copied, const QByteArray&, const QString& copyWhy) {
          if (!copied) {
            finish(copyWhy);
            return;
          }
          // From here on only the copy counts: it is what gets installed.
          run(kPlutil,
              {QStringLiteral("-convert"), QStringLiteral("json"), QStringLiteral("-o"), QStringLiteral("-"),
               staged_ + QStringLiteral("/Contents/Info.plist")},
              [this](bool read, const QByteArray& json, const QString& readWhy) {
                const QString wrong = read ? checkInfo(json, kBundleId, version_, QSysInfo::productVersion()) : readWhy;
                if (!wrong.isEmpty()) {
                  finish(wrong);
                  return;
                }
                run(kCodesign, {QStringLiteral("--verify"), QStringLiteral("--deep"), QStringLiteral("--strict"), staged_},
                    [this](bool signedOk, const QByteArray&, const QString& signWhy) {
                      finish(signedOk ? QString() : signWhy);
                    });
              });
        });
      });
}

void MacUpdate::finish(const QString& error) {
  if (mounted_) {
    run(kHdiutil, {QStringLiteral("detach"), mount_->path(), QStringLiteral("-force")},
        [this, error](bool ok, const QByteArray&, const QString&) {
          mounted_ = false;
          if (!ok) {
            mount_->setAutoRemove(false);  // still mounted: it goes away at the next restart of the Mac
          }
          finish(error);
        });
    return;
  }
  ready_ = error.isEmpty();
  if (!ready_) {
    staging_.reset();
  }
  emit prepared(ready_, error);
}

bool MacUpdate::swap(QString* error) {
  const auto fail = [this, error](int code) {
    if (error) {
      *error = tr("Couldn't replace %1: %2.").arg(bundle_, QString::fromLocal8Bit(std::strerror(code)));
    }
    return false;
  };
  if (!ready_) {
    return fail(ENOENT);
  }
  ready_ = false;
  const QByteArray installed = QFile::encodeName(bundle_);
  const QByteArray fresh = QFile::encodeName(staged_);
#ifdef Q_OS_MACOS
  // One atomic step: there is always a complete zreader.app in place. Not every file system can do it.
  if (::renamex_np(fresh.constData(), installed.constData(), RENAME_SWAP) == 0) {
    return true;
  }
  if (errno != ENOTSUP && errno != EINVAL) {
    return fail(errno);
  }
#endif
  const QByteArray old = QFile::encodeName(staging_->filePath(QStringLiteral("old.app")));
  if (std::rename(installed.constData(), old.constData()) != 0) {
    return fail(errno);
  }
  if (std::rename(fresh.constData(), installed.constData()) != 0) {
    const int code = errno;
    if (std::rename(old.constData(), installed.constData()) != 0) {
      staging_->setAutoRemove(false);  // never delete the only copy left
    }
    return fail(code);
  }
  return true;
}

}  // namespace zreader
