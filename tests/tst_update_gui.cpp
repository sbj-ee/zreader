// The in-app updater's widgets and flow: the offer dialog, the manager (check, offer, download, verify, install,
// restart prompt) against a fake Gitea on a local QTcpServer, with a stand-in for `pkexec apt install`. Offscreen; the
// manager has its own settings file, so nothing here touches the real settings or library. Nothing here touches the real
// network, apt or the installed zreader.
#include "MacUpdate.hpp"
#include "MinisignTestSigner.hpp"
#include "MockGitea.hpp"
#include "Update.hpp"
#include "UpdateChecker.hpp"
#include "UpdateDialog.hpp"
#include "UpdateManager.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QWidget>
#include <QtTest>

using namespace zreader;

namespace {

QByteArray fixture(const QString& name, const QString& base) {
  QFile f(QStringLiteral(ZREADER_TEST_DATA_DIR "/update/") + name);
  if (!f.open(QIODevice::ReadOnly)) {
    qFatal("missing fixture %s", qPrintable(name));
  }
  return f.readAll().replace("@BASE@", base.toUtf8());
}

QByteArray sha256Hex(const QByteArray& data) {
  return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

template <typename T>
T* findTop(const char* name) {
  for (QWidget* w : QApplication::topLevelWidgets()) {
    if (w->isVisible() && w->objectName() == QLatin1String(name)) {
      if (auto* t = qobject_cast<T*>(w)) {
        return t;
      }
    }
  }
  return nullptr;
}

void closeAllTop() {
  for (const char* n : {"updateDialog", "updateMessage", "updateRestart", "updateProgress"}) {
    while (QWidget* w = findTop<QWidget>(n)) {
      w->close();
      QCoreApplication::processEvents();
    }
  }
}

}  // namespace

class TstUpdateGui : public QObject {
  Q_OBJECT
  const QByteArray packageBytes = QByteArray("!<arch>\nfake zreader package\n").repeated(128);
  MinisignTestKey signKey;
  MinisignTestKey otherKey;
  QTemporaryDir dir;
  std::unique_ptr<QSettings> settings;
  std::unique_ptr<QWidget> window;
  std::unique_ptr<UpdateManager> manager;
  std::unique_ptr<MockGitea> gh;

  void serve(const QString& fixtureName = QStringLiteral("release-0.2.0.json"), bool goodSignature = true) {
    gh->routes[MockGitea::latestPath()].body = fixture(fixtureName, gh->base());
    const QString tag = QStringLiteral("v0.2.0");
    const QString deb = QStringLiteral("zreader_0.2.0_amd64.deb");
    const QString dmg = QStringLiteral("zreader-0.2.0-macos-arm64.dmg");
    gh->routes[MockGitea::downloadPath(tag, deb)].body = packageBytes;
    gh->routes[MockGitea::downloadPath(tag, dmg)].body = packageBytes;
    const QByteArray sum = sha256Hex(packageBytes);
    const QByteArray sums = sum + "  " + deb.toUtf8() + "\n" + sum + "  " + dmg.toUtf8() + "\n";
    gh->routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS"))].body = sums;
    gh->routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS.minisig"))].body =
        goodSignature ? signKey.sign(sums) : otherKey.sign(sums);
  }

  void useServer(const QString& token = QString()) {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.serverUrl = gh->base();
    s.token = token;
    s.save(*settings);
  }

 private slots:
  void initTestCase() {
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    setUpdateSigningPublicKeyForTests(signKey.publicKeyBase64());
  }
  void cleanupTestCase() { setUpdateSigningPublicKeyForTests(QString()); }

