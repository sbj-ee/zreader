#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

class QSettings;

namespace zreader {

// The in-app updater, no networking and no widgets here: version comparison, the release JSON (GitHub's; Gitea's has the same fields), the update
// server setting, SHA256SUMS verification, what makes a release installable, and the "when to check / whom to tell"
// rules. Everything is unit-tested with fixtures. The design follows zterminal's updater. Releases come
// from github.com/sbj-ee/zreader; a self-hosted Gitea mirror can be set instead.

// Semantic version (https://semver.org): MAJOR.MINOR.PATCH[-PRERELEASE][+BUILD], a leading 'v' allowed (git tags).
// Missing parts count as 0 ("1.2" = 1.2.0).
struct SemVer {
  int major = 0;
  int minor = 0;
  int patch = 0;
  QStringList prerelease;  // "rc.1" -> {"rc", "1"}; empty = a release
  bool valid = false;

  static SemVer parse(const QString& text);
  QString toString() const;
  // <0, 0, >0. Build metadata is ignored; 1.0.0-rc.1 < 1.0.0; numeric prerelease parts compare numerically and sort
  // before alphanumeric ones.
  static int compare(const SemVer& a, const SemVer& b);
};

// True when `candidate` is a newer valid version than `current`.
bool isNewerVersion(const QString& candidate, const QString& current);

struct ReleaseAsset {
  QString name;
  QString url;  // browser_download_url
  qint64 size = 0;
  bool isValid() const { return !name.isEmpty() && !url.isEmpty(); }
};

enum class UpdatePlatform { Linux, MacOS };
UpdatePlatform currentUpdatePlatform();

// The "latest release" API reply (latestReleaseApiUrl), the parts we use.
struct ReleaseInfo {
  QString tag;      // "v0.2.0"
  SemVer version;   // parsed tag
  QString name;     // release title
  QString notes;    // body (Markdown)
  QString htmlUrl;  // release page
  QDateTime publishedAt;
  bool draft = false;
  bool prerelease = false;
  QList<ReleaseAsset> assets;

