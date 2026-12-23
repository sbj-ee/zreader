#include "Update.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>


namespace zreader {

namespace {

bool isNumeric(const QString& s) {
  if (s.isEmpty()) {
    return false;
  }
  for (QChar c : s) {
    if (!c.isDigit()) {
      return false;
    }
  }
  return true;
}

bool isPrivateIPv4(const QHostAddress& a) {
  const quint32 v = a.toIPv4Address();
  return (v >> 24) == 10 || (v >> 20) == 0xAC1 /* 172.16/12 */ || (v >> 16) == 0xC0A8 /* 192.168/16 */ ||
         (v >> 16) == 0xA9FE /* 169.254/16 */ || (v >> 24) == 127;
}

}  // namespace

SemVer SemVer::parse(const QString& text) {
  SemVer v;
  QString s = text.trimmed();
  if (s.startsWith(QLatin1Char('v')) || s.startsWith(QLatin1Char('V'))) {
    s.remove(0, 1);
  }
  if (const qsizetype plus = s.indexOf(QLatin1Char('+')); plus >= 0) {
    s.truncate(plus);  // build metadata: ignored
  }
  QString pre;
  // Debian spells prereleases with '~' (1.0.0~rc1).
  qsizetype dash = s.indexOf(QLatin1Char('-'));
  if (dash < 0) {
    dash = s.indexOf(QLatin1Char('~'));
  }
  if (dash >= 0) {
    pre = s.mid(dash + 1);
    s.truncate(dash);
  }
  const QStringList parts = s.split(QLatin1Char('.'));
  if (parts.isEmpty() || parts.size() > 3) {
    return v;
  }
  int nums[3] = {0, 0, 0};
  for (qsizetype i = 0; i < parts.size(); ++i) {
    if (!isNumeric(parts[i]) || parts[i].size() > 9) {
      return v;
    }
    nums[i] = parts[i].toInt();
  }
  v.major = nums[0];
  v.minor = nums[1];
  v.patch = nums[2];
  if (!pre.isEmpty()) {
    v.prerelease = pre.split(QLatin1Char('.'));
    for (const QString& p : v.prerelease) {
      if (p.isEmpty()) {
        return SemVer{};
      }
    }
  } else if (dash >= 0) {
    return SemVer{};  // "1.0.0-"
  }
  v.valid = true;
  return v;
}

QString SemVer::toString() const {
  QString s = QStringLiteral("%1.%2.%3").arg(major).arg(minor).arg(patch);
  if (!prerelease.isEmpty()) {
    s += QLatin1Char('-') + prerelease.join(QLatin1Char('.'));
  }
  return s;
}

int SemVer::compare(const SemVer& a, const SemVer& b) {
  if (a.major != b.major) {
    return a.major < b.major ? -1 : 1;
  }
  if (a.minor != b.minor) {
    return a.minor < b.minor ? -1 : 1;
  }
  if (a.patch != b.patch) {
    return a.patch < b.patch ? -1 : 1;
  }
  // A release ranks above any of its prereleases.
  if (a.prerelease.isEmpty() || b.prerelease.isEmpty()) {
    return a.prerelease.isEmpty() == b.prerelease.isEmpty() ? 0 : (a.prerelease.isEmpty() ? 1 : -1);
  }
  for (qsizetype i = 0; i < std::min(a.prerelease.size(), b.prerelease.size()); ++i) {
    const QString& x = a.prerelease[i];
    const QString& y = b.prerelease[i];
    const bool nx = isNumeric(x);
    const bool ny = isNumeric(y);
    if (nx && ny) {
      const qint64 ix = x.toLongLong();
      const qint64 iy = y.toLongLong();
      if (ix != iy) {
        return ix < iy ? -1 : 1;
      }
    } else if (nx != ny) {
      return nx ? -1 : 1;  // numeric identifiers sort first
    } else if (const int c = QString::compare(x, y); c != 0) {
      return c < 0 ? -1 : 1;
    }
  }
  if (a.prerelease.size() != b.prerelease.size()) {
    return a.prerelease.size() < b.prerelease.size() ? -1 : 1;
  }
  return 0;
}

bool isNewerVersion(const QString& candidate, const QString& current) {
  const SemVer c = SemVer::parse(candidate);
  const SemVer r = SemVer::parse(current);
  return c.valid && r.valid && SemVer::compare(c, r) > 0;
}

UpdatePlatform currentUpdatePlatform() {
#if defined(Q_OS_MACOS)
  return UpdatePlatform::MacOS;
#else
  return UpdatePlatform::Linux;
#endif
}

std::optional<ReleaseInfo> ReleaseInfo::fromJson(const QByteArray& json, QString* error) {
  auto fail = [error](const QString& m) -> std::optional<ReleaseInfo> {
    if (error) {
      *error = m;
    }
    return std::nullopt;
  };
  QJsonParseError pe;
  const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
  if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
    return fail(QStringLiteral("The update server sent a reply zreader could not read."));
  }
  const QJsonObject o = doc.object();
  ReleaseInfo r;
  r.tag = o.value(QStringLiteral("tag_name")).toString();
  if (r.tag.isEmpty()) {
    return fail(QStringLiteral("No published zreader release was found on the update server."));
  }
  r.version = SemVer::parse(r.tag);
  if (!r.version.valid) {
    return fail(QStringLiteral("The latest release has a tag zreader doesn't understand (%1).").arg(r.tag));
  }
  r.name = o.value(QStringLiteral("name")).toString();
  r.notes = o.value(QStringLiteral("body")).toString();
  r.htmlUrl = o.value(QStringLiteral("html_url")).toString();
  r.publishedAt = QDateTime::fromString(o.value(QStringLiteral("published_at")).toString(), Qt::ISODate);
  r.draft = o.value(QStringLiteral("draft")).toBool();
  r.prerelease = o.value(QStringLiteral("prerelease")).toBool();
  for (const QJsonValue& v : o.value(QStringLiteral("assets")).toArray()) {
    const QJsonObject a = v.toObject();
    ReleaseAsset asset;
    asset.name = a.value(QStringLiteral("name")).toString();
    asset.url = a.value(QStringLiteral("browser_download_url")).toString();
    // toInteger: 0 for anything that isn't a whole number in qint64 range (a double cast would be undefined behaviour).
    const qint64 size = a.value(QStringLiteral("size")).toInteger(0);
    asset.size = size < 0 ? 0 : size;
    if (asset.isValid()) {
      r.assets << asset;
    }
  }
  return r;
}