  void init() {
    closeAllTop();
    settings = std::make_unique<QSettings>(dir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings->clear();
    settings->sync();
    window = std::make_unique<QWidget>();
    window->setWindowTitle(QStringLiteral("zreader 0.1.8 (test)"));
    manager = std::make_unique<UpdateManager>(settings.get(), window.get());
    manager->setCurrentVersionForTests(QStringLiteral("0.1.8"));
    gh = std::make_unique<MockGitea>();
    serve();
    useServer();
  }
  void cleanup() {
    closeAllTop();
    manager.reset();
    window.reset();
    gh.reset();
  }

  // ---- the offer dialog ----
  void dialogForASignedRelease() {
    QString err;
    const auto rel = ReleaseInfo::fromJson(fixture(QStringLiteral("release-0.2.0.json"), gh->base()), &err);
    QVERIFY(rel);
    UpdateDialog dlg(*rel, QStringLiteral("0.1.8"), gh->base());
    QCOMPARE(dlg.objectName(), QStringLiteral("updateDialog"));
    QVERIFY(dlg.installButton()->isEnabled());
    QVERIFY(dlg.installButton()->isDefault());
    QVERIFY(dlg.findChild<QLabel*>(QStringLiteral("updateHeading"))->text().contains(QStringLiteral("zreader v0.2.0 is available")));
    QVERIFY(dlg.findChild<QLabel*>(QStringLiteral("updateSubheading"))->text().contains(QStringLiteral("You have 0.1.8")));
    QVERIFY(dlg.findChild<QLabel*>(QStringLiteral("updateSubheading"))->text().contains(QStringLiteral("Release page")));
    QVERIFY(dlg.notes()->toPlainText().contains(QStringLiteral("Update from the app")));
    QVERIFY(dlg.installNote()->text().contains(QStringLiteral("signed SHA256SUMS")));
    QSignalSpy done(&dlg, &QDialog::finished);
    dlg.installButton()->click();
    QCOMPARE(done.first().first().toInt(), int(UpdateDialog::Install));
  }
  void dialogForAnUnsignedReleaseCannotInstall() {
    const auto rel = ReleaseInfo::fromJson(fixture(QStringLiteral("release-0.2.0-unsigned.json"), gh->base()));
    QVERIFY(rel);
    UpdateDialog dlg(*rel, QStringLiteral("0.1.8"), gh->base());
    QVERIFY(!dlg.installButton()->isEnabled());
    QVERIFY(dlg.laterButton()->isDefault());
    QVERIFY2(dlg.installNote()->text().contains(QStringLiteral("Unsigned release")), qPrintable(dlg.installNote()->text()));
    QVERIFY(dlg.skipButton()->isEnabled());
  }
  void dialogDoesNotLinkToAnotherServer() {
    auto rel = ReleaseInfo::fromJson(fixture(QStringLiteral("release-0.2.0.json"), gh->base()));
    QVERIFY(rel);
    rel->htmlUrl = QStringLiteral("http://evil.example/sbj-ee/zreader/releases/tag/v0.2.0");
    rel->notes.clear();
    UpdateDialog dlg(*rel, QStringLiteral("0.1.8"), gh->base());
    QVERIFY(!dlg.findChild<QLabel*>(QStringLiteral("updateSubheading"))->text().contains(QStringLiteral("evil.example")));
    QVERIFY(dlg.notes()->toPlainText().contains(QStringLiteral("No release notes")));
  }

  // ---- checks ----
  void manualCheckSaysYoureCurrent() {
    manager->setCurrentVersionForTests(QStringLiteral("0.2.0"));
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), false);
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(findTop<QMessageBox>("updateMessage")->text().contains(QStringLiteral("latest version of zreader (0.2.0)")));
    QCOMPARE(manager->stage(), UpdateManager::Stage::Idle);
    QVERIFY(!UpdateSettings::load(*settings).lastCheck.isValid());  // a manual check isn't the daily one
  }
  void manualCheckOfAnUnreachableServerReports() {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.serverUrl = QStringLiteral("http://127.0.0.1:1");
    s.save(*settings);
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(15000));
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(findTop<QMessageBox>("updateMessage")->text().contains(QStringLiteral("Couldn't reach the update server")));
  }
  void manualCheckOfAPrivateRepositoryExplainsTheToken() {
    gh->requireToken = QStringLiteral("t0k");
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(findTop<QMessageBox>("updateMessage")->text().contains(QStringLiteral("read-only access token")));
    closeAllTop();
    useServer(QStringLiteral("t0k"));  // with the token the same check finds the release
    spy.clear();
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), true);
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    QCOMPARE(gh->authorizations.last(), QByteArray("token t0k"));
  }
  void startupCheckIsQuietWhenTheServerIsUnreachable() {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.serverUrl = QStringLiteral("http://127.0.0.1:1");
    s.save(*settings);
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(spy.wait(15000));
    QCOMPARE(spy.first().first().toBool(), false);
    QTest::qWait(100);
    QVERIFY(!findTop<QMessageBox>("updateMessage"));
    QVERIFY(!findTop<UpdateDialog>("updateDialog"));
    QVERIFY(UpdateSettings::load(*settings).lastCheck.isValid());  // counted: no retry at every start
    QVERIFY(!manager->startupCheckIfDue());                          // and not again within the hour
  }
  void startupCheckIsQuietForAPrivateRepositoryWithoutAToken() {
    gh->requireToken = QStringLiteral("t0k");
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(spy.wait(10000));
    QTest::qWait(100);
    QVERIFY(!findTop<QMessageBox>("updateMessage"));
    QVERIFY(!manager->lastMessage().isEmpty());
  }
  void startupCheckHonoursTheSetting() {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.checkAtStartup = false;
    s.save(*settings);
    QVERIFY(!manager->startupCheckIfDue());
    QTest::qWait(50);
    QVERIFY(gh->requests.isEmpty());  // off means nothing is contacted
  }
  void startupCheckOffersANewerRelease() {
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), true);
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    QCOMPARE(manager->stage(), UpdateManager::Stage::Offering);
  }
  void skippingAVersionQuietsStartupButNotAManualCheck() {
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->skipButton()->click();
    QTRY_COMPARE(manager->stage(), UpdateManager::Stage::Idle);
    QCOMPARE(UpdateSettings::load(*settings).skippedVersion, QStringLiteral("v0.2.0"));
    spy.clear();
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), false);  // quiet
    QVERIFY(!findTop<UpdateDialog>("updateDialog"));
    spy.clear();
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), true);  // a manual check offers it again
  }
  void laterLeavesItForTheNextCheck() {
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->laterButton()->click();
    QTRY_COMPARE(manager->stage(), UpdateManager::Stage::Idle);
    QVERIFY(UpdateSettings::load(*settings).skippedVersion.isEmpty());
  }

  // ---- the window's update button ----
  void forgetLastCheck() {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.lastCheck = {};
    s.save(*settings);
  }
  void theButtonStaysUntilTheReleaseIsInstalledOrSkipped() {
    QVERIFY(manager->buttonText().isEmpty());  // nothing known yet
    QSignalSpy changed(manager.get(), &UpdateManager::buttonChanged);
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(spy.wait(10000));
    QVERIFY(!changed.isEmpty());
    QCOMPARE(manager->buttonText(), QStringLiteral("Update to 0.2.0"));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->laterButton()->click();
    QTRY_COMPARE(manager->stage(), UpdateManager::Stage::Idle);
    QCOMPARE(manager->buttonText(), QStringLiteral("Update to 0.2.0"));

    // The next start: the button is there without asking the server, and the automatic check opens no second dialog.
    const auto before = gh->requests.size();
    manager = std::make_unique<UpdateManager>(settings.get(), window.get());
    manager->setCurrentVersionForTests(QStringLiteral("0.1.8"));
    QCOMPARE(manager->buttonText(), QStringLiteral("Update to 0.2.0"));
    QCOMPARE(gh->requests.size(), before);
    forgetLastCheck();
    QSignalSpy second(manager.get(), &UpdateManager::checkFinished);
    QVERIFY(manager->startupCheckIfDue());
    QVERIFY(second.wait(10000));
    QTest::qWait(100);
    QVERIFY(!findTop<UpdateDialog>("updateDialog"));

    // The button opens it; Skip removes the button.
    manager->showUpdate();
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->skipButton()->click();
    QTRY_VERIFY(manager->buttonText().isEmpty());

    // Running that version (or a newer one) has no button either.
    UpdateSettings s = UpdateSettings::load(*settings);
    s.skippedVersion.clear();
    s.save(*settings);
    QVERIFY(!manager->buttonText().isEmpty());
    manager->setCurrentVersionForTests(QStringLiteral("0.2.0"));
    QVERIFY(manager->buttonText().isEmpty());
  }
  void afterAnInstallTheButtonOffersTheRestart() {
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("exit 0")});
    int restarted = 0;
    manager->setRestartHandlerForTests([&restarted] { ++restarted; });
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QTRY_VERIFY(findTop<QMessageBox>("updateRestart"));
    findTop<QMessageBox>("updateRestart")->findChild<QPushButton*>(QStringLiteral("restartLater"))->click();
    QTRY_VERIFY(!findTop<QMessageBox>("updateRestart"));
    QCOMPARE(manager->buttonText(), QStringLiteral("Restart to update"));
    const auto before = gh->requests.size();
    manager->showUpdate();
    QTRY_VERIFY(findTop<QMessageBox>("updateRestart"));
    QCOMPARE(gh->requests.size(), before);  // installed already: nothing to download again
    findTop<QMessageBox>("updateRestart")->findChild<QPushButton*>(QStringLiteral("restartNow"))->click();
    QTRY_COMPARE(restarted, 1);
  }
  void aFailedReplacementIsReportedOnceAtTheNextStart() {
    UpdateSettings s = UpdateSettings::load(*settings);
    s.installError = QStringLiteral("zreader 0.2.0 was not installed. Because.");
    s.save(*settings);
    manager->reportInstallError();
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(findTop<QMessageBox>("updateMessage")->text().contains(QStringLiteral("Because.")));
    closeAllTop();
    manager->reportInstallError();
    QTest::qWait(50);
    QVERIFY(!findTop<QMessageBox>("updateMessage"));
  }

  // ---- replacing the app on macOS ----
  void macBundlePathsAndChecks() {
    QCOMPARE(MacUpdate::bundleOf(QStringLiteral("/Applications/zreader.app/Contents/MacOS/zreader")),
             QStringLiteral("/Applications/zreader.app"));
    QVERIFY(MacUpdate::bundleOf(QStringLiteral("/usr/bin/zreader")).isEmpty());
    QVERIFY(MacUpdate::bundleOf(QStringLiteral("/x/build/app/zreader")).isEmpty());
    QVERIFY(!MacUpdate::whyNot(QString()).isEmpty());
    QVERIFY(!MacUpdate::whyNot(dir.filePath(QStringLiteral("missing.app"))).isEmpty());
    const QString app = dir.filePath(QStringLiteral("ok.app"));
    QVERIFY(QDir().mkpath(app));
    QVERIFY2(MacUpdate::whyNot(app).isEmpty(), qPrintable(MacUpdate::whyNot(app)));
    const QString moved = dir.filePath(QStringLiteral("AppTranslocation/zreader.app"));
    QVERIFY(QDir().mkpath(moved));
    QVERIFY(!MacUpdate::whyNot(moved).isEmpty());

    const QString id = QStringLiteral("com.sbj-ee.zreader");
    const QByteArray good = R"({"CFBundleIdentifier":"com.sbj-ee.zreader","CFBundleShortVersionString":"0.2.0","LSMinimumSystemVersion":"14.0"})";
    QVERIFY(MacUpdate::checkInfo(good, id, QStringLiteral("0.2.0"), QStringLiteral("14.0")).isEmpty());
    QVERIFY(MacUpdate::checkInfo(good, id, QStringLiteral("0.2.0"), QStringLiteral("27.3")).isEmpty());
    QVERIFY(MacUpdate::checkInfo(good, id, QStringLiteral("0.2.1"), QStringLiteral("27.3")).contains(QStringLiteral("0.2.0")));
    QVERIFY(MacUpdate::checkInfo(good, id, QStringLiteral("0.2.0"), QStringLiteral("13.6")).contains(QStringLiteral("macOS 14.0")));
    QVERIFY(!MacUpdate::checkInfo(good, QStringLiteral("org.other"), QStringLiteral("0.2.0"), QStringLiteral("27.3")).isEmpty());
    QVERIFY(!MacUpdate::checkInfo("garbage", id, QStringLiteral("0.2.0"), QStringLiteral("27.3")).isEmpty());
  }
