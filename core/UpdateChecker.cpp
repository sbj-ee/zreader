#include "UpdateChecker.hpp"

#include "Minisign.hpp"
#include "Version.hpp"

#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace zreader {

QNetworkRequest UpdateChecker::makeRequest(const QUrl& url, const QString& server, const QString& token, int timeoutMs,
                                           const QByteArray& accept) {
  QNetworkRequest req(url);
  req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("zreader/") + versionString().toUtf8());
  req.setRawHeader("Accept", accept);
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
  req.setTransferTimeout(timeoutMs);  // no bytes for this long -> OperationCanceledError
  if (!token.isEmpty() && !isGitHubServer(server) && sameOrigin(url, QUrl(server)) && tokenMayBeSentTo(url)) {
    req.setRawHeader("Authorization", QByteArray("token ") + token.toUtf8());
  }
  return req;
}

UpdateChecker::UpdateChecker(QObject* parent)
    : QObject(parent), nam_(new QNetworkAccessManager(this)), server_(defaultUpdateServer()) {}

UpdateChecker::~UpdateChecker() {
  if (QNetworkReply* r = reply_.data()) {
    r->disconnect(this);
    r->abort();
  }
}

void UpdateChecker::setServer(const QString& server, const QString& token) {
  server_ = server;
  token_ = token;
}

void UpdateChecker::check() {
  if (reply_) {
    return;  // one at a time; the running check will report
  }
  reply_ = nam_->get(makeRequest(latestReleaseApiUrl(server_), server_, token_, timeoutMs_,
                                 QByteArrayLiteral("application/json")));
  connect(reply_, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64) {
    if (QNetworkReply* r = reply_.data(); r && got > (4 << 20)) {
      r->abort();  // a release record is a few KB; refuse a runaway reply
    }
  });
  connect(reply_, &QNetworkReply::finished, this, &UpdateChecker::onFinished);
}

void UpdateChecker::abort() {
  if (QNetworkReply* r = reply_.data()) {
    r->abort();  // finished() still fires, with an error
  }
}

QString UpdateChecker::failureReason(QNetworkReply* reply, bool* needsToken) const {
  if (needsToken) {
    *needsToken = false;
  }
  const QString host = QUrl(server_).host();
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (isGitHubServer(server_)) {
    if (status == 404) {
      return QStringLiteral("There is no published zreader release on GitHub.");
    }
    if (status == 403 || status == 429) {
      return QStringLiteral("GitHub is limiting requests from this network right now (HTTP %1). Try again later.").arg(status);
    }
  } else if (status == 401 || status == 403 || status == 404) {
    if (token_.isEmpty()) {
      if (needsToken) {
        *needsToken = true;
      }
      return QStringLiteral("The update server (%1) has no release to show without signing in. If the mirror "
                            "is private, add a read-only access token in Preferences > Updates.")
          .arg(host);
    }
    if (status == 404) {
      return QStringLiteral("The update server (%1) has no published zreader release, or the access token can't see "
                            "the repository.")
          .arg(host);
    }
    return QStringLiteral("The update server (%1) refused the access token (HTTP %2). Check it in Preferences > Updates.")
        .arg(host)
        .arg(status);
  }
  if (status >= 400) {
    return QStringLiteral("The update server (%1) answered the update check with HTTP %2.").arg(host).arg(status);
  }
  switch (reply->error()) {
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TimeoutError:
      return QStringLiteral("The update check timed out: %1 did not answer. Check the network "
                            "connection and try again.")
          .arg(host);
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
      return QStringLiteral("Couldn't reach the update server (%1). Check the network connection and try again.")
          .arg(host);
    case QNetworkReply::SslHandshakeFailedError:
      return QStringLiteral("The secure connection to %1 failed: %2").arg(host, reply->errorString());
    default:
      break;
  }
  return QStringLiteral("The update check failed: %1").arg(reply->errorString());
}

