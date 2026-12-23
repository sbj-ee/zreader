// The in-app updater, core part (no widgets, no display): version comparison, Gitea release JSON fixtures (one is a real
// v0.1.8 record), checksums, the update-server setting and the token rules, what makes a release installable (an
// unsigned release never is), the once-a-day / skip rules, and the check and download against a fake Gitea served from a
// local QTcpServer. Nothing here touches the real network.
#include "Minisign.hpp"
#include "MinisignTestSigner.hpp"
#include "MockGitea.hpp"
#include "Update.hpp"
#include "UpdateChecker.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QNetworkProxy>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;

namespace {

QByteArray fixture(const QString& name, const QString& base = QStringLiteral("http://127.0.0.1:1")) {
  QFile f(QStringLiteral(ZREADER_TEST_DATA_DIR "/update/") + name);
  if (!f.open(QIODevice::ReadOnly)) {
    qFatal("missing fixture %s", qPrintable(name));
  }
  return f.readAll().replace("@BASE@", base.toUtf8());
}

QByteArray sha256Hex(const QByteArray& data) {
  return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

ReleaseInfo release(const QString& fixtureName, const QString& base = QStringLiteral("http://127.0.0.1:1")) {
  QString err;
  const auto r = ReleaseInfo::fromJson(fixture(fixtureName, base), &err);
  if (!r) {
    qFatal("fixture %s: %s", qPrintable(fixtureName), qPrintable(err));
  }
  return *r;
}

}  // namespace

class TstUpdate : public QObject {
  Q_OBJECT
  const QByteArray packageBytes = QByteArray("!<arch>\nfake zreader package\n").repeated(128);
  MinisignTestKey signKey;   // the "release key" for these tests
  MinisignTestKey otherKey;  // someone else's