std::optional<ReleaseAsset> ReleaseInfo::debAsset() const {
  QStringList names{QStringLiteral("zreader_%1_amd64.deb").arg(version.toString())};
  if (!version.prerelease.isEmpty()) {
    QString deb = version.toString();
    deb.replace(QLatin1Char('-'), QLatin1Char('~'));
    names << QStringLiteral("zreader_%1_amd64.deb").arg(deb);
  }
  for (const ReleaseAsset& a : assets) {
    if (names.contains(a.name)) {
      return a;
    }
  }
  return std::nullopt;
}

std::optional<ReleaseAsset> ReleaseInfo::dmgAsset() const {
  const QString dmg = QStringLiteral("zreader-%1-macos-arm64.dmg").arg(version.toString());
  for (const ReleaseAsset& a : assets) {
    if (a.name == dmg) {
      return a;
    }
  }
  return std::nullopt;
}

std::optional<ReleaseAsset> ReleaseInfo::packageAsset(UpdatePlatform platform) const {
  return platform == UpdatePlatform::MacOS ? dmgAsset() : debAsset();
}

QString ReleaseInfo::expectedPackageName(UpdatePlatform platform) const {
  return platform == UpdatePlatform::MacOS ? QStringLiteral("zreader-%1-macos-arm64.dmg").arg(versionString())
                                           : QStringLiteral("zreader_%1_amd64.deb").arg(versionString());
}

