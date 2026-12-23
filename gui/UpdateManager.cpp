#include "UpdateManager.hpp"

#include "MacUpdate.hpp"
#include "Version.hpp"
#include "UpdateDialog.hpp"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

namespace zreader {

namespace {
const QString kInstalledBinary = QStringLiteral("/usr/bin/zreader");
// Absolute paths: never whatever "pkexec"/"apt" $PATH finds first.
const QString kPkexec = QStringLiteral("/usr/bin/pkexec");
const QString kApt = QStringLiteral("/usr/bin/apt");
const QString kCancelled = QStringLiteral("Download cancelled.");
}  // namespace

UpdateManager::UpdateManager(QSettings* settings, QWidget* parent)
    : QObject(parent),
      settings_(settings),
      window_(parent),
      checker_(new UpdateChecker(this)),
      downloader_(new UpdateDownloader(this)),
      currentVersion_(versionString()) {
  connect(checker_, &UpdateChecker::finished, this, &UpdateManager::onCheckFinished);
  connect(downloader_, &UpdateDownloader::finished, this, &UpdateManager::onDownloadFinished);
  connect(downloader_, &UpdateDownloader::signatureVerified, this, [this](const QString& keyId, const QString&) {
    signatureNote_ = tr("Signature verified (key %1).").arg(keyId);
  });
  connect(downloader_, &UpdateDownloader::progress, this, [this](const QString& name, qint64 got, qint64 total) {
    if (!progress_) {
      return;
    }
    const QString line = tr("Downloading %1…").arg(name);
    progress_->setLabelText(signatureNote_.isEmpty() ? line : signatureNote_ + QLatin1Char('\n') + line);
    if (total > 0) {
      progress_->setMaximum(1000);
      progress_->setValue(static_cast<int>(got * 1000 / total));
    } else {
      progress_->setMaximum(0);  // busy
    }
  });
  // macOS: swap the app only now, when this process no longer needs its own files.
  connect(qApp, &QCoreApplication::aboutToQuit, this, &UpdateManager::applyPendingUpdate);
}

UpdateManager::~UpdateManager() = default;

QString UpdateManager::buttonText() const {
  if (restartPending_) {
    return tr("Restart to update");
  }
  const UpdateSettings s = UpdateSettings::load(*settings_);
  ReleaseInfo r;
  r.tag = s.availableTag;
  r.version = SemVer::parse(s.availableTag);
  if (!r.version.valid || !UpdatePolicy::shouldOffer(r, currentVersion_, s, /*manual=*/false)) {
    return {};
  }
  return tr("Update to %1").arg(r.version.toString());
}

void UpdateManager::showUpdate() { checkNow(); }

void UpdateManager::reportInstallError() {
  UpdateSettings s = UpdateSettings::load(*settings_);
  if (s.installError.isEmpty()) {
    return;
  }
  const QString text = s.installError;
  s.installError.clear();
  s.save(*settings_);
  message(tr("Update Not Installed"), text, true);
}

void UpdateManager::setStage(Stage s) {
  if (stage_ != s) {
    stage_ = s;
    emit stageChanged(s);
  }
}

void UpdateManager::setInstallerForTests(const QString& program, const QStringList& args) {
  testProgram_ = program;
  testArgs_ = args;
}

void UpdateManager::resetForTests() {
  checker_->abort();
  downloader_->cancel();
  tmp_.reset();
  installDir_.reset();
  macUpdate_.reset();
  restartPending_ = false;
  relaunch_ = false;
  release_ = {};
  packagePath_.clear();
  lastMessage_.clear();
  signatureNote_.clear();
  startupScheduled_ = false;
  stage_ = Stage::Idle;
}

QStringList UpdateManager::installCommand(const QString& debPath) {
  // An absolute path makes apt treat the argument as a file, not a package name.
  return {kPkexec, kApt, QStringLiteral("install"), QStringLiteral("-y"), QFileInfo(debPath).absoluteFilePath()};
}

QString UpdateManager::stageVerifiedPackage(const QString& path, const QString& sha256, QTemporaryDir& into,
                                            QString* error) {
  auto fail = [error](const QString& why) {
    if (error) {
      *error = why;
    }
    return QString();
  };
  if (!into.isValid()) {
    return fail(QStringLiteral("Couldn't create a private folder for the package."));
  }
  // QTemporaryDir creates it 0700; make sure.
  QFile::setPermissions(into.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  const QString dest = QDir(into.path()).filePath(QFileInfo(path).fileName());
  if (!QFile::copy(path, dest)) {
    return fail(QStringLiteral("Couldn't copy the package to %1.").arg(into.path()));
  }
  QFile::setPermissions(dest, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup |
                                  QFileDevice::ReadOther);
  if (sha256.isEmpty() || sha256OfFile(dest) != sha256.toLower()) {
    QFile::remove(dest);
    return fail(QStringLiteral("The package changed after it was verified, so it was not installed."));
  }
  return QFileInfo(dest).absoluteFilePath();
}

void UpdateManager::checkNow() {
  startCheck(true);
}

void UpdateManager::scheduleStartupCheck(int delayMs) {
  if (startupScheduled_) {
    return;
  }
  startupScheduled_ = true;
  reportInstallError();
  QTimer::singleShot(delayMs, this, [this] { startupCheckIfDue(); });
}

bool UpdateManager::startupCheckIfDue() {
  if (!UpdatePolicy::shouldCheckAtStartup(UpdateSettings::load(*settings_), QDateTime::currentDateTimeUtc())) {
    return false;
  }
  startCheck(false);
  return true;
}

void UpdateManager::applySettings() {
  const UpdateSettings s = UpdateSettings::load(*settings_);
  server_ = s.effectiveServer();
  checker_->setServer(server_, s.token);
  downloader_->setServer(server_, s.token);
}

void UpdateManager::startCheck(bool manual) {
  if (restartPending_) {
    if (manual) {
      offerRestart();
    }
    return;
  }
  if (stage_ != Stage::Idle && stage_ != Stage::Done) {
    if (manual && stage_ == Stage::Checking) {
      manual_ = true;  // a quiet startup check becomes a reported one
    }
    return;
  }
  manual_ = manual;
  applySettings();
  setStage(Stage::Checking);
  checker_->check();
}

void UpdateManager::onCheckFinished(const UpdateChecker::Result& r) {
  if (!manual_) {
    // Count the attempt even if it failed, so an off-network start doesn't turn into a request at every startup.
    UpdateSettings s = UpdateSettings::load(*settings_);
    s.lastCheck = QDateTime::currentDateTimeUtc();
    s.save(*settings_);
  }
  setStage(Stage::Idle);
  if (r.outcome != UpdateChecker::Outcome::Release) {
    lastMessage_ = r.error;
    if (manual_) {
      message(tr("Check for Updates"), r.error, r.outcome == UpdateChecker::Outcome::Error);
    }
    emit checkFinished(false);
    return;
  }
  release_ = r.release;
  UpdateSettings settings = UpdateSettings::load(*settings_);
  settings.availableTag = isNewerVersion(release_.tag, currentVersion_) ? release_.tag : QString();
  settings.save(*settings_);
  emit buttonChanged();
  if (!UpdatePolicy::shouldOffer(release_, currentVersion_, settings, manual_)) {
    lastMessage_ = tr("You're running the latest version of zreader (%1).").arg(currentVersion_);
    if (manual_) {
      if (isNewerVersion(currentVersion_, release_.tag)) {
        lastMessage_ = tr("You're running zreader %1, newer than the latest release (%2).").arg(currentVersion_, release_.tag);
      }
      message(tr("Check for Updates"), lastMessage_, false);
    }
    emit checkFinished(false);
    return;
  }
  if (!manual_ && settings.announcedTag == release_.tag) {
    emit checkFinished(false);  // seen before: the button is enough
    return;
  }
  settings.announcedTag = release_.tag;
  settings.save(*settings_);
  offer();
  emit checkFinished(true);
}

void UpdateManager::offer() {
  setStage(Stage::Offering);
  auto* dlg = new UpdateDialog(release_, currentVersion_, server_, window_);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  connect(dlg, &QDialog::finished, this, [this](int result) {
    if (result == UpdateDialog::Skip) {
      UpdateSettings s = UpdateSettings::load(*settings_);
      s.skippedVersion = release_.tag;
      s.save(*settings_);
      setStage(Stage::Idle);
      emit buttonChanged();
    } else if (result == UpdateDialog::Install) {
      startDownload();
    } else {
      setStage(Stage::Idle);
    }
  });
  dlg->open();
}

void UpdateManager::startDownload() {
  tmp_ = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/zreader-update-XXXXXX"));
  if (!tmp_->isValid()) {
    message(tr("Update"), tr("Couldn't create a temporary folder for the download."), true);
    setStage(Stage::Idle);
    return;
  }
  setStage(Stage::Downloading);
  signatureNote_.clear();
  progress_ = new QProgressDialog(tr("Downloading…"), tr("Cancel"), 0, 0, window_);
  progress_->setObjectName(QStringLiteral("updateProgress"));
  progress_->setWindowTitle(tr("Updating zreader"));
  progress_->setAttribute(Qt::WA_DeleteOnClose);
  progress_->setAutoClose(false);
  progress_->setAutoReset(false);
  progress_->setMinimumDuration(0);
  connect(progress_, &QProgressDialog::canceled, downloader_, &UpdateDownloader::cancel);
  progress_->open();
  downloader_->start(release_, tmp_->path());
}

void UpdateManager::onDownloadFinished(bool ok, const QString& packagePath, const QString& error) {
  if (progress_) {
    progress_->disconnect(downloader_);
    progress_->close();
  }
  if (!ok) {
    tmp_.reset();
    setStage(Stage::Idle);
    lastMessage_ = error;
    if (error != kCancelled) {
      message(tr("Update Not Installed"), error, true);
    }
    emit installFinished(false, error);
    return;
  }
  packagePath_ = packagePath;
  runInstaller();
}

void UpdateManager::runInstaller() {
  const QString packageName = QFileInfo(packagePath_).fileName();
  // Hand the installer a private copy, re-verified against the signed hash at the last moment.
  installDir_ = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/zreader-install-XXXXXX"));
  QString stageError;
  const QString staged = stageVerifiedPackage(packagePath_, downloader_->verifiedSha256(), *installDir_, &stageError);
  if (staged.isEmpty()) {
    installDir_.reset();
    tmp_.reset();
    setStage(Stage::Idle);
    lastMessage_ = stageError;
    message(tr("Update Not Installed"), stageError, true);
    emit installFinished(false, stageError);
    return;
  }
  QString program;
  QStringList args;
  if (!testProgram_.isEmpty()) {
    program = testProgram_;
    args = testArgs_;
    args << staged;
  } else {
#if defined(Q_OS_MACOS)
    replaceApp(staged);
    return;
#else
    // Only replace a packaged install; a build-tree or /usr/local binary isn't the one apt updates.
    if (QCoreApplication::applicationFilePath() != kInstalledBinary) {
      fallback(tr("This zreader (%1) wasn't installed from the .deb, so the package can't be installed in its place "
                  "automatically.")
                   .arg(QCoreApplication::applicationFilePath()));
      return;
    }
    const QStringList cmd = installCommand(staged);
    if (!QFileInfo(cmd.at(0)).isExecutable() || !QFileInfo(cmd.at(1)).isExecutable()) {
      fallback(tr("pkexec or apt isn't available, so the package can't be installed from here."));
      return;
    }
    program = cmd.at(0);
    args = cmd.mid(1);
#endif
  }
  setStage(Stage::Installing);
  showInstallProgress(
      tr("Signature and SHA256 verified.\nInstalling %1…\nEnter your password in the system prompt.").arg(packageName));

  installer_ = new QProcess(this);
  installer_->setWorkingDirectory(installDir_->path());
  installer_->setProcessChannelMode(QProcess::MergedChannels);
  connect(installer_, &QProcess::finished, this,
          [this](int code, QProcess::ExitStatus st) { onInstallerFinished(code, st == QProcess::CrashExit); });
  connect(installer_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) {
      onInstallerFinished(127, false);
    }
  });
  installer_->start(program, args);  // argv list, no shell
}