#ifdef Q_OS_MACOS
  // A small signed app that says `version`, as <where>/zreader.app.
  static bool makeApp(const QString& where, const QString& version) {
    const QString app = where + QStringLiteral("/zreader.app");
    return QDir().mkpath(where) &&
           QProcess::execute(QStringLiteral("/bin/sh"),
                             {QStringLiteral("-c"),
                              QStringLiteral("set -e; mkdir -p \"$0/Contents/MacOS\"; printf '#!/bin/sh\\necho %1\\n' > \"$0/Contents/MacOS/zreader\"; "
                                             "chmod +x \"$0/Contents/MacOS/zreader\"; P=\"$0/Contents/Info.plist\"; "
                                             "plutil -create xml1 \"$P\"; plutil -insert CFBundleIdentifier -string com.sbj-ee.zreader \"$P\"; "
                                             "plutil -insert CFBundleExecutable -string zreader \"$P\"; plutil -insert CFBundlePackageType -string APPL \"$P\"; "
                                             "plutil -insert CFBundleShortVersionString -string %1 \"$P\"; codesign -s - \"$0\" 2>/dev/null")
                                  .arg(version),
                              app}) == 0;
  }
  static QString versionOf(const QString& app) {
    QProcess p;
    p.start(app + QStringLiteral("/Contents/MacOS/zreader"), QStringList());
    p.waitForFinished(10000);
    return QString::fromLatin1(p.readAllStandardOutput()).trimmed();
  }
  static bool makeDmg(const QString& folder, const QString& dmg) {
    return QProcess::execute(QStringLiteral("/usr/bin/hdiutil"), {QStringLiteral("create"), QStringLiteral("-quiet"), QStringLiteral("-ov"),
                                                                  QStringLiteral("-fs"), QStringLiteral("HFS+"), QStringLiteral("-srcfolder"), folder, dmg}) == 0;
  }
  static QStringList leftovers(const QString& folder) {
    return QDir(folder).entryList({QStringLiteral(".zreader-update-*")}, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
  }
  void macReplacesTheAppOnlyWhenItQuits() {
    QTemporaryDir t;
    const QString apps = QFileInfo(t.path()).canonicalFilePath() + QStringLiteral("/Applications");
    const QString image = t.filePath(QStringLiteral("image"));
    QVERIFY(makeApp(apps, QStringLiteral("0.1.8")) && makeApp(image, QStringLiteral("0.2.0")));
    QVERIFY(makeDmg(image, t.filePath(QStringLiteral("z.dmg"))));
    QFile f(t.filePath(QStringLiteral("z.dmg")));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray dmg = f.readAll();
    const QString tag = QStringLiteral("v0.2.0");
    const QString name = QStringLiteral("zreader-0.2.0-macos-arm64.dmg");
    const QByteArray sums = sha256Hex(dmg) + "  " + name.toUtf8() + "\n";
    gh->routes[MockGitea::downloadPath(tag, name)].body = dmg;
    gh->routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS"))].body = sums;
    gh->routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS.minisig"))].body = signKey.sign(sums);

    const QString app = apps + QStringLiteral("/zreader.app");
    // what a crash during an earlier update left, two days ago
    const QString stale = apps + QStringLiteral("/.zreader-update-old");
    QVERIFY(QDir().mkpath(stale + QStringLiteral("/zreader.app")));
    QCOMPARE(QProcess::execute(QStringLiteral("/usr/bin/touch"), {QStringLiteral("-t"), QDateTime::currentDateTime().addDays(-2).toString(QStringLiteral("yyyyMMddHHmm")), stale}), 0);
    manager->setBundleForTests(app);
    manager->setRestartHandlerForTests([] {});
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(60000));
    QVERIFY2(installed.first().at(0).toBool(), qPrintable(installed.first().at(1).toString()));
    QTRY_VERIFY(findTop<QMessageBox>("updateRestart"));
    QVERIFY(findTop<QMessageBox>("updateRestart")->text().contains(QStringLiteral("when you quit zreader")));
    QCOMPARE(manager->buttonText(), QStringLiteral("Restart to update"));
    QCOMPARE(versionOf(app), QStringLiteral("0.1.8"));  // still running: untouched
    manager->applyPendingUpdate();                       // zreader quits
    QCOMPARE(versionOf(app), QStringLiteral("0.2.0"));
    QCOMPARE(QProcess::execute(QStringLiteral("/usr/bin/codesign"), {QStringLiteral("--verify"), QStringLiteral("--strict"), app}), 0);
    closeAllTop();
    manager.reset();
    QVERIFY2(leftovers(apps).isEmpty(), "the old app is removed");
  }
  void macRefusesAWrongOrBrokenAppAndKeepsTheOldOne() {
    QTemporaryDir t;
    const QString root = QFileInfo(t.path()).canonicalFilePath();
    const QString apps = root + QStringLiteral("/Applications");
    const QString app = apps + QStringLiteral("/zreader.app");
    QVERIFY(makeApp(apps, QStringLiteral("0.1.8")));
    const auto tryDmg = [&](const QString& dmg) {
      MacUpdate u(app, QStringLiteral("0.2.0"));
      QSignalSpy done(&u, &MacUpdate::prepared);
      u.prepare(dmg);
      if (done.isEmpty() && !done.wait(60000)) {
        return QStringLiteral("timeout");
      }
      QString ignored;
      return done.first().at(0).toBool() || u.swap(&ignored) ? QStringLiteral("accepted") : done.first().at(1).toString();
    };
    // another version
    QVERIFY(makeApp(root + QStringLiteral("/v"), QStringLiteral("0.3.0")) && makeDmg(root + QStringLiteral("/v"), root + QStringLiteral("/v.dmg")));
    QVERIFY2(tryDmg(root + QStringLiteral("/v.dmg")).contains(QStringLiteral("contains zreader 0.3.0")), "wrong version");
    // changed after signing
    QVERIFY(makeApp(root + QStringLiteral("/b"), QStringLiteral("0.2.0")));
    QFile f(root + QStringLiteral("/b/zreader.app/Contents/MacOS/zreader"));
    QVERIFY(f.open(QIODevice::Append));
    f.write("echo extra\n");
    f.close();
    QVERIFY(makeDmg(root + QStringLiteral("/b"), root + QStringLiteral("/b.dmg")));
    const QString broken = tryDmg(root + QStringLiteral("/b.dmg"));
    QVERIFY2(broken.contains(QStringLiteral("codesign failed")), qPrintable(broken));
    // no app inside, and not a disk image at all
    QVERIFY(QDir().mkpath(root + QStringLiteral("/e/other")) && makeDmg(root + QStringLiteral("/e"), root + QStringLiteral("/e.dmg")));
    QVERIFY(tryDmg(root + QStringLiteral("/e.dmg")).contains(QStringLiteral("doesn't contain zreader")));
    QVERIFY(tryDmg(root + QStringLiteral("/none.dmg")).contains(QStringLiteral("hdiutil failed")));
    QCOMPARE(versionOf(app), QStringLiteral("0.1.8"));
    QVERIFY(leftovers(apps).isEmpty());
  }