std::optional<ReleaseAsset> ReleaseInfo::checksumAsset() const {
  for (const ReleaseAsset& a : assets) {
    if (a.name == QLatin1String("SHA256SUMS")) {
      return a;
    }
  }
  return std::nullopt;
}

std::optional<ReleaseAsset> ReleaseInfo::signatureAsset() const {
  for (const ReleaseAsset& a : assets) {
    if (a.name == QLatin1String("SHA256SUMS.minisig")) {
      return a;
    }
  }
  return std::nullopt;
}

// ---- the update server ----

QString defaultUpdateServer() {
  return QStringLiteral("https://github.com");
}

QString updateRepository() {
  return QStringLiteral("sbj-ee/zreader");
}

bool isGitHubServer(const QString& server) {
  const QString host = QUrl(server).host();
  return host == QLatin1String("github.com") || host == QLatin1String("www.github.com");
}

QString normalizeServerUrl(const QString& text) {
  QString s = text.trimmed();
  if (s.isEmpty()) {
    return {};
  }
  if (!s.contains(QLatin1String("://"))) {
    s.prepend(QLatin1String("http://"));
  }
  const QUrl u(s, QUrl::StrictMode);
  if (!u.isValid() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https")) ||
      u.host().isEmpty() || !u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment()) {
    return {};
  }
  QString out = u.toString(QUrl::StripTrailingSlash);
  while (out.endsWith(QLatin1Char('/'))) {
    out.chop(1);
  }
  return out;
}

QUrl latestReleaseApiUrl(const QString& server) {
  if (isGitHubServer(server)) {
    return QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(updateRepository()));
  }
  return QUrl(server + QStringLiteral("/api/v1/repos/%1/releases/latest").arg(updateRepository()));
}

namespace {
int portOf(const QUrl& u) {
  if (u.port() != -1) {
    return u.port();
  }
  return u.scheme() == QLatin1String("https") ? 443 : (u.scheme() == QLatin1String("http") ? 80 : -1);
}
}  // namespace

bool sameOrigin(const QUrl& a, const QUrl& b) {
  return a.isValid() && b.isValid() && !a.host().isEmpty() && a.scheme() == b.scheme() &&
         a.host().compare(b.host(), Qt::CaseInsensitive) == 0 && portOf(a) == portOf(b);
}

bool tokenMayBeSentTo(const QUrl& url) {
  if (!url.isValid() || url.host().isEmpty()) {
    return false;
  }
  if (url.scheme() == QLatin1String("https")) {
    return true;
  }
  if (url.scheme() != QLatin1String("http")) {
    return false;
  }
  const QString host = url.host().toLower();
  QHostAddress addr;
  if (addr.setAddress(host)) {
    if (addr.protocol() == QHostAddress::IPv4Protocol) {
      return isPrivateIPv4(addr);
    }
    return addr.isLoopback() || host.startsWith(QLatin1String("fe80:")) || host.startsWith(QLatin1String("fc")) ||
           host.startsWith(QLatin1String("fd"));
  }
  return !host.contains(QLatin1Char('.')) || host.endsWith(QLatin1String(".local")) ||
         host.endsWith(QLatin1String(".lan")) || host.endsWith(QLatin1String(".home.arpa"));
}

bool isTrustedAssetUrl(const ReleaseAsset& asset, const QString& tag, const QString& server) {
  const QUrl u(asset.url, QUrl::StrictMode);
  if (!u.isValid() || !u.userInfo().isEmpty()) {
    return false;
  }
  if (!isGitHubServer(server)) {
    return sameOrigin(u, QUrl(server));
  }
  return sameOrigin(u, QUrl(defaultUpdateServer())) && !u.hasQuery() && !u.hasFragment() &&
         u.path(QUrl::FullyDecoded) ==
             QStringLiteral("/%1/releases/download/").arg(updateRepository()) + tag + QLatin1Char('/') + asset.name;
}

