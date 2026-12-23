#pragma once

#include "Update.hpp"

#include <QObject>
#include <QPointer>
#include <QUrl>

#include <QNetworkReply>

class QFile;
class QNetworkAccessManager;

namespace zreader {

// Asks the update server (GitHub, or a mirror) for the latest release:
//   GET https://api.github.com/repos/sbj-ee/zreader/releases/latest
// zreader's repository is private, so the server answers 404 to an anonymous request; an optional read-only access
// token (Preferences > Updates) is sent as "Authorization: token ...", only to that server (tokenMayBeSentTo). One
// request per check(); finished() always fires exactly once per check, and a server that is off or off-network just
// gives an Error result (the caller stays quiet for automatic checks).
class UpdateChecker : public QObject {
  Q_OBJECT
 public:
  enum class Outcome { Release, NoRelease, Error };
  struct Result {
    Outcome outcome = Outcome::Error;
    ReleaseInfo release;  // when outcome == Release
    QString error;        // human-readable, for NoRelease / Error
    bool needsToken = false;  // 401/403/404 without a token: a mirror's repository is private
  };

  explicit UpdateChecker(QObject* parent = nullptr);
  ~UpdateChecker() override;

  // `server` as returned by UpdateSettings::effectiveServer(); `token` may be empty.
  void setServer(const QString& server, const QString& token);
  QString server() const { return server_; }
  void setTimeoutMs(int ms) { timeoutMs_ = ms; }
  bool isRunning() const { return reply_ != nullptr; }

  void check();
  void abort();

  // The request every update fetch uses: User-Agent, redirects only within the server's origin, a transfer timeout,
  // and the token when it may be sent to `url` (same origin as `server`, and tokenMayBeSentTo).
  static QNetworkRequest makeRequest(const QUrl& url, const QString& server, const QString& token, int timeoutMs,
                                     const QByteArray& accept);

  // Message for a failed reply: offline, timeout, 401/403/404 (private repository), other HTTP errors.
  QString failureReason(QNetworkReply* reply, bool* needsToken = nullptr) const;

 signals:
  void finished(const zreader::UpdateChecker::Result& result);

 private:
  void onFinished();

  QNetworkAccessManager* nam_;
  QPointer<QNetworkReply> reply_;
  QString server_;
  QString token_;
  int timeoutMs_ = 5000;
};

// Downloads a release's SHA256SUMS, SHA256SUMS.minisig and package into `dir`. SHA256SUMS must carry a valid minisign
// signature by the release key (updateSigningPublicKey()) before the package is even fetched, and the package must
// match it. Refuses (finished(false, ...)) when the release is unsigned, the build has no key, an asset is missing or
// on another server, a download fails or overruns its size limit, the signature is invalid, or the checksum doesn't
// match.
class UpdateDownloader : public QObject {
  Q_OBJECT
 public:
  explicit UpdateDownloader(QObject* parent = nullptr);
  ~UpdateDownloader() override;

  void setServer(const QString& server, const QString& token);
  void start(const ReleaseInfo& release, const QString& dir);
  void cancel();
  bool isRunning() const { return reply_ != nullptr; }
  void setStallTimeoutMs(int ms) { stallMs_ = ms; }
  // After a successful finished(): the package's SHA-256 from the signed SHA256SUMS (held in memory, for re-checking
  // right before install).
  QString verifiedSha256() const { return verifiedSha_; }
  // Size limits (bytes): SHA256SUMS and its signature, and the package.
  static constexpr qint64 kMaxSmallAsset = 1 << 20;
  static constexpr qint64 kMaxPackage = qint64(2) << 30;
  void setMaxPackageBytesForTests(qint64 n) { maxPackage_ = n; }

 signals:
  // bytesTotal is -1 when unknown.
  void progress(const QString& assetName, qint64 bytesReceived, qint64 bytesTotal);
  // SHA256SUMS.minisig checked out, before the package is fetched: the key id and the signed (trusted) comment.
  void signatureVerified(const QString& keyId, const QString& trustedComment);
  // ok: packagePath is the verified package. !ok: error says why (cancelled too).
  void finished(bool ok, const QString& packagePath, const QString& error);

 private:
  void fetch(const ReleaseAsset& asset, const QString& path, qint64 limit);
  void onReadyRead();
  void onFinished();
  void fail(const QString& error);

  QNetworkAccessManager* nam_;
  QPointer<QNetworkReply> reply_;
  QFile* file_ = nullptr;
  ReleaseAsset package_;
  ReleaseAsset sums_;
  ReleaseAsset sig_;
  QByteArray sumsBytes_;  // verified SHA256SUMS, in memory
  QString verifiedSha_;
  QString dir_;
  QString server_;
  QString blockedRedirect_;  // host of a redirect that was refused
  QString token_;
  QString current_;  // asset being downloaded
  int stage_ = 0;    // 0 idle, 1 SHA256SUMS, 2 SHA256SUMS.minisig, 3 package
  int stallMs_ = 30000;
  qint64 limit_ = 0;
  qint64 maxPackage_ = kMaxPackage;
  qint64 received_ = 0;
  bool cancelled_ = false;
  bool overrun_ = false;
};

}  // namespace zreader