#endif

  // ---- install ----
  // Offer -> Install button -> returns once the dialog is gone.
  void checkAndClickInstall() {
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->installButton()->click();
  }

  void installFlowEndsWithTheRestartPrompt() {
    // The stand-in installer checks that the staged package exists and is the verified one.
    const QString expectedHash = QString::fromLatin1(sha256Hex(packageBytes));
    manager->setInstallerForTests(QStringLiteral("/bin/sh"),
                                  {QStringLiteral("-c"), QStringLiteral("test \"$(sha256sum \"$0\" | cut -d' ' -f1)\" = %1").arg(expectedHash)});
    int restarted = 0;
    manager->setRestartHandlerForTests([&restarted] { ++restarted; });
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QVERIFY2(installed.first().at(0).toBool(), qPrintable(installed.first().at(1).toString()));
    QCOMPARE(manager->stage(), UpdateManager::Stage::Done);
    QTRY_VERIFY(findTop<QMessageBox>("updateRestart"));
    auto* box = findTop<QMessageBox>("updateRestart");
    QVERIFY(box->text().contains(QStringLiteral("zreader v0.2.0 was installed. Restart zreader now")));
    QCOMPARE(restarted, 0);
    box->findChild<QPushButton*>(QStringLiteral("restartNow"))->click();
    QTRY_COMPARE(restarted, 1);
    QCOMPARE(gh->requests.size(), 4);  // latest, SHA256SUMS, the signature, the package
  }
  void laterOnTheRestartPromptDoesNotRestart() {
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("exit 0")});
    int restarted = 0;
    manager->setRestartHandlerForTests([&restarted] { ++restarted; });
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QTRY_VERIFY(findTop<QMessageBox>("updateRestart"));
    findTop<QMessageBox>("updateRestart")->findChild<QPushButton*>(QStringLiteral("restartLater"))->click();
    QTest::qWait(50);
    QCOMPARE(restarted, 0);
  }
  void aDismissedPasswordPromptKeepsThePackageForManualInstall() {
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("exit 126")});
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QCOMPARE(installed.first().at(0).toBool(), false);
    const QString msg = installed.first().at(1).toString();
    QVERIFY2(msg.contains(QStringLiteral("password prompt was dismissed")), qPrintable(msg));