void UpdateManager::showInstallProgress(const QString& text) {
  auto* box = new QProgressDialog(text, QString(), 0, 0, window_);
  progress_ = box;
  box->setObjectName(QStringLiteral("updateProgress"));
  box->setWindowTitle(tr("Updating zreader"));
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setMinimumDuration(0);
  box->setCancelButton(nullptr);
  box->open();
}

// macOS: get the new app ready next to the installed one; applyPendingUpdate() puts it in place as zreader quits.
void UpdateManager::replaceApp(const QString& dmg) {
  const QString bundle = testBundle_.isEmpty() ? MacUpdate::bundleOf(QCoreApplication::applicationFilePath()) : testBundle_;
  setStage(Stage::Installing);
  if (const QString why = MacUpdate::whyNot(bundle); !why.isEmpty()) {
    openDiskImage(dmg, why);
    return;
  }
  showInstallProgress(tr("Signature and SHA256 verified.\nPreparing zreader %1…").arg(release_.version.toString()));
  macUpdate_ = std::make_unique<MacUpdate>(bundle, release_.version.toString());
  connect(macUpdate_.get(), &MacUpdate::prepared, this, [this, dmg](bool ok, const QString& error) {
    if (progress_) {
      progress_->close();
    }
    if (!ok) {
      openDiskImage(dmg, error);
      return;
    }
    setStage(Stage::Done);
    restartPending_ = true;
    lastMessage_ = tr("zreader %1 is ready to install.").arg(release_.tag);
    tmp_.reset();
    installDir_.reset();
    emit buttonChanged();
    emit installFinished(true, lastMessage_);
    offerRestart();
  });
  macUpdate_->prepare(dmg);
}