void UpdateChecker::onFinished() {
  QNetworkReply* reply = reply_;
  reply_ = nullptr;
  if (!reply) {
    return;
  }
  reply->deleteLater();
  Result r;
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (reply->error() != QNetworkReply::NoError || status >= 400) {
    r.error = failureReason(reply, &r.needsToken);
    r.outcome = (status == 404 || status == 401 || status == 403) ? Outcome::NoRelease : Outcome::Error;
    emit finished(r);
    return;
  }
  QString err;
  const auto info = ReleaseInfo::fromJson(reply->readAll(), &err);
  if (!info) {
    r.error = err;
    emit finished(r);
    return;
  }
  r.outcome = Outcome::Release;
  r.release = *info;
  emit finished(r);
}

UpdateDownloader::UpdateDownloader(QObject* parent)
    : QObject(parent), nam_(new QNetworkAccessManager(this)), server_(defaultUpdateServer()) {}

UpdateDownloader::~UpdateDownloader() {
  if (QNetworkReply* r = reply_.data()) {
    r->disconnect(this);
    r->abort();
  }
  delete file_;
}

void UpdateDownloader::setServer(const QString& server, const QString& token) {
  server_ = server;
  token_ = token;
}

void UpdateDownloader::start(const ReleaseInfo& release, const QString& dir) {
  if (reply_) {
    return;
  }
  cancelled_ = false;
  overrun_ = false;
  dir_ = dir;
  sumsBytes_.clear();
  verifiedSha_.clear();
  auto refuse = [this](const QString& msg) {
    QMetaObject::invokeMethod(this, [this, msg] { emit finished(false, QString(), msg); }, Qt::QueuedConnection);
  };
  // Report asynchronously, like every other outcome.
  const Installability can = installability(release);
  if (!can.ok) {
    refuse(can.reason);
    return;
  }
  package_ = *release.packageAsset();
  sums_ = *release.checksumAsset();
  sig_ = *release.signatureAsset();
  for (const ReleaseAsset* a : {&package_, &sums_, &sig_}) {
    if (!isTrustedAssetUrl(*a, release.tag, server_)) {
      refuse(QStringLiteral("%1 is not on the update server (%2), so it was not downloaded.").arg(a->name, QUrl(server_).host()));
      return;
    }
  }
  stage_ = 1;
  fetch(sums_, QDir(dir_).filePath(sums_.name), kMaxSmallAsset);
}

void UpdateDownloader::fetch(const ReleaseAsset& asset, const QString& path, qint64 limit) {
  delete file_;
  file_ = new QFile(path);
  if (!file_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    fail(QStringLiteral("Couldn't write %1: %2").arg(path, file_->errorString()));
    return;
  }
  current_ = asset.name;
  limit_ = limit;
  received_ = 0;
  blockedRedirect_.clear();
  QNetworkRequest req =
      UpdateChecker::makeRequest(QUrl(asset.url), server_, token_, stallMs_, QByteArrayLiteral("application/octet-stream"));
  // GitHub redirects a download to its asset hosts; follow that and nothing else.
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
  reply_ = nam_->get(req);
  connect(reply_, &QNetworkReply::redirected, this, [this](const QUrl& to) {
    QNetworkReply* r = reply_.data();
    if (!r) {
      return;
    }
    if (isTrustedAssetRedirect(to, server_)) {
      emit r->redirectAllowed();
    } else {
      blockedRedirect_ = to.host();
      r->abort();
    }
  });
  connect(reply_, &QNetworkReply::readyRead, this, &UpdateDownloader::onReadyRead);
  connect(reply_, &QNetworkReply::downloadProgress, this, [this, asset](qint64 got, qint64 total) {
    emit progress(asset.name, got, total > 0 ? total : (asset.size > 0 ? asset.size : -1));
  });
  connect(reply_, &QNetworkReply::finished, this, &UpdateDownloader::onFinished);
}

void UpdateDownloader::onReadyRead() {
  QNetworkReply* r = reply_.data();
  if (!r || !file_) {
    return;
  }
  const QByteArray chunk = r->readAll();
  received_ += chunk.size();
  if (received_ > limit_) {
    overrun_ = true;
    r->abort();  // finished() reports it
    return;
  }
  file_->write(chunk);
}

