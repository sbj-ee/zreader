// The updater inside the real application window: Help > Check for Updates, Preferences > Updates (startup check,
// server, access token, the signing-key note) and the rule that a window by itself contacts nothing (only main() starts
// the quiet startup check). A fake Gitea on a local QTcpServer stands in for the release server. Temporary library and
// settings (ZREADER_DATA_DIR). Needs a display (xvfb): the main window holds the QtWebEngine reader.
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"
#include "Minisign.hpp"
#include "MinisignTestSigner.hpp"
#include "MockGitea.hpp"
#include "PreferencesDialog.hpp"
#include "Update.hpp"
#include "UpdateDialog.hpp"
#include "UpdateManager.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QToolBar>
#include <QtTest>

using namespace zreader;

namespace {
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
QByteArray fixture(const QString& name, const QString& base) {
  QFile f(QStringLiteral(ZREADER_TEST_DATA_DIR "/update/") + name);
  return f.open(QIODevice::ReadOnly) ? f.readAll().replace("@BASE@", base.toUtf8()) : QByteArray();
}
}  // namespace

class TstUpdateApp : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  MinisignTestKey key_;

  QString useData(const QString& name) {
    const QString d = dir_.filePath(name);
    QDir().mkpath(d);
    qputenv("ZREADER_DATA_DIR", d.toUtf8());
    return d;
  }
  MainWindow::Options optionsFor(const QString& d) {
    MainWindow::Options o;
    o.library.dbPath = d + QStringLiteral("/library.db");
    o.library.booksDir = d + QStringLiteral("/books");
    o.startScanner = false;
    return o;
  }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
  }
  void cleanup() {
    qunsetenv("ZREADER_DATA_DIR");
    setUpdateSigningPublicKeyForTests(QString());
    for (const char* n : {"updateDialog", "updateMessage", "preferencesDialog"}) {
      while (QWidget* w = findTop<QWidget>(n)) {
        w->close();
        QCoreApplication::processEvents();
      }
    }
  }

  void aWindowContactsNothingOnItsOwn() {
    MockGitea gh;
    gh.routes[MockGitea::latestPath()].body = fixture(QStringLiteral("release-0.2.0.json"), gh.base());
    const QString d = useData(QStringLiteral("quiet"));
    {
      QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
      UpdateSettings u;
      u.serverUrl = gh.base();
      u.save(s);
    }
    MainWindow win(optionsFor(d));
    win.show();
    QTest::qWait(400);
    QVERIFY(gh.requests.isEmpty());
    QVERIFY(win.updates() != nullptr);
  }

  void helpMenuChecksForUpdates() {
    MockGitea gh;
    gh.routes[MockGitea::latestPath()].body = fixture(QStringLiteral("release-0.2.0.json"), gh.base());
    const QString d = useData(QStringLiteral("help"));
    {
      QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
      UpdateSettings u;
      u.serverUrl = gh.base();
      u.save(s);
    }
    MainWindow win(optionsFor(d));
    win.show();
    QVERIFY(win.checkUpdatesAction());
    QCOMPARE(win.checkUpdatesAction()->text().remove(QLatin1Char('&')), QStringLiteral("Check for Updates…"));
    QCOMPARE(win.checkUpdatesAction()->menuRole(), QAction::NoRole);
    win.updates()->setCurrentVersionForTests(QStringLiteral("0.1.8"));
    QSignalSpy spy(win.updates(), &UpdateManager::checkFinished);
    win.checkUpdatesAction()->trigger();
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), true);
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    QCOMPARE(findTop<UpdateDialog>("updateDialog")->parentWidget(), &win);
    QCOMPARE(gh.requests, QStringList{MockGitea::latestPath()});
    // the shipping state: no key compiled in -> the dialog explains why Install is off
    QVERIFY(!findTop<UpdateDialog>("updateDialog")->installButton()->isEnabled());
    QVERIFY(findTop<UpdateDialog>("updateDialog")->installNote()->text().contains(QStringLiteral("no update-signing key")));
  }

  void theUpdateButtonAppearsInBothToolbars() {
    MockGitea gh;
    gh.routes[MockGitea::latestPath()].body = fixture(QStringLiteral("release-0.2.0.json"), gh.base());
    const QString d = useData(QStringLiteral("button"));
    {
      QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
      UpdateSettings u;
      u.serverUrl = gh.base();
      u.save(s);
    }
    {
      MainWindow win(optionsFor(d));
      win.show();
      QVERIFY(!win.updateAction()->isVisible());
      win.updates()->setCurrentVersionForTests(QStringLiteral("0.1.8"));
      QVERIFY(win.updates()->startupCheckIfDue());
      QTRY_VERIFY_WITH_TIMEOUT(win.updateAction()->isVisible(), 10000);
      QCOMPARE(win.updateAction()->text(), QStringLiteral("Update to 0.2.0"));
      for (const char* bar : {"libraryToolbar", "readerToolbar"}) {
        QVERIFY(win.findChild<QToolBar*>(QLatin1String(bar))->actions().contains(win.updateAction()));
      }
      QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
      findTop<UpdateDialog>("updateDialog")->laterButton()->click();
      win.close();
    }
    MainWindow again(optionsFor(d));  // the next start
    again.updates()->setCurrentVersionForTests(QStringLiteral("0.1.8"));
    again.show();
    QVERIFY(again.updateAction()->isVisible());
    again.updateAction()->trigger();
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
    findTop<UpdateDialog>("updateDialog")->laterButton()->click();
  }

  void preferencesUpdatesTabPersistsAndUsesTheSettings() {
    MockGitea gh;
    gh.routes[MockGitea::latestPath()].body = fixture(QStringLiteral("release-0.2.0.json"), gh.base());
    gh.requireToken = QStringLiteral("read-only-token");
    const QString d = useData(QStringLiteral("prefs"));
    MainWindow win(optionsFor(d));
    win.show();
    win.updates()->setCurrentVersionForTests(QStringLiteral("0.1.8"));
    win.showPreferences(PreferencesDialog::Updates);
    PreferencesDialog* prefs = win.preferencesDialog();
    QVERIFY(prefs && prefs->isVisible());
    QCOMPARE(prefs->currentTab(), PreferencesDialog::Updates);
    QVERIFY(prefs->updateCheckBox()->isChecked());  // on by default
    QCOMPARE(prefs->updateServerEdit()->placeholderText(), defaultUpdateServer());
    QCOMPARE(prefs->updateTokenEdit()->echoMode(), QLineEdit::Password);
    QVERIFY(prefs->updateKeyLabel()->text().contains(QStringLiteral("No release signing key")));  // the placeholder

    prefs->updateCheckBox()->setChecked(false);
    prefs->updateServerEdit()->setText(gh.base());
    emit prefs->updateServerEdit()->editingFinished();
    prefs->updateTokenEdit()->setText(QStringLiteral("  read-only-token "));
    emit prefs->updateTokenEdit()->editingFinished();
    QSettings s(d + QStringLiteral("/settings.ini"), QSettings::IniFormat);
    const UpdateSettings u = UpdateSettings::load(s);
    QVERIFY(!u.checkAtStartup);
    QCOMPARE(u.serverUrl, gh.base());
    QCOMPARE(u.token, QStringLiteral("read-only-token"));
    QVERIFY(prefs->updateStatusLabel()->text().isEmpty());  // loopback http: the token may be sent
    // The settings file holds a token now: owner only.
    QCOMPARE(QFileInfo(d + QStringLiteral("/settings.ini")).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther),
             QFileDevice::Permissions());

    // "Check for Updates Now" uses these settings: server and token.
    QSignalSpy spy(win.updates(), &UpdateManager::checkFinished);
    auto* now = prefs->findChild<QPushButton*>(QStringLiteral("updateCheckNow"));
    QVERIFY(now);
    now->click();
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.first().first().toBool(), true);
    QCOMPARE(gh.authorizations.last(), QByteArray("token read-only-token"));
    QTRY_VERIFY(findTop<UpdateDialog>("updateDialog"));
  }

  void preferencesWarnsAboutAnUnusableServerAndAnUnsafeToken() {
    const QString d = useData(QStringLiteral("warn"));
    MainWindow win(optionsFor(d));
    win.showPreferences(PreferencesDialog::Updates);
    PreferencesDialog* prefs = win.preferencesDialog();
    prefs->updateServerEdit()->setText(QStringLiteral("ftp://nope"));
    emit prefs->updateServerEdit()->editingFinished();
    QVERIFY(prefs->updateStatusLabel()->text().contains(QStringLiteral("default server")));
    prefs->updateServerEdit()->setText(QStringLiteral("http://example.org"));
    prefs->updateTokenEdit()->setText(QStringLiteral("tok"));
    emit prefs->updateTokenEdit()->editingFinished();
    QVERIFY2(prefs->updateStatusLabel()->text().contains(QStringLiteral("not sent")), qPrintable(prefs->updateStatusLabel()->text()));
    prefs->updateServerEdit()->setText(QStringLiteral("https://example.org"));
    emit prefs->updateServerEdit()->editingFinished();
    QVERIFY(prefs->updateStatusLabel()->text().isEmpty());
  }

  void preferencesShowsTheBuiltInKeyWhenThereIsOne() {
    setUpdateSigningPublicKeyForTests(key_.publicKeyBase64());
    const QString d = useData(QStringLiteral("key"));
    MainWindow win(optionsFor(d));
    win.showPreferences(PreferencesDialog::Updates);
    QVERIFY(win.preferencesDialog()->updateKeyLabel()->text().contains(QStringLiteral("Release signing key built in:")));
    QVERIFY(win.preferencesDialog()->updateKeyLabel()->text().contains(MinisignPublicKey::parse(key_.publicKeyBase64())->keyIdHex()));
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_update_app: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  qputenv("ZREADER_NO_DIALOGS", "1");
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("zreader-test"));
  app.setOrganizationName(QStringLiteral("zreader-test"));
  TstUpdateApp t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_update_app.moc"