#ifdef Q_OS_MACOS
    QVERIFY(msg.contains(QStringLiteral("drag zreader.app to Applications")));
#else
    QVERIFY(msg.contains(QStringLiteral("sudo apt install")));
#endif
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(!findTop<QMessageBox>("updateRestart"));
    // The path in the message is the verified package, still on disk.
    const QRegularExpression re(QStringLiteral("(/\\S+zreader[_-]0\\.2\\.0\\S*\\.(deb|dmg))"));
    const auto m = re.match(msg);
    QVERIFY(m.hasMatch());
    QVERIFY(QFileInfo::exists(m.captured(1)));
    QFile::remove(m.captured(1));
    QDir(QFileInfo(m.captured(1)).absolutePath()).removeRecursively();
  }
  void anInstallerFailureIsReported() {
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("echo apt exploded; exit 100")});
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QVERIFY(installed.first().at(1).toString().contains(QStringLiteral("exit 100")));
    QVERIFY(installed.first().at(1).toString().contains(QStringLiteral("apt exploded")));
    QVERIFY(!findTop<QMessageBox>("updateRestart"));
  }
  void aSignatureByAnotherKeyInstallsNothing() {
    serve(QStringLiteral("release-0.2.0.json"), /*goodSignature=*/false);
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("touch %1/ran").arg(dir.path())});
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QVERIFY(installed.wait(15000));
    QCOMPARE(installed.first().at(0).toBool(), false);
    QVERIFY2(installed.first().at(1).toString().contains(QStringLiteral("signature is not valid")), qPrintable(installed.first().at(1).toString()));
    QTRY_VERIFY(findTop<QMessageBox>("updateMessage"));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ran"))));
    QCOMPARE(gh->requests.size(), 3);  // latest, SHA256SUMS, the signature: the package was never fetched
  }
  void anUnsignedReleaseOffersNoInstall() {
    serve(QStringLiteral("release-0.2.0-unsigned.json"));
    QSignalSpy spy(manager.get(), &UpdateManager::checkFinished);
    manager->checkNow();
    QVERIFY(spy.wait(10000));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    auto* dlg = findTop<UpdateDialog>("updateDialog");
    QVERIFY(!dlg->installButton()->isEnabled());
    QVERIFY(dlg->installNote()->text().contains(QStringLiteral("Unsigned release")));
    QCOMPARE(gh->requests.size(), 1);  // only the check
  }
  void cancellingTheDownloadInstallsNothing() {
    for (const QString& name : {QStringLiteral("zreader_0.2.0_amd64.deb"), QStringLiteral("zreader-0.2.0-macos-arm64.dmg")}) {
      auto& pkg = gh->routes[MockGitea::downloadPath(QStringLiteral("v0.2.0"), name)];
      pkg.bytesPerTick = 100;
      pkg.tickMs = 30;
    }
    manager->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("touch %1/ran").arg(dir.path())});
    QSignalSpy installed(manager.get(), &UpdateManager::installFinished);
    checkAndClickInstall();
    QTRY_VERIFY_WITH_TIMEOUT(findTop<QProgressDialog>("updateProgress"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(gh->requests.size() >= 4, 10000);
    findTop<QProgressDialog>("updateProgress")->findChild<QPushButton*>()->click();  // its Cancel button
    QVERIFY(!installed.isEmpty() || installed.wait(10000));
    QCOMPARE(installed.first().at(0).toBool(), false);
    QTest::qWait(100);
    QVERIFY(!findTop<QMessageBox>("updateMessage"));  // cancelling is not an error
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ran"))));
    QCOMPARE(manager->stage(), UpdateManager::Stage::Idle);
  }
  void aPackageChangedAfterVerificationIsNotInstalled() {
    QTemporaryDir src;
    const QString pkg = src.filePath(QStringLiteral("zreader_0.2.0_amd64.deb"));
    QFile f(pkg);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(packageBytes);
    f.close();
    QTemporaryDir into;
    QString err;
    const QString ok = UpdateManager::stageVerifiedPackage(pkg, QString::fromLatin1(sha256Hex(packageBytes)), into, &err);
    QVERIFY2(!ok.isEmpty(), qPrintable(err));
    QCOMPARE(QFileInfo(ok).permissions() & QFileDevice::WriteOther, QFileDevice::Permissions());
    QCOMPARE(QFileInfo(into.path()).permissions() & (QFileDevice::ReadOther | QFileDevice::ReadGroup), QFileDevice::Permissions());
    QTemporaryDir into2;
    QVERIFY(f.open(QIODevice::Append));
    f.write("tampered");
    f.close();
    QVERIFY(UpdateManager::stageVerifiedPackage(pkg, QString::fromLatin1(sha256Hex(packageBytes)), into2, &err).isEmpty());
    QVERIFY(err.contains(QStringLiteral("changed after it was verified")));
    QVERIFY(UpdateManager::stageVerifiedPackage(pkg, QString(), into2, &err).isEmpty());  // no verified hash: refuse
  }
  void theInstallCommandUsesAbsolutePaths() {
    const QStringList c = UpdateManager::installCommand(QStringLiteral("/tmp/x/zreader_0.2.0_amd64.deb"));
    QCOMPARE(c, (QStringList{"/usr/bin/pkexec", "/usr/bin/apt", "install", "-y", "/tmp/x/zreader_0.2.0_amd64.deb"}));
    QVERIFY(UpdateManager::installCommand(QStringLiteral("rel.deb")).last().startsWith(QLatin1Char('/')));
  }
};

QTEST_MAIN(TstUpdateGui)
#include "tst_update_gui.moc"