// macOS, when zreader can't replace itself: open the verified .dmg so the user can drag zreader.app to Applications.
void UpdateManager::openDiskImage(const QString& dmg, const QString& why) {
  if (!testBundle_.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(dmg))) {
    fallback(why);
    return;
  }
  setStage(Stage::Done);
  lastMessage_ = tr("zreader %1 was downloaded and verified, but zreader can't replace itself here: %2\n\nThe disk image is "
                    "open: quit zreader, drag zreader.app to Applications, then open zreader again.")
                     .arg(release_.tag, why);
  message(tr("Update Ready"), lastMessage_, false);
  emit installFinished(true, lastMessage_);
}

void UpdateManager::applyPendingUpdate() {
  if (!macUpdate_ || !macUpdate_->ready()) {
    return;
  }
  QString error;
  if (!macUpdate_->swap(&error)) {
    UpdateSettings s = UpdateSettings::load(*settings_);
    s.installError = tr("zreader %1 was not installed. %2\n\nIf macOS blocked it, allow zreader in System Settings > Privacy & "
                        "Security > App Management and try again, or install the .dmg from the release page.")
                         .arg(release_.version.toString(), error);
    s.save(*settings_);
  }
  if (relaunch_) {
    const QString bundle = testBundle_.isEmpty() ? MacUpdate::bundleOf(QCoreApplication::applicationFilePath()) : testBundle_;
    QStringList args{QStringLiteral("-n")};
    if (qEnvironmentVariableIsSet("ZREADER_DATA_DIR")) {  // the same library as this one
      args << QStringLiteral("--env") << QStringLiteral("ZREADER_DATA_DIR=") + qEnvironmentVariable("ZREADER_DATA_DIR");
    }
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), args << bundle);
  }
}

