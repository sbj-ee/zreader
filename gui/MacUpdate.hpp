#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class QProcess;
class QTemporaryDir;

namespace zreader {

// Replaces zreader.app with the one in a verified .dmg (macOS). Two steps, so that a running zreader never has its own
// files changed underneath it:
//   prepare(): mounts the image privately, checks that it holds the expected app and version, copies it to a private folder
//              next to the installed app (the same volume), checks the copy's code signature and unmounts.
//   swap():    exchanges the two bundles. Called as zreader quits; a failure leaves the installed app in place.
// The caller has already verified the .dmg (minisign signature and SHA-256). The old bundle goes to the private folder,
// which the destructor removes.
class MacUpdate : public QObject {
  Q_OBJECT
 public:
  explicit MacUpdate(const QString& bundle, const QString& version, QObject* parent = nullptr);
  ~MacUpdate() override;

  // "/Applications/zreader.app" for ".../zreader.app/Contents/MacOS/zreader"; empty when it isn't in a bundle.
  static QString bundleOf(const QString& executable);
  // Why this bundle can't be replaced (not a bundle, running from the disk image, no permission); empty when it can.
  static QString whyNot(const QString& bundle);
  // Checks an app's Info.plist (as JSON) against what the update should be; empty when it is right, else the reason.
  static QString checkInfo(const QByteArray& json, const QString& bundleId, const QString& version,
                           const QString& systemVersion);

  void prepare(const QString& dmg);
  bool ready() const { return ready_; }
  bool swap(QString* error);
  QString stagedBundle() const { return staged_; }

 signals:
  void prepared(bool ok, const QString& error);

 private:
  using Then = std::function<void(bool ok, const QByteArray& out, const QString& why)>;
  void run(const QString& program, const QStringList& args, Then then);
  void finish(const QString& error);

  QString bundle_;
  QString version_;
  QString staged_;
  std::unique_ptr<QTemporaryDir> staging_;  // next to the installed app
  std::unique_ptr<QTemporaryDir> mount_;
  QProcess* process_ = nullptr;
  bool mounted_ = false;
  bool ready_ = false;
};

}  // namespace zreader