  // nullopt (with *error) for JSON that isn't a usable release.
  static std::optional<ReleaseInfo> fromJson(const QByteArray& json, QString* error = nullptr);
  // zreader_<version>_amd64.deb (also the Debian spelling of a prerelease, 1.0.0~rc1); nullopt when missing.
  std::optional<ReleaseAsset> debAsset() const;
  // zreader-<version>-macos-arm64.dmg (Apple Silicon disk image).
  std::optional<ReleaseAsset> dmgAsset() const;
  std::optional<ReleaseAsset> packageAsset(UpdatePlatform platform = currentUpdatePlatform()) const;
  std::optional<ReleaseAsset> checksumAsset() const;   // "SHA256SUMS"
  std::optional<ReleaseAsset> signatureAsset() const;  // "SHA256SUMS.minisig"
  QString expectedPackageName(UpdatePlatform platform = currentUpdatePlatform()) const;
  QString versionString() const { return version.toString(); }
};

// ---- the update server ----

// https://github.com. A mirror can be set in Preferences > Updates.
QString defaultUpdateServer();
// "sbj-ee/zreader": the repository whose releases are checked (a mirror must use the same path).
QString updateRepository();
// `server` is github.com itself: another API address, downloads that redirect to GitHub's asset hosts, never a token.
bool isGitHubServer(const QString& server);
// Trims, adds http:// when no scheme is given, drops a trailing '/', and accepts only http(s) URLs with a host, no
// user info, query or fragment. Empty when the text is not usable.
QString normalizeServerUrl(const QString& text);
// GitHub: https://api.github.com/repos/sbj-ee/zreader/releases/latest
// Mirror: <server>/api/v1/repos/sbj-ee/zreader/releases/latest (Gitea)
QUrl latestReleaseApiUrl(const QString& server);
// Same scheme, host and port (default ports resolved).
bool sameOrigin(const QUrl& a, const QUrl& b);
// The read-only access token may go to https servers, and over plain http only to a loopback address, a private
// (RFC 1918 / link-local / unique-local) address or a single-label or .local/.lan/.home.arpa host name: never in the
// clear across the internet.
bool tokenMayBeSentTo(const QUrl& url);
// A release file we may download: on the update server; on GitHub exactly /sbj-ee/zreader/releases/download/<tag>/<name>.
bool isTrustedAssetUrl(const ReleaseAsset& asset, const QString& tag, const QString& server);
// Where a download may be redirected: GitHub's release-asset hosts over https; for a mirror, the mirror itself.
bool isTrustedAssetRedirect(const QUrl& to, const QString& server);
// The release page we may open in a browser: on the update server, under /sbj-ee/zreader/releases/ (the URL comes
// from the API response, so nothing else is opened).
bool isTrustedReleasePageUrl(const QString& url, const QString& server);

// ---- checksums ----

// SHA256SUMS ("<64 hex>  <name>" or "<64 hex> *<name>" per line, as written by sha256sum).
struct ChecksumResult {
  enum class Status { Ok, Mismatch, NotListed, BadFile, Unreadable };
  Status status = Status::Unreadable;
  QString expected;  // lower-case hex from SHA256SUMS
  QString actual;    // lower-case hex of the file
  QString message() const;
  bool ok() const { return status == Status::Ok; }
};
// Expected hash for fileName, or empty.
QString checksumFor(const QByteArray& sha256sums, const QString& fileName);
QString sha256OfFile(const QString& path);  // lower-case hex, empty if unreadable
ChecksumResult verifyChecksum(const QString& filePath, const QByteArray& sha256sums, const QString& fileName);

// ---- signing ----

// Updates are installed only when SHA256SUMS carries a valid minisign signature (SHA256SUMS.minisig) made with the
// release key: the base64 public key line, compiled in (core/UpdateSigningKey.cpp). Empty: this build can't verify
// updates and refuses to install them. The key is not secret; the secret key never touches this repository or the app.
QString updateSigningPublicKey();
QString builtInUpdateSigningPublicKey();                          // the key compiled into this build
void setUpdateSigningPublicKeyForTests(const QString& base64);  // tests: use this key (empty: act as a build with no key)
void resetUpdateSigningPublicKeyForTests();                       // tests: back to the built-in key

// Whether a release can be installed from the app, and if not, why (shown in the dialog and the message box).
struct Installability {
  bool ok = false;
  QString reason;
};
Installability installability(const ReleaseInfo& release, UpdatePlatform platform = currentUpdatePlatform());

// ---- persistent settings ----

// Kept in the app's settings file (group "updates"). The access token is stored there in plain text, like every other
// setting: the file is made readable by its owner only when it holds a token.
struct UpdateSettings {
  bool checkAtStartup = true;
  QString serverUrl;      // empty: defaultUpdateServer()
  QString token;          // optional read-only access token for a private mirror (never sent to GitHub)
  QDateTime lastCheck;    // last automatic check (UTC)
  QString skippedVersion; // "Skip This Version": the tag, e.g. "v0.2.0"
  QString availableTag;   // the newest release a check has found (the "Update to ..." button, also after a restart)
  QString announcedTag;   // the release whose dialog was already shown: automatic checks then leave it to the button
  QString installError;   // why the update could not be put in place as zreader quit; shown once at the next start

  static UpdateSettings load(QSettings& settings);
  void save(QSettings& settings) const;
  // serverUrl normalised, or the default when it is empty or unusable.
  QString effectiveServer() const;
};

struct UpdatePolicy {
  static constexpr qint64 kMinSecondsBetweenChecks = 60 * 60;  // at most once an hour
  // Automatic check at startup: enabled in Preferences and the last one is an hour old.
  static bool shouldCheckAtStartup(const UpdateSettings& settings, const QDateTime& now);
  // Whether to show the dialog for `release`: it must be newer than the running version; a skipped tag only stays quiet
  // for automatic checks (anything newer than the skipped one is offered again).
  static bool shouldOffer(const ReleaseInfo& release, const QString& currentVersion, const UpdateSettings& settings,
                          bool manual);
};

}  // namespace zreader