void UpdateManager::onInstallerFinished(int exitCode, bool crashed) {
  if (!installer_) {
    return;
  }
  const QString output = QString::fromLocal8Bit(installer_->readAll()).trimmed();
  installer_->deleteLater();
  installer_ = nullptr;
  if (progress_) {
    progress_->close();
  }
  if (crashed || exitCode != 0) {
    QString why;
    if (exitCode == 126) {
      why = tr("The password prompt was dismissed, so nothing was installed.");
    } else if (exitCode == 127) {
      why = tr("Not authorised to install packages (pkexec exit 127).");
    } else {
      why = tr("apt couldn't install the package (exit %1).").arg(exitCode);
      if (!output.isEmpty()) {
        why += QLatin1Char('\n') + output.right(600);
      }
    }
    fallback(why);
    return;
  }
  setStage(Stage::Done);
  lastMessage_ = tr("zreader %1 was installed.").arg(release_.tag);
  tmp_.reset();  // remove the downloaded package
  installDir_.reset();
  restartPending_ = true;
  emit buttonChanged();
  emit installFinished(true, lastMessage_);
  offerRestart();
}

void UpdateManager::offerRestart() {
  const QString text = macUpdate_ ? tr("zreader %1 is ready. Restart zreader now to use it?\n\nYour library and reading positions "
                                       "are kept. If you choose Later, it is installed when you quit zreader.")
                                        .arg(release_.tag)
                                  : tr("zreader %1 was installed. Restart zreader now to use it?\n\nYour library and reading "
                                       "positions are kept.")
                                        .arg(release_.tag);
  auto* box = new QMessageBox(QMessageBox::Question, tr("Restart zreader"), text, QMessageBox::NoButton, window_);
  box->setObjectName(QStringLiteral("updateRestart"));
  box->setAttribute(Qt::WA_DeleteOnClose);
  QPushButton* restartBtn = box->addButton(tr("&Restart Now"), QMessageBox::AcceptRole);
  restartBtn->setObjectName(QStringLiteral("restartNow"));
  QPushButton* laterBtn = box->addButton(tr("&Later"), QMessageBox::RejectRole);
  laterBtn->setObjectName(QStringLiteral("restartLater"));
  box->setDefaultButton(restartBtn);
  // Only once the box is gone: macOS refuses to quit an application while a dialog is still open.
  connect(box, &QDialog::finished, this, [this, box, restartBtn] {
    if (box->clickedButton() == restartBtn) {
      QTimer::singleShot(0, this, [this] { restart(); });
    }
  });
  box->open();
}