bool isTrustedAssetRedirect(const QUrl& to, const QString& server) {
  if (!to.isValid() || !to.userInfo().isEmpty()) {
    return false;
  }
  if (!isGitHubServer(server)) {
    return sameOrigin(to, QUrl(server));
  }
  return to.scheme() == QLatin1String("https") && portOf(to) == 443 &&
         (to.host() == QLatin1String("release-assets.githubusercontent.com") ||
          to.host() == QLatin1String("objects.githubusercontent.com"));
}

bool isTrustedReleasePageUrl(const QString& url, const QString& server) {
  const QUrl u(url, QUrl::StrictMode);
  return u.isValid() && u.userInfo().isEmpty() && sameOrigin(u, QUrl(server)) &&
         u.path().startsWith(QStringLiteral("/%1/releases/").arg(updateRepository()));
}

// ---- checksums ----

QString checksumFor(const QByteArray& sha256sums, const QString& fileName) {
  static const QRegularExpression line(QStringLiteral("^([0-9a-fA-F]{64}) [ *](.+)$"));
  for (const QByteArray& raw : sha256sums.split('\n')) {
    const QString l = QString::fromUtf8(raw).trimmed();
    const auto m = line.match(l);
    if (!m.hasMatch()) {
      continue;
    }
    QString name = m.captured(2).trimmed();
    if (name.startsWith(QLatin1String("./"))) {
      name.remove(0, 2);
    }
    if (name == fileName) {
      return m.captured(1).toLower();
    }
  }
  return {};
}

QString sha256OfFile(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return {};
  }
  QCryptographicHash h(QCryptographicHash::Sha256);
  if (!h.addData(&f)) {
    return {};
  }
  return QString::fromLatin1(h.result().toHex());
}

ChecksumResult verifyChecksum(const QString& filePath, const QByteArray& sha256sums, const QString& fileName) {
  ChecksumResult r;
  r.expected = checksumFor(sha256sums, fileName);
  if (r.expected.isEmpty()) {
    r.status = sha256sums.trimmed().isEmpty() ? ChecksumResult::Status::BadFile : ChecksumResult::Status::NotListed;
    return r;
  }
  r.actual = sha256OfFile(filePath);
  if (r.actual.isEmpty()) {
    r.status = ChecksumResult::Status::Unreadable;
    return r;
  }
  r.status = r.actual == r.expected ? ChecksumResult::Status::Ok : ChecksumResult::Status::Mismatch;
  return r;
}

QString ChecksumResult::message() const {
  switch (status) {
    case Status::Ok:
      return QStringLiteral("SHA256 verified (%1).").arg(actual);
    case Status::Mismatch:
      return QStringLiteral(
                 "The downloaded package does not match its published SHA256 checksum, so it was not installed.\n"
                 "Expected: %1\nGot:      %2")
          .arg(expected, actual);
    case Status::NotListed:
      return QStringLiteral("SHA256SUMS does not list the package, so it can't be verified and was not installed.");
    case Status::BadFile:
      return QStringLiteral("The release's SHA256SUMS file is empty or unreadable, so the package was not installed.");
    case Status::Unreadable:
      break;
  }
  return QStringLiteral("The downloaded package could not be read, so it was not installed.");
}

// ---- installability ----

