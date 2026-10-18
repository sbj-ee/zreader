#pragma once

#include "Update.hpp"
#include "UpdateChecker.hpp"

#include <QObject>
#include <QPointer>
#include <QStringList>

#include <functional>
#include <memory>

class QProcess;
class QProgressDialog;
class QSettings;
#include <QTemporaryDir>
class QWidget;

namespace zreader {

// One per main window: Help > Check for Updates, the automatic check shortly after startup (Preferences > Updates, at
// most once a day, silent when the server can't be reached), the offer dialog and the install:
// check -> offer -> download SHA256SUMS + signature + package -> verify -> install -> restart prompt.
// Linux: `pkexec apt install` on the verified .deb (only for a packaged /usr/bin/zreader). macOS: the verified .dmg is
// opened so zreader.app can be dragged to Applications (the same as zterminal). Every dialog is opened with open(),
// not exec(), so the flow is testable; objectNames: updateDialog, updateProgress, updateMessage, updateRestart.
class UpdateManager : public QObject {
  Q_OBJECT
 public:
  enum class Stage { Idle, Checking, Offering, Downloading, Installing, Done };
  Q_ENUM(Stage)

  // `settings` is the window's settings (must outlive the manager); `parent` the window the dialogs belong to.
  UpdateManager(QSettings* settings, QWidget* parent);

  // Help > Check for Updates: always reports (latest / error / dialog).
  void checkNow();
  // Called once from main(): after delayMs, checks quietly if enabled and due.
  void scheduleStartupCheck(int delayMs = 3000);
  // The startup decision, without the timer (tests).
  bool startupCheckIfDue();

  Stage stage() const { return stage_; }
  UpdateChecker* checker() const { return checker_; }
  UpdateDownloader* downloader() const { return downloader_; }
  const ReleaseInfo& lastRelease() const { return release_; }
  QString lastMessage() const { return lastMessage_; }

  // Tests: the version we pretend to run (default versionString()).
  void setCurrentVersionForTests(const QString& v) { currentVersion_ = v; }
  // Tests: run this program instead of `pkexec apt install -y <deb>`; the staged package's absolute path is appended to
  // args. Also skips the /usr/bin check.
  void setInstallerForTests(const QString& program, const QStringList& args);
  // Tests: called instead of relaunching + quitting.
  void setRestartHandlerForTests(std::function<void()> fn) { restartHandler_ = std::move(fn); }
  void resetForTests();

  // {"/usr/bin/pkexec", "/usr/bin/apt", "install", "-y", <absolute .deb path>}: absolute paths only.
  static QStringList installCommand(const QString& debPath);
  // Copies the verified package into a fresh private (0700) directory and re-checks its SHA-256 against `sha256` right
  // before it is handed to the installer. Returns the copy's absolute path, or empty (with *error).
  static QString stageVerifiedPackage(const QString& path, const QString& sha256, QTemporaryDir& into, QString* error);

 signals:
  void stageChanged(zreader::UpdateManager::Stage stage);
  void checkFinished(bool offered);
  void installFinished(bool ok, const QString& message);

 private:
  void startCheck(bool manual);
  void applySettings();
  void onCheckFinished(const UpdateChecker::Result& r);
  void offer();
  void startDownload();
  void onDownloadFinished(bool ok, const QString& packagePath, const QString& error);
  void runInstaller();
  void onInstallerFinished(int exitCode, bool crashed);
  void offerRestart();
  void restart();
  void fallback(const QString& why);
  void message(const QString& title, const QString& text, bool warning);
  void setStage(Stage s);

  QSettings* settings_;
  QPointer<QWidget> window_;
  UpdateChecker* checker_;
  UpdateDownloader* downloader_;
  QPointer<QProgressDialog> progress_;
  QProcess* installer_ = nullptr;
  std::unique_ptr<QTemporaryDir> tmp_;
  std::unique_ptr<QTemporaryDir> installDir_;  // private copy handed to the installer
  ReleaseInfo release_;
  QString packagePath_;
  QString server_;
  QString currentVersion_;
  QString lastMessage_;
  QString signatureNote_;
  QString testProgram_;
  QStringList testArgs_;
  std::function<void()> restartHandler_;
  Stage stage_ = Stage::Idle;
  bool manual_ = false;
  bool startupScheduled_ = false;
};

}  // namespace zreader