void UpdateManager::restart() {
  if (restartHandler_) {
    restartHandler_();
    return;
  }
  if (macUpdate_) {
    relaunch_ = true;  // applyPendingUpdate() starts the new version once it is in place
    QCoreApplication::quit();
    return;
  }
  // The new process inherits the environment (so a --data-dir / ZREADER_DATA_DIR library is the same one). quit() closes
  // the window normally, so the reading position and settings are saved first.
  QProcess::startDetached(kInstalledBinary, {});
  QCoreApplication::quit();
}

void UpdateManager::fallback(const QString& why) {
  setStage(Stage::Idle);
  if (tmp_) {
    tmp_->setAutoRemove(false);  // keep the verified package for a manual install
  }
#if defined(Q_OS_MACOS)
  const QString text =
      tr("%1\n\nThe verified package is at:\n%2\n\nOpen the .dmg and drag zreader.app to Applications.\n\nOpening the "
         "release page.")
          .arg(why, packagePath_);
#else
  const QString text = tr("%1\n\nThe verified package is at:\n%2\n\nInstall it with:\nsudo apt install %2\n\nOpening the "
                          "release page.")
                           .arg(why, packagePath_);
#endif
  lastMessage_ = text;
  if (isTrustedReleasePageUrl(release_.htmlUrl, server_) && testProgram_.isEmpty()) {
    QDesktopServices::openUrl(QUrl(release_.htmlUrl));
  }
  message(tr("Update Not Installed"), text, true);
  emit installFinished(false, text);
}

void UpdateManager::message(const QString& title, const QString& text, bool warning) {
  lastMessage_ = text;
  auto* box = new QMessageBox(warning ? QMessageBox::Warning : QMessageBox::Information, title, text, QMessageBox::Ok,
                              window_);
  box->setObjectName(QStringLiteral("updateMessage"));
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setTextInteractionFlags(Qt::TextSelectableByMouse);
  box->open();
}

}  // namespace zreader