void UpdateDownloader::cancel() {
  cancelled_ = true;
  if (QNetworkReply* r = reply_.data()) {
    r->abort();
  }
}

void UpdateDownloader::fail(const QString& error) {
  stage_ = 0;
  if (file_) {
    file_->close();
    file_->remove();
    delete file_;
    file_ = nullptr;
  }
  emit finished(false, QString(), error);
}

void UpdateDownloader::onFinished() {
  QNetworkReply* reply = reply_;
  reply_ = nullptr;
  if (!reply) {
    return;
  }
  reply->deleteLater();
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (cancelled_) {
    fail(QStringLiteral("Download cancelled."));
    return;
  }
  if (!blockedRedirect_.isEmpty()) {
    fail(QStringLiteral("The download of %1 was redirected to %2, which is not a release-file host, so nothing was "
                        "installed.")
             .arg(current_, blockedRedirect_));
    return;
  }
  if (overrun_) {
    fail(QStringLiteral("%1 is larger than expected, so the download was stopped and nothing was installed.")
             .arg(current_));
    return;
  }
  if (reply->error() != QNetworkReply::NoError || status >= 400) {
    QString why;
    if (status == 404) {
      why = QStringLiteral("%1 is no longer on the release page.").arg(current_);
    } else if (status == 401 || status == 403) {
      why = QStringLiteral("The update server refused to send %1 (HTTP %2). Check the access token in Preferences > "
                           "Updates.")
                .arg(current_)
                .arg(status);
    } else if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError) {
      // The transfer timeout reports OperationCanceledError in Qt 6.4 and TimeoutError in newer Qt.
      why = QStringLiteral("The download of %1 stalled. Check the network connection and try again.").arg(current_);
    } else {
      why = QStringLiteral("Downloading %1 failed: %2").arg(current_, reply->errorString());
    }
    fail(why);
    return;
  }
  const QByteArray rest = reply->readAll();
  received_ += rest.size();
  if (received_ > limit_) {
    fail(QStringLiteral("%1 is larger than expected, so the download was stopped and nothing was installed.")
             .arg(current_));
    return;
  }
  file_->write(rest);
  file_->close();
  auto readBack = [](const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
  };
  if (stage_ == 1) {
    sumsBytes_ = readBack(file_->fileName());
    stage_ = 2;
    fetch(sig_, QDir(dir_).filePath(sig_.name), kMaxSmallAsset);
    return;
  }
  if (stage_ == 2) {
    // Check the signature before fetching the package at all.
    QString keyError;
    const auto key = MinisignPublicKey::parse(updateSigningPublicKey(), &keyError);
    if (!key) {
      fail(QStringLiteral("The built-in update-signing key is invalid (%1), so nothing was installed.").arg(keyError));
      return;
    }
    const MinisignResult sig = verifyMinisign(sumsBytes_, readBack(file_->fileName()), *key);
    if (!sig.ok) {
      sumsBytes_.clear();
      fail(QStringLiteral("The release's SHA256SUMS signature is not valid (%1), so nothing was downloaded or "
                          "installed.")
               .arg(sig.error));
      return;
    }
    emit signatureVerified(key->keyIdHex(), sig.trustedComment);
    stage_ = 3;
    fetch(package_, QDir(dir_).filePath(package_.name), maxPackage_);
    return;
  }
  // Package present: verify it against the signed SHA256SUMS (in memory).
  const QString packagePath = file_->fileName();
  const ChecksumResult check = verifyChecksum(packagePath, sumsBytes_, package_.name);
  if (!check.ok()) {
    fail(check.message());  // also deletes the unverified package
    return;
  }
  verifiedSha_ = check.expected;
  delete file_;
  file_ = nullptr;
  stage_ = 0;
  emit finished(true, packagePath, QString());
}

}  // namespace zreader