  // Serve the 0.2.0 release with a correct (or wrong) SHA256SUMS, signed by the release key (or by another key).
  void serveRelease(MockGitea& gh, bool goodSum = true, bool goodSignature = true,
                    const QString& fixtureName = QStringLiteral("release-0.2.0.json")) {
    gh.routes[MockGitea::latestPath()].body = fixture(fixtureName, gh.base());
    const QString deb = QStringLiteral("zreader_0.2.0_amd64.deb");
    const QString dmg = QStringLiteral("zreader-0.2.0-macos-arm64.dmg");
    gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), deb)].body = packageBytes;
    gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), dmg)].body = packageBytes;
    const QByteArray sum = goodSum ? sha256Hex(packageBytes) : sha256Hex("something else");
    const QByteArray sums = sum + "  " + deb.toUtf8() + "\n" + sum + "  " + dmg.toUtf8() + "\n" + QByteArray(64, 'a') +
                            "  other.tar.gz\n";
    gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), QStringLiteral("SHA256SUMS"))].body = sums;
    gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), QStringLiteral("SHA256SUMS.minisig"))].body =
        goodSignature ? signKey.sign(sums) : otherKey.sign(sums);
  }

  struct DownloadResult {
    bool ok = false;
    QString path;
    QString error;
    bool finished = false;
    QStringList progressNames;
    QString signatureKeyId;
  };
  DownloadResult download(UpdateDownloader& d, const ReleaseInfo& rel, const QString& dir, int waitMs = 15000) {
    DownloadResult r;
    connect(&d, &UpdateDownloader::progress, this, [&r](const QString& n, qint64, qint64) {
      if (r.progressNames.isEmpty() || r.progressNames.last() != n) {
        r.progressNames << n;
      }
    });
    connect(&d, &UpdateDownloader::signatureVerified, this, [&r](const QString& keyId, const QString&) { r.signatureKeyId = keyId; });
    QSignalSpy spy(&d, &UpdateDownloader::finished);
    d.start(rel, dir);
    if (spy.isEmpty() && !spy.wait(waitMs)) {
      return r;
    }
    r.finished = true;
    r.ok = spy.first().at(0).toBool();
    r.path = spy.first().at(1).toString();
    r.error = spy.first().at(2).toString();
    d.disconnect(this);
    return r;
  }

 private slots:
  void initTestCase() {
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    setUpdateSigningPublicKeyForTests(signKey.publicKeyBase64());
  }
  void cleanupTestCase() { resetUpdateSigningPublicKeyForTests(); }

  void theBuiltInReleaseKeyIsTheZreaderKey() {
    resetUpdateSigningPublicKeyForTests();
    QCOMPARE(updateSigningPublicKey(), builtInUpdateSigningPublicKey());
    QString error;
    const auto key = MinisignPublicKey::parse(builtInUpdateSigningPublicKey(), &error);
    QVERIFY2(key.has_value(), qPrintable(error));
    QCOMPARE(key->keyIdHex(), QStringLiteral("E6FF6C6C95786F70"));
    setUpdateSigningPublicKeyForTests(QString());
    QVERIFY(updateSigningPublicKey().isEmpty());  // tests can still act as a build with no key
    setUpdateSigningPublicKeyForTests(signKey.publicKeyBase64());
  }

  // ---- versions ----
  void semverCompare_data() {
    QTest::addColumn<QString>("a");
    QTest::addColumn<QString>("b");
    QTest::addColumn<int>("expected");
    QTest::newRow("equal") << "0.2.0" << "0.2.0" << 0;
    QTest::newRow("v prefix") << "v0.2.0" << "0.2.0" << 0;
    QTest::newRow("minor") << "0.2.0" << "0.1.8" << 1;
    QTest::newRow("patch") << "0.1.8" << "0.1.9" << -1;
    QTest::newRow("numeric, not text") << "0.10.0" << "0.9.0" << 1;
    QTest::newRow("short") << "1.2" << "1.2.0" << 0;
    QTest::newRow("prerelease below release") << "0.3.0-rc.1" << "0.3.0" << -1;
    QTest::newRow("rc order") << "0.3.0-rc.2" << "0.3.0-rc.10" << -1;
    QTest::newRow("build ignored") << "0.2.0+abc" << "0.2.0" << 0;
    QTest::newRow("debian tilde") << "0.3.0~rc1" << "0.3.0-rc1" << 0;
  }
  void semverCompare() {
    QFETCH(QString, a);
    QFETCH(QString, b);
    QFETCH(int, expected);
    const SemVer x = SemVer::parse(a);
    const SemVer y = SemVer::parse(b);
    QVERIFY(x.valid && y.valid);
    const int c = SemVer::compare(x, y);
    QCOMPARE(c < 0 ? -1 : (c > 0 ? 1 : 0), expected);
  }
  void semverInvalid() {
    for (const char* bad : {"", "x", "1.2.3.4", "1..2", "1.2.3-", "a.b.c", "1.2.3-rc..1", "99999999999.0.0"}) {
      QVERIFY2(!SemVer::parse(QString::fromLatin1(bad)).valid, bad);
    }
    QVERIFY(!isNewerVersion(QStringLiteral("junk"), QStringLiteral("0.1.0")));
    QVERIFY(isNewerVersion(QStringLiteral("v0.2.0"), QStringLiteral("0.1.8")));
    QVERIFY(!isNewerVersion(QStringLiteral("v0.1.8"), QStringLiteral("0.1.8")));
  }

  // ---- release JSON ----
  void aRealGiteaReleaseParses() {
    const ReleaseInfo r = release(QStringLiteral("release-0.1.8-real.json"));
    QCOMPARE(r.tag, QStringLiteral("v0.1.8"));
    QCOMPARE(r.versionString(), QStringLiteral("0.1.8"));
    QVERIFY(!r.draft && !r.prerelease);
    QVERIFY(r.publishedAt.isValid());
    QCOMPARE(r.assets.size(), 3);
    QVERIFY(r.debAsset().has_value());
    QCOMPARE(r.debAsset()->name, QStringLiteral("zreader_0.1.8_amd64.deb"));
    QVERIFY(r.dmgAsset().has_value());
    QCOMPARE(r.dmgAsset()->name, QStringLiteral("zreader-0.1.8-macos-arm64.dmg"));
    QVERIFY(r.checksumAsset().has_value());
    QVERIFY(!r.signatureAsset().has_value());  // no .minisig on v0.1.8
    QVERIFY(r.debAsset()->url.endsWith(QStringLiteral("/sbj-ee/zreader/releases/download/v0.1.8/zreader_0.1.8_amd64.deb")));
    QVERIFY(r.debAsset()->size > 1000000);
  }
  void releaseFixtures() {
    const ReleaseInfo r = release(QStringLiteral("release-0.2.0.json"), QStringLiteral("http://h:3000"));
    QCOMPARE(r.tag, QStringLiteral("v0.2.0"));
    QVERIFY(r.signatureAsset().has_value());
    QCOMPARE(r.signatureAsset()->url, QStringLiteral("http://h:3000/sbj-ee/zreader/releases/download/v0.2.0/SHA256SUMS.minisig"));
    QVERIFY(r.notes.contains(QStringLiteral("Update from the app")));
    const ReleaseInfo rc = release(QStringLiteral("release-0.3.0-rc.1.json"));
    QVERIFY(rc.prerelease);
    QCOMPARE(rc.versionString(), QStringLiteral("0.3.0-rc.1"));
    QVERIFY(rc.debAsset().has_value());  // the Debian spelling zreader_0.3.0~rc.1_amd64.deb
    QVERIFY(!rc.dmgAsset().has_value());
    QVERIFY(release(QStringLiteral("release-draft.json")).draft);
  }
  void badJsonIsRefused() {
    QString err;
    QVERIFY(!ReleaseInfo::fromJson("not json", &err));
    QVERIFY(!err.isEmpty());
    QVERIFY(!ReleaseInfo::fromJson("[]", &err));
    QVERIFY(!ReleaseInfo::fromJson(R"({"tag_name":""})", &err));
    QVERIFY(!ReleaseInfo::fromJson(R"({"tag_name":"nightly"})", &err));
    QVERIFY(err.contains(QStringLiteral("nightly")));
  }
  void hostileAssetSizes() {
    for (const char* size : {"-5", "1.5", "\"big\"", "99999999999999999999", "9223372036854775807", "1e30"}) {
      const QByteArray json = QByteArray(R"({"tag_name":"v1.0.0","assets":[{"name":"SHA256SUMS","size":)") + size +
                              R"(,"browser_download_url":"http://h/x"}]})";
      const auto r = ReleaseInfo::fromJson(json);
      QVERIFY2(r.has_value(), size);
      QVERIFY(r->assets.first().size >= 0);
    }
  }

  // ---- installability ----
  void unsignedReleaseIsNeverInstallable() {
    const ReleaseInfo r = release(QStringLiteral("release-0.2.0-unsigned.json"));
    const Installability i = installability(r, UpdatePlatform::Linux);
    QVERIFY(!i.ok);
    QVERIFY2(i.reason.startsWith(QStringLiteral("Unsigned release")), qPrintable(i.reason));
    QVERIFY(i.reason.contains(QStringLiteral("SHA256SUMS.minisig")));
  }
  void installabilityReasons() {
    QVERIFY(installability(release(QStringLiteral("release-0.2.0.json")), UpdatePlatform::Linux).ok);
    QVERIFY(installability(release(QStringLiteral("release-0.2.0.json")), UpdatePlatform::MacOS).ok);
    const Installability noPkg = installability(release(QStringLiteral("release-0.2.0-no-package.json")), UpdatePlatform::Linux);
    QVERIFY(!noPkg.ok && noPkg.reason.contains(QStringLiteral("zreader_0.2.0_amd64.deb")));
    const Installability noMac = installability(release(QStringLiteral("release-0.2.0-no-package.json")), UpdatePlatform::MacOS);
    QVERIFY(!noMac.ok && noMac.reason.contains(QStringLiteral("zreader-0.2.0-macos-arm64.dmg")));
    const Installability noSums = installability(release(QStringLiteral("release-0.2.0-no-sums.json")), UpdatePlatform::Linux);
    QVERIFY(!noSums.ok && noSums.reason.contains(QStringLiteral("SHA256SUMS")));
    // The shipping state: no key compiled in (placeholder) -> a signed release still refuses, and says why.
    setUpdateSigningPublicKeyForTests(QString());
    QVERIFY(updateSigningPublicKey().isEmpty());
    const Installability noKey = installability(release(QStringLiteral("release-0.2.0.json")), UpdatePlatform::Linux);
    QVERIFY(!noKey.ok);
    QVERIFY(noKey.reason.contains(QStringLiteral("no update-signing key")));
    setUpdateSigningPublicKeyForTests(signKey.publicKeyBase64());
  }

  // ---- the server setting ----
  void normalizeServer_data() {
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("default") << "http://192.168.1.77:3000" << "http://192.168.1.77:3000";
    QTest::newRow("trailing slash") << "http://192.168.1.77:3000/" << "http://192.168.1.77:3000";
    QTest::newRow("no scheme") << "  git.home.arpa:3000 " << "http://git.home.arpa:3000";
    QTest::newRow("https") << "https://git.example.org" << "https://git.example.org";
    QTest::newRow("sub path kept") << "https://example.org/gitea/" << "https://example.org/gitea";
    QTest::newRow("empty") << "" << "";
    QTest::newRow("ftp") << "ftp://example.org" << "";
    QTest::newRow("user info") << "http://user:pw@example.org" << "";
    QTest::newRow("query") << "http://example.org/?a=b" << "";
    QTest::newRow("fragment") << "http://example.org/#x" << "";
    QTest::newRow("javascript") << "javascript:alert(1)" << "";
    QTest::newRow("spaces") << "http://exa mple.org" << "";
  }
  void normalizeServer() {
    QFETCH(QString, in);
    QFETCH(QString, out);
    QCOMPARE(normalizeServerUrl(in), out);
  }
  void apiUrlAndOrigins() {
    QCOMPARE(latestReleaseApiUrl(QStringLiteral("http://192.168.1.77:3000")).toString(),
             QStringLiteral("http://192.168.1.77:3000/api/v1/repos/sbj-ee/zreader/releases/latest"));
    QCOMPARE(latestReleaseApiUrl(QStringLiteral("https://e.org/gitea")).toString(),
             QStringLiteral("https://e.org/gitea/api/v1/repos/sbj-ee/zreader/releases/latest"));
    QVERIFY(sameOrigin(QUrl("http://h:3000/a"), QUrl("http://H:3000/b")));
    QVERIFY(sameOrigin(QUrl("https://h/a"), QUrl("https://h:443/b")));
    QVERIFY(!sameOrigin(QUrl("http://h:3000"), QUrl("http://h:3001")));
    QVERIFY(!sameOrigin(QUrl("http://h"), QUrl("https://h")));
    QVERIFY(!sameOrigin(QUrl("http://h"), QUrl("http://evil")));
    QVERIFY(!sameOrigin(QUrl(), QUrl()));
  }
  void tokenOnlyGoesWhereItIsSafe_data() {
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("allowed");
    QTest::newRow("https anywhere") << "https://example.org" << true;
    QTest::newRow("lan") << "http://192.168.1.77:3000" << true;
    QTest::newRow("10/8") << "http://10.1.2.3" << true;
    QTest::newRow("172.16/12") << "http://172.20.0.5" << true;
    QTest::newRow("loopback") << "http://127.0.0.1:9" << true;
    QTest::newRow("link local") << "http://169.254.1.1" << true;
    QTest::newRow("single label") << "http://gitea:3000" << true;
    QTest::newRow(".local") << "http://box.local" << true;
    QTest::newRow(".home.arpa") << "http://git.home.arpa" << true;
    QTest::newRow("ipv6 loopback") << "http://[::1]:3000" << true;
    QTest::newRow("public ip") << "http://8.8.8.8" << false;
    QTest::newRow("172.32 is public") << "http://172.32.0.1" << false;
    QTest::newRow("public name") << "http://example.org" << false;
    QTest::newRow("ftp") << "ftp://192.168.1.1" << false;
  }
  void tokenOnlyGoesWhereItIsSafe() {
    QFETCH(QString, url);
    QFETCH(bool, allowed);
    QCOMPARE(tokenMayBeSentTo(QUrl(url)), allowed);
  }
  void updatesComeFromGitHub() {
    QCOMPARE(updateRepository(), QStringLiteral("sbj-ee/zreader"));
    QCOMPARE(defaultUpdateServer(), QStringLiteral("https://github.com"));
    QCOMPARE(latestReleaseApiUrl(defaultUpdateServer()).toString(),
             QStringLiteral("https://api.github.com/repos/sbj-ee/zreader/releases/latest"));
    QVERIFY(isGitHubServer(defaultUpdateServer()));
    QVERIFY(!isGitHubServer(QStringLiteral("https://github.com.evil.example")));
    QVERIFY(!isGitHubServer(QStringLiteral("https://git.example.org")));
    UpdateSettings u;
    QCOMPARE(u.effectiveServer(), defaultUpdateServer());
    u.serverUrl = QStringLiteral("http://github.com");  // never plain http to GitHub
    QCOMPARE(u.effectiveServer(), defaultUpdateServer());
  }
  void aTokenNeverGoesToGitHub() {
    // A token left over from a private mirror must not reach GitHub.
    const QString gh = defaultUpdateServer();
    for (const QUrl& url : {latestReleaseApiUrl(gh), QUrl(gh + "/sbj-ee/zreader/releases/download/v1.0.0/SHA256SUMS")}) {
      QVERIFY(UpdateChecker::makeRequest(url, gh, QStringLiteral("tok"), 1000, "x").rawHeader("Authorization").isEmpty());
    }
  }
  void gitHubAssetsAndRedirectsAreChecked() {
    const QString gh = defaultUpdateServer();
    const QString tag = QStringLiteral("v1.0.0");
    auto trusted = [&](const QString& url) {
      return isTrustedAssetUrl(ReleaseAsset{QStringLiteral("SHA256SUMS"), url, 1}, tag, gh);
    };
    const QString ok = QStringLiteral("https://github.com/sbj-ee/zreader/releases/download/v1.0.0/SHA256SUMS");
    QVERIFY(trusted(ok));
    QVERIFY(!trusted(QStringLiteral("http://github.com/sbj-ee/zreader/releases/download/v1.0.0/SHA256SUMS")));
    QVERIFY(!trusted(QStringLiteral("https://github.com/evil/zreader/releases/download/v1.0.0/SHA256SUMS")));
    QVERIFY(!trusted(QStringLiteral("https://github.com/sbj-ee/zreader/releases/download/v0.9.0/SHA256SUMS")));
    QVERIFY(!trusted(QStringLiteral("https://github.com.evil.example/sbj-ee/zreader/releases/download/v1.0.0/SHA256SUMS")));
    QVERIFY(!trusted(ok + "?x=1"));
    QVERIFY(isTrustedAssetRedirect(QUrl("https://release-assets.githubusercontent.com/a?sig=b"), gh));
    QVERIFY(isTrustedAssetRedirect(QUrl("https://objects.githubusercontent.com/a"), gh));
    QVERIFY(!isTrustedAssetRedirect(QUrl("http://release-assets.githubusercontent.com/a"), gh));
    QVERIFY(!isTrustedAssetRedirect(QUrl("https://raw.githubusercontent.com/a"), gh));
    QVERIFY(!isTrustedAssetRedirect(QUrl("https://evil.example/a"), gh));
    // A mirror redirects only within itself.
    QVERIFY(isTrustedAssetRedirect(QUrl("http://h:3000/x"), QStringLiteral("http://h:3000")));
    QVERIFY(!isTrustedAssetRedirect(QUrl("https://release-assets.githubusercontent.com/a"), QStringLiteral("http://h:3000")));
  }
  void downloadRedirects() {
    const QString tag = QStringLiteral("v0.2.0");
    const ReleaseInfo named = release(QStringLiteral("release-0.2.0.json"), QStringLiteral("http://h"));
    const QString pkg = MockGitea::downloadPath(tag, named.expectedPackageName());
    for (const bool sameHost : {true, false}) {
      MockGitea gh;
      MockGitea other;
      serveRelease(gh);
      (sameHost ? gh : other).routes[QStringLiteral("/blob")].body = packageBytes;
      MockGitea::Route r;
      r.status = 302;
      r.headers = {{"Location", ((sameHost ? gh : other).base() + "/blob").toUtf8()}};
      gh.routes[pkg] = r;
      QTemporaryDir dir;
      UpdateDownloader d;
      d.setServer(gh.base(), QString());
      const DownloadResult res = download(d, release(QStringLiteral("release-0.2.0.json"), gh.base()), dir.path());
      QVERIFY(res.finished);
      QVERIFY2(res.ok == sameHost, qPrintable(res.error));
      if (!sameHost) {
        QVERIFY2(res.error.contains(QStringLiteral("redirected")), qPrintable(res.error));
        QVERIFY(other.requests.isEmpty());
        QVERIFY(!QFileInfo::exists(dir.filePath(named.expectedPackageName())));
      }
    }
  }
  void releasePageUrlIsChecked() {
    const QString s = QStringLiteral("http://192.168.1.77:3000");
    QVERIFY(isTrustedReleasePageUrl(s + "/sbj-ee/zreader/releases/tag/v0.2.0", s));
    QVERIFY(!isTrustedReleasePageUrl("http://evil.example/sbj-ee/zreader/releases/tag/v0.2.0", s));
    QVERIFY(!isTrustedReleasePageUrl(s + "/sbj-ee/other/releases/tag/v1", s));
    QVERIFY(!isTrustedReleasePageUrl(s + "/someone/zreader/releases/tag/v0.3.1", s));
    QVERIFY(!isTrustedReleasePageUrl("file:///etc/passwd", s));
    QVERIFY(!isTrustedReleasePageUrl("http://u:p@192.168.1.77:3000/sbj-ee/zreader/releases/x", s));
    QVERIFY(!isTrustedReleasePageUrl(QString(), s));
  }

  // ---- checksums ----
  void checksum() {
    const QByteArray sums =
        "1826a3d13b541b7dabf17150927b0ba3f0e39f4a024ef49a481ac00e8fccd067  zreader-0.1.8-macos-arm64.dmg\n"
        "25D4CFC279A1CA4357DD6A431FD96804D5BE021EB19E8F29BE5D7894B24511E7 *./zreader_0.1.8_amd64.deb\r\n"
        "garbage line\n";
    QCOMPARE(checksumFor(sums, QStringLiteral("zreader-0.1.8-macos-arm64.dmg")),
             QStringLiteral("1826a3d13b541b7dabf17150927b0ba3f0e39f4a024ef49a481ac00e8fccd067"));
    QCOMPARE(checksumFor(sums, QStringLiteral("zreader_0.1.8_amd64.deb")),
             QStringLiteral("25d4cfc279a1ca4357dd6a431fd96804d5be021eb19e8f29be5d7894b24511e7"));
    QVERIFY(checksumFor(sums, QStringLiteral("nope")).isEmpty());
    QTemporaryDir dir;
    QFile f(dir.filePath(QStringLiteral("pkg")));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("hello");
    f.close();
    const QByteArray good = sha256Hex("hello") + "  pkg\n";
    QVERIFY(verifyChecksum(f.fileName(), good, QStringLiteral("pkg")).ok());
    QCOMPARE(verifyChecksum(f.fileName(), sha256Hex("other") + "  pkg\n", QStringLiteral("pkg")).status,
             ChecksumResult::Status::Mismatch);
    QCOMPARE(verifyChecksum(f.fileName(), good, QStringLiteral("absent")).status, ChecksumResult::Status::NotListed);
    QCOMPARE(verifyChecksum(f.fileName(), "  \n", QStringLiteral("pkg")).status, ChecksumResult::Status::BadFile);
    QCOMPARE(verifyChecksum(dir.filePath(QStringLiteral("missing")), good, QStringLiteral("pkg")).status,
             ChecksumResult::Status::Unreadable);
  }

  // ---- settings and rules ----
  void settingsRoundTrip() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("settings.ini"));
    {
      QSettings s(path, QSettings::IniFormat);
      const UpdateSettings fresh = UpdateSettings::load(s);
      QVERIFY(fresh.checkAtStartup);  // on by default
      QVERIFY(fresh.token.isEmpty() && fresh.serverUrl.isEmpty() && !fresh.lastCheck.isValid());
      QCOMPARE(fresh.effectiveServer(), defaultUpdateServer());
      UpdateSettings u;
      u.checkAtStartup = false;
      u.serverUrl = QStringLiteral("http://gitea:3000/");
      u.token = QStringLiteral("  abc123  ");
      u.lastCheck = QDateTime::fromString(QStringLiteral("2026-10-18T12:00:00Z"), Qt::ISODate);
      u.skippedVersion = QStringLiteral("v0.2.0");
      u.save(s);
    }
    QSettings s2(path, QSettings::IniFormat);
    const UpdateSettings u = UpdateSettings::load(s2);
    QVERIFY(!u.checkAtStartup);
    QCOMPARE(u.token, QStringLiteral("abc123"));
    QCOMPARE(u.effectiveServer(), QStringLiteral("http://gitea:3000"));
    QCOMPARE(u.lastCheck, QDateTime::fromString(QStringLiteral("2026-10-18T12:00:00Z"), Qt::ISODate));
    QCOMPARE(u.skippedVersion, QStringLiteral("v0.2.0"));
    // A file with a token is readable by its owner only.
    QCOMPARE(QFileInfo(path).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup |
                                              QFileDevice::WriteOther),
             QFileDevice::Permissions());
    UpdateSettings bad;
    bad.serverUrl = QStringLiteral("ftp://nonsense");
    QCOMPARE(bad.effectiveServer(), defaultUpdateServer());  // unusable text falls back to the default
  }
  void dailyLimit() {
    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-10-18T12:00:00Z"), Qt::ISODate);
    UpdateSettings s;
    QVERIFY(UpdatePolicy::shouldCheckAtStartup(s, now));  // never checked
    s.lastCheck = now.addSecs(-3600);
    QVERIFY(!UpdatePolicy::shouldCheckAtStartup(s, now));
    s.lastCheck = now.addSecs(-24 * 3600);
    QVERIFY(UpdatePolicy::shouldCheckAtStartup(s, now));
    s.lastCheck = now.addSecs(3600);  // clock set back
    QVERIFY(UpdatePolicy::shouldCheckAtStartup(s, now));
    s.lastCheck = now.addSecs(-7 * 24 * 3600);
    s.checkAtStartup = false;
    QVERIFY(!UpdatePolicy::shouldCheckAtStartup(s, now));
  }
  void skipLogic() {
    const ReleaseInfo r = release(QStringLiteral("release-0.2.0.json"));
    UpdateSettings s;
    QVERIFY(UpdatePolicy::shouldOffer(r, QStringLiteral("0.1.8"), s, false));
    QVERIFY(!UpdatePolicy::shouldOffer(r, QStringLiteral("0.2.0"), s, true));  // not newer
    QVERIFY(!UpdatePolicy::shouldOffer(r, QStringLiteral("0.3.0"), s, true));
    s.skippedVersion = QStringLiteral("v0.2.0");
    QVERIFY(!UpdatePolicy::shouldOffer(r, QStringLiteral("0.1.8"), s, false));  // skipped: quiet
    QVERIFY(UpdatePolicy::shouldOffer(r, QStringLiteral("0.1.8"), s, true));    // but a manual check offers it
    s.skippedVersion = QStringLiteral("v0.1.9");
    QVERIFY(UpdatePolicy::shouldOffer(r, QStringLiteral("0.1.8"), s, false));  // newer than the skipped one
    QVERIFY(!UpdatePolicy::shouldOffer(release(QStringLiteral("release-draft.json")), QStringLiteral("0.1.8"), UpdateSettings(), true));
  }

  // ---- the check ----
  UpdateChecker::Result runCheck(const QString& server, const QString& token, int timeoutMs = 5000) {
    UpdateChecker c;
    c.setServer(server, token);
    c.setTimeoutMs(timeoutMs);
    qRegisterMetaType<zreader::UpdateChecker::Result>();
    QSignalSpy spy(&c, &UpdateChecker::finished);
    c.check();
    if (!spy.wait(15000)) {
      QTest::qFail("check never finished", __FILE__, __LINE__);
      return {};
    }
    return spy.first().first().value<UpdateChecker::Result>();
  }

  void checkFindsTheRelease() {
    MockGitea gh;
    serveRelease(gh);
    const auto r = runCheck(gh.base(), QString());
    QCOMPARE(r.outcome, UpdateChecker::Outcome::Release);
    QCOMPARE(r.release.tag, QStringLiteral("v0.2.0"));
    QCOMPARE(gh.requests, QStringList{MockGitea::latestPath()});
    QVERIFY(gh.lastUserAgent.startsWith("zreader/"));
    QVERIFY(gh.authorizations.first().isEmpty());  // no token configured: none sent
  }
  void aPrivateRepositoryAnswers404WithoutAToken() {
    MockGitea gh;
    serveRelease(gh);
    gh.requireToken = QStringLiteral("s3cret-read-token");
    const auto none = runCheck(gh.base(), QString());
    QCOMPARE(none.outcome, UpdateChecker::Outcome::NoRelease);
    QVERIFY(none.needsToken);
    QVERIFY2(none.error.contains(QStringLiteral("read-only access token")), qPrintable(none.error));
    QVERIFY(none.error.contains(QStringLiteral("Preferences > Updates")));
    const auto wrong = runCheck(gh.base(), QStringLiteral("not-the-token"));
    QCOMPARE(wrong.outcome, UpdateChecker::Outcome::NoRelease);
    QVERIFY(!wrong.needsToken);
    QVERIFY(wrong.error.contains(QStringLiteral("access token")));
    const auto ok = runCheck(gh.base(), QStringLiteral("s3cret-read-token"));
    QCOMPARE(ok.outcome, UpdateChecker::Outcome::Release);
    QCOMPARE(gh.authorizations.last(), QByteArray("token s3cret-read-token"));
  }
  void otherHttpAndNetworkFailures() {
    {
      MockGitea gh;
      gh.routes[MockGitea::latestPath()].status = 500;
      const auto r = runCheck(gh.base(), QString());
      QCOMPARE(r.outcome, UpdateChecker::Outcome::Error);
      QVERIFY(r.error.contains(QStringLiteral("HTTP 500")));
    }
    {
      MockGitea gh;
      gh.routes[MockGitea::latestPath()].body = "<html>not json</html>";
      const auto r = runCheck(gh.base(), QString());
      QCOMPARE(r.outcome, UpdateChecker::Outcome::Error);
      QVERIFY(r.error.contains(QStringLiteral("could not read")));
    }
    {
      MockGitea gh;
      gh.routes[MockGitea::latestPath()].hang = true;
      const auto r = runCheck(gh.base(), QString(), 300);
      QCOMPARE(r.outcome, UpdateChecker::Outcome::Error);
      QVERIFY2(r.error.contains(QStringLiteral("timed out")), qPrintable(r.error));
    }
    {
      // Nothing listens there: the server "is off" or this computer is off the LAN.
      QString closed;
      {
        MockGitea gh;
        closed = gh.base();
      }
      const auto r = runCheck(closed, QString());
      QCOMPARE(r.outcome, UpdateChecker::Outcome::Error);
      QVERIFY2(r.error.contains(QStringLiteral("Couldn't reach the update server")), qPrintable(r.error));
    }
  }
  void theTokenOnlyGoesToTheServerItIsFor() {
    const QString server = QStringLiteral("http://192.168.1.77:3000");
    auto has = [&](const QString& url, const QString& srv) {
      return !UpdateChecker::makeRequest(QUrl(url), srv, QStringLiteral("tok"), 1000, "x").rawHeader("Authorization").isEmpty();
    };
    QVERIFY(has(server + "/a", server));
    QVERIFY(!has("http://192.168.1.78:3000/a", server));       // another host
    QVERIFY(!has("http://192.168.1.77:3001/a", server));       // another port
    QVERIFY(!has("https://192.168.1.77:3000/a", server));      // another scheme
    QVERIFY(!has("http://example.org/a", "http://example.org"));  // plain http to the open internet
    QVERIFY(has("https://example.org/a", "https://example.org"));
    QVERIFY(UpdateChecker::makeRequest(QUrl(server), server, QString(), 1000, "x").rawHeader("Authorization").isEmpty());
  }

  // ---- the download ----
  void downloadVerifiesAndDelivers() {
    MockGitea gh;
    serveRelease(gh);
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY2(r.finished && r.ok, qPrintable(r.error));
    QCOMPARE(QFileInfo(r.path).fileName(), rel.expectedPackageName());
    QCOMPARE(sha256OfFile(r.path), QString::fromLatin1(sha256Hex(packageBytes)));
    QCOMPARE(d.verifiedSha256(), QString::fromLatin1(sha256Hex(packageBytes)));
    QCOMPARE(r.signatureKeyId.size(), 16);
    // order: sums, signature, then the package (and only after the signature checked out)
    const QString tag = QStringLiteral("v0.2.0");
    QCOMPARE(gh.requests, (QStringList{MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS")),
                                       MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS.minisig")),
                                       MockGitea::downloadPath(tag, rel.expectedPackageName())}));
    QCOMPARE(r.progressNames.last(), rel.expectedPackageName());
  }
  void downloadSendsTheTokenAndNeedsIt() {
    MockGitea gh;
    serveRelease(gh);
    gh.requireToken = QStringLiteral("rd-token");
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    {
      UpdateDownloader d;
      d.setServer(gh.base(), QString());
      const DownloadResult r = download(d, rel, dir.path());
      QVERIFY(r.finished && !r.ok);
      QVERIFY(r.error.contains(QStringLiteral("SHA256SUMS")));
    }
    UpdateDownloader d;
    d.setServer(gh.base(), QStringLiteral("rd-token"));
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY2(r.finished && r.ok, qPrintable(r.error));
    for (const QByteArray& a : gh.authorizations.mid(1)) {
      QCOMPARE(a, QByteArray("token rd-token"));
    }
  }
  void aWrongChecksumIsRefusedAndDeleted() {
    MockGitea gh;
    serveRelease(gh, /*goodSum=*/false);
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.contains(QStringLiteral("does not match its published SHA256")), qPrintable(r.error));
    QVERIFY(!QFileInfo::exists(dir.filePath(rel.expectedPackageName())));
  }
  void aSignatureByAnotherKeyIsRefusedBeforeThePackageIsFetched() {
    MockGitea gh;
    serveRelease(gh, true, /*goodSignature=*/false);
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.contains(QStringLiteral("signature is not valid")), qPrintable(r.error));
    QVERIFY(r.error.contains(QStringLiteral("different key")));
    QCOMPARE(gh.requests.size(), 2);  // SHA256SUMS and the signature; never the package
    QVERIFY(r.signatureKeyId.isEmpty());
  }
  void tamperedSumsFailTheSignature() {
    MockGitea gh;
    serveRelease(gh);
    const QString tag = QStringLiteral("v0.2.0");
    // Swap in sums that list a malicious package's hash; the signature is the old one.
    gh.routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS"))].body =
        sha256Hex("malware") + "  " + QByteArray("zreader_0.2.0_amd64.deb") + "\n";
    gh.routes[MockGitea::downloadPath(tag, QStringLiteral("zreader_0.2.0_amd64.deb"))].body = "malware";
    gh.routes[MockGitea::downloadPath(tag, QStringLiteral("zreader-0.2.0-macos-arm64.dmg"))].body = "malware";
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.contains(QStringLiteral("does not match the file")), qPrintable(r.error));
    QCOMPARE(gh.requests.size(), 2);
  }
  void anUnsignedReleaseIsRefusedWithoutAnyRequest() {
    MockGitea gh;
    serveRelease(gh, true, true, QStringLiteral("release-0.2.0-unsigned.json"));
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0-unsigned.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.startsWith(QStringLiteral("Unsigned release")), qPrintable(r.error));
    QVERIFY(gh.requests.isEmpty());
    QVERIFY(QDir(dir.path()).isEmpty());
  }
  void aBuildWithoutAKeyRefusesEverything() {
    setUpdateSigningPublicKeyForTests(QString());
    MockGitea gh;
    serveRelease(gh);
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY(r.error.contains(QStringLiteral("no update-signing key")));
    QVERIFY(gh.requests.isEmpty());
    setUpdateSigningPublicKeyForTests(signKey.publicKeyBase64());
  }
  void assetsOnAnotherServerAreRefused() {
    MockGitea gh;
    serveRelease(gh, true, true, QStringLiteral("release-0.2.0-foreign-package.json"));
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0-foreign-package.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QStringLiteral("tok"));
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.contains(QStringLiteral("is not on the update server")), qPrintable(r.error));
    QVERIFY(gh.requests.isEmpty());  // nothing fetched, so the token went nowhere
  }
  void anOversizedPackageIsStopped() {
    MockGitea gh;
    serveRelease(gh);
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    d.setMaxPackageBytesForTests(1000);  // the fake package is a few KB
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY2(r.error.contains(QStringLiteral("larger than expected")), qPrintable(r.error));
    QVERIFY(!QFileInfo::exists(dir.filePath(rel.expectedPackageName())));
  }
  void anOversizedSumsFileIsStopped() {
    MockGitea gh;
    serveRelease(gh);
    gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), QStringLiteral("SHA256SUMS"))].body =
        QByteArray(UpdateDownloader::kMaxSmallAsset + 10, 'x');
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    const DownloadResult r = download(d, rel, dir.path());
    QVERIFY(r.finished && !r.ok);
    QVERIFY(r.error.contains(QStringLiteral("larger than expected")));
  }
  void aMissingAssetAndAStalledServerFailCleanly() {
    {
      MockGitea gh;
      serveRelease(gh);
      gh.routes.erase(MockGitea::downloadPath(QStringLiteral("v0.2.0"), QStringLiteral("SHA256SUMS.minisig")));
      const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
      QTemporaryDir dir;
      UpdateDownloader d;
      d.setServer(gh.base(), QString());
      const DownloadResult r = download(d, rel, dir.path());
      QVERIFY(r.finished && !r.ok);
      QVERIFY(r.error.contains(QStringLiteral("no longer on the release page")));
    }
    {
      MockGitea gh;
      serveRelease(gh);
      gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), QStringLiteral("SHA256SUMS"))].hang = true;
      const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
      QTemporaryDir dir;
      UpdateDownloader d;
      d.setServer(gh.base(), QString());
      d.setStallTimeoutMs(300);
      const DownloadResult r = download(d, rel, dir.path());
      QVERIFY(r.finished && !r.ok);
      QVERIFY2(r.error.contains(QStringLiteral("stalled")), qPrintable(r.error));
    }
  }
  void cancelStopsTheDownload() {
    MockGitea gh;
    serveRelease(gh);
    // Slow down both packages: which one is downloaded depends on the platform running the test.
    for (const QString& name : {QStringLiteral("zreader_0.2.0_amd64.deb"), QStringLiteral("zreader-0.2.0-macos-arm64.dmg")}) {
      auto& pkg = gh.routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), name)];
      pkg.bytesPerTick = 100;  // slow
      pkg.tickMs = 20;
    }
    const ReleaseInfo rel = release(QStringLiteral("release-0.2.0.json"), gh.base());
    QTemporaryDir dir;
    UpdateDownloader d;
    d.setServer(gh.base(), QString());
    QSignalSpy spy(&d, &UpdateDownloader::finished);
    QSignalSpy sig(&d, &UpdateDownloader::signatureVerified);
    d.start(rel, dir.path());
    QVERIFY(sig.wait(10000));  // the package download has started
    QTest::qWait(100);
    d.cancel();
    QVERIFY(!spy.isEmpty() || spy.wait(10000));
    QCOMPARE(spy.first().at(0).toBool(), false);
    QCOMPARE(spy.first().at(2).toString(), QStringLiteral("Download cancelled."));
    QVERIFY(!QFileInfo::exists(dir.filePath(rel.expectedPackageName())));
  }
};

QTEST_GUILESS_MAIN(TstUpdate)
#include "tst_update.moc"