Installability installability(const ReleaseInfo& release, UpdatePlatform platform) {
  Installability r;
  if (!release.packageAsset(platform)) {
    r.reason = QStringLiteral("This release has no %1 package, so it can't be installed from here. Download it from "
                              "the release page.")
                   .arg(release.expectedPackageName(platform));
  } else if (!release.checksumAsset()) {
    r.reason = QStringLiteral("This release has no SHA256SUMS file, so the package can't be verified and won't be "
                              "installed from here.");
  } else if (!release.signatureAsset()) {
    r.reason = QStringLiteral("Unsigned release: %1 has no SHA256SUMS.minisig, so zreader won't install it. Download "
                              "it from the release page and check it yourself.")
                   .arg(release.tag);
  } else if (updateSigningPublicKey().isEmpty()) {
    r.reason = QStringLiteral("This build of zreader has no update-signing key (see docs/RELEASING.md), so it can't "
                              "verify the signature and won't install updates. Download %1 from the release page.")
                   .arg(release.tag);
  } else {
    r.ok = true;
  }
  return r;
}

// ---- settings ----

namespace {
const QString kGroup = QStringLiteral("updates/");
}

UpdateSettings UpdateSettings::load(QSettings& s) {
  UpdateSettings u;
  u.checkAtStartup = s.value(kGroup + QStringLiteral("checkAtStartup"), true).toBool();
  u.serverUrl = s.value(kGroup + QStringLiteral("serverUrl")).toString();
  u.token = s.value(kGroup + QStringLiteral("token")).toString().trimmed();
  u.lastCheck = QDateTime::fromString(s.value(kGroup + QStringLiteral("lastCheck")).toString(), Qt::ISODate);
  u.skippedVersion = s.value(kGroup + QStringLiteral("skippedVersion")).toString();
  u.availableTag = s.value(kGroup + QStringLiteral("availableTag")).toString();
  u.announcedTag = s.value(kGroup + QStringLiteral("announcedTag")).toString();
  u.installError = s.value(kGroup + QStringLiteral("installError")).toString();
  return u;
}

void UpdateSettings::save(QSettings& s) const {
  s.setValue(kGroup + QStringLiteral("checkAtStartup"), checkAtStartup);
  s.setValue(kGroup + QStringLiteral("serverUrl"), serverUrl);
  s.setValue(kGroup + QStringLiteral("token"), token);
  s.setValue(kGroup + QStringLiteral("lastCheck"), lastCheck.isValid() ? lastCheck.toUTC().toString(Qt::ISODate) : QString());
  s.setValue(kGroup + QStringLiteral("skippedVersion"), skippedVersion);
  s.setValue(kGroup + QStringLiteral("availableTag"), availableTag);
  s.setValue(kGroup + QStringLiteral("announcedTag"), announcedTag);
  s.setValue(kGroup + QStringLiteral("installError"), installError);
  s.sync();
  if (!token.isEmpty() && QFileInfo::exists(s.fileName())) {
    QFile::setPermissions(s.fileName(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  }
}

QString UpdateSettings::effectiveServer() const {
  const QString n = normalizeServerUrl(serverUrl);
  return n.isEmpty() || isGitHubServer(n) ? defaultUpdateServer() : n;
}

bool UpdatePolicy::shouldCheckAtStartup(const UpdateSettings& settings, const QDateTime& now) {
  if (!settings.checkAtStartup) {
    return false;
  }
  if (!settings.lastCheck.isValid()) {
    return true;
  }
  const qint64 age = settings.lastCheck.secsTo(now);
  // A clock set back (negative age) also allows a check rather than blocking it.
  return age < 0 || age >= kMinSecondsBetweenChecks;
}

bool UpdatePolicy::shouldOffer(const ReleaseInfo& release, const QString& currentVersion,
                               const UpdateSettings& settings, bool manual) {
  if (release.draft || !isNewerVersion(release.tag, currentVersion)) {
    return false;
  }
  if (manual || settings.skippedVersion.isEmpty()) {
    return true;
  }
  // Skipped: quiet for that version (and anything older), offered again for newer ones.
  const SemVer skipped = SemVer::parse(settings.skippedVersion);
  return skipped.valid ? SemVer::compare(release.version, skipped) > 0 : release.tag != settings.skippedVersion;
}

}  // namespace zreader
