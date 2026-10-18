// Screenshots of the in-app updater, through the real MainWindow with a throwaway data dir (never the real library or
// settings) and a fake Gitea on a local port (never the real server):
//
//   zreader_update_shots OUTDIR [theme ...]        (default themes: light dark)
//
// The offer dialog (signed release, unsigned release, a build with no signing key), the download progress with the
// verified-signature line, the install step, the restart prompt, a bad signature, a private repository without a token,
// and Preferences > Updates. The release key is a throw-away key made at run time (a fixture, not a real key).
// Run under zr-headless. A virtual display has no window manager, so a grab of a dialog has no title bar; each picture
// therefore puts a drawn title strip (the window's real windowTitle() text) on top of the grab.
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"
#include "Minisign.hpp"
#include "MinisignTestSigner.hpp"
#include "MockGitea.hpp"
#include "PreferencesDialog.hpp"
#include "Update.hpp"
#include "UpdateDialog.hpp"
#include "UpdateManager.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>
#include <functional>

using namespace zreader;

namespace {

QPixmap withTitleStrip(const QPixmap& body, const QString& title) {
  const int h = 32;
  const qreal dpr = body.devicePixelRatio();
  QPixmap out(QSize(body.width(), body.height() + int(h * dpr)));
  out.setDevicePixelRatio(dpr);
  out.fill(QColor(0x2e, 0x2e, 0x2e));
  QPainter p(&out);
  p.setRenderHint(QPainter::TextAntialiasing);
  p.setPen(QColor(0xd6, 0xd6, 0xd6));
  QFont f = QApplication::font();
  f.setPointSizeF(f.pointSizeF() * 1.05);
  p.setFont(f);
  p.drawText(QRect(0, 0, int(body.width() / dpr), h), Qt::AlignCenter, title);
  p.drawPixmap(QPoint(0, h), body);
  return out;
}

QByteArray fixture(const QString& name, const QString& base) {
  QFile f(QStringLiteral(ZREADER_TEST_DATA_DIR "/update/") + name);
  if (!f.open(QIODevice::ReadOnly)) {
    std::printf("missing fixture %s\n", qPrintable(name));
    std::exit(1);
  }
  return f.readAll().replace("@BASE@", base.toUtf8());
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

bool waitFor(const std::function<bool()>& cond, int ms = 15000) {
  for (int waited = 0; waited < ms; waited += 20) {
    if (cond()) {
      return true;
    }
    QTest::qWait(20);
  }
  return cond();
}

void closeAll() {
  for (const char* n : {"updateDialog", "updateMessage", "updateRestart", "updateProgress"}) {
    while (QWidget* w = findTop<QWidget>(n)) {
      w->close();
      QCoreApplication::processEvents();
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  registerEpubScheme();
  qputenv("ZREADER_NO_DIALOGS", "1");
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("zreader-shots"));
  app.setOrganizationName(QStringLiteral("zreader-shots"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  const QStringList args = app.arguments();
  if (args.size() < 2) {
    std::printf("usage: zreader_update_shots OUTDIR [theme ...]\n");
    return 2;
  }
  const QString out = args.at(1);
  QDir().mkpath(out);
  QStringList themes = args.mid(2);
  if (themes.isEmpty()) {
    themes = {QStringLiteral("light"), QStringLiteral("dark")};
  }

  QTemporaryDir data;
  qputenv("ZREADER_DATA_DIR", data.path().toUtf8());
  MainWindow::Options o;
  o.library.dbPath = data.filePath(QStringLiteral("library.db"));
  o.library.booksDir = data.filePath(QStringLiteral("books"));
  o.startScanner = false;
  MainWindow win(o);
  if (!win.libraryOpened()) {
    std::printf("FAIL library\n");
    return 1;
  }
  win.resize(1000, 640);
  win.show();
  QTest::qWait(300);
  win.updates()->setCurrentVersionForTests(QStringLiteral("0.1.8"));

  MinisignTestKey releaseKey;  // a throw-away fixture key for the screenshots
  const QString keyId = MinisignPublicKey::parse(releaseKey.publicKeyBase64())->keyIdHex();
  MockGitea gh;
  QByteArray package = QByteArray("!<arch>\nfake zreader package for screenshots\n").repeated(4000);  // ~170 KB
  const QByteArray sums = QCryptographicHash::hash(package, QCryptographicHash::Sha256).toHex() +
                          "  zreader_0.2.0_amd64.deb\n" +
                          QCryptographicHash::hash(package, QCryptographicHash::Sha256).toHex() +
                          "  zreader-0.2.0-macos-arm64.dmg\n";
  auto serve = [&](const QString& fixtureName, bool goodSig, bool slow) {
    gh.routes.clear();
    gh.requests.clear();
    gh.routes[MockGitea::latestPath()].body = fixture(fixtureName, gh.base());
    const QString tag = QStringLiteral("v0.2.0");
    for (const char* name : {"zreader_0.2.0_amd64.deb", "zreader-0.2.0-macos-arm64.dmg"}) {
      auto& r = gh.routes[MockGitea::downloadPath(tag, QString::fromLatin1(name))];
      r.body = package;
      if (slow) {
        r.bytesPerTick = 1500;
        r.tickMs = 40;
      }
    }
    gh.routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS"))].body = sums;
    MinisignTestKey other;
    gh.routes[MockGitea::downloadPath(tag, QStringLiteral("SHA256SUMS.minisig"))].body =
        goodSig ? releaseKey.sign(sums) : other.sign(sums);
  };
  auto point = [&](const QString& token = QString()) {
    UpdateSettings s = UpdateSettings::load(*win.settings());
    s.serverUrl = gh.base();
    s.token = token;
    s.skippedVersion.clear();
    s.save(*win.settings());
  };
  auto save = [&](QWidget* w, const QString& name, const QString& theme) {
    QTest::qWait(200);
    const QString file = QStringLiteral("%1-%2.png").arg(name, theme);
    withTitleStrip(w->grab(), w->windowTitle()).save(QDir(out).filePath(file));
    std::printf("saved %s\n", qPrintable(file));
  };

  int failures = 0;
  auto check = [&failures](bool ok, const char* what) {
    if (!ok) {
      std::printf("FAIL %s\n", what);
      ++failures;
    }
  };

  for (const QString& theme : themes) {
    win.setThemeId(theme);
    QTest::qWait(400);
    point();

    // 1. a signed release: offer, download with the verified-signature line, install step, restart prompt
    setUpdateSigningPublicKeyForTests(releaseKey.publicKeyBase64());
    serve(QStringLiteral("release-0.2.0.json"), true, true);
    win.updates()->setInstallerForTests(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("sleep 3")});
    win.updates()->setRestartHandlerForTests([] {});
    win.updates()->checkNow();
    check(waitFor([] { return findTop<UpdateDialog>("updateDialog") != nullptr; }), "offer dialog");
    if (auto* dlg = findTop<UpdateDialog>("updateDialog")) {
      save(dlg, QStringLiteral("update-offer"), theme);
      dlg->installButton()->click();
    }
    check(waitFor([] {
            auto* p = findTop<QProgressDialog>("updateProgress");
            return p && p->labelText().contains(QStringLiteral("Signature verified")) && p->value() > 250;
          }),
          "progress with signature line");
    if (auto* p = findTop<QProgressDialog>("updateProgress")) {
      check(p->labelText().contains(keyId), "progress shows the key id");
      save(p, QStringLiteral("update-progress"), theme);
    }
    check(waitFor([] {
            auto* p = findTop<QProgressDialog>("updateProgress");
            return p && p->labelText().contains(QStringLiteral("Installing"));
          }),
          "install step");
    if (auto* p = findTop<QProgressDialog>("updateProgress")) {
      save(p, QStringLiteral("update-installing"), theme);
    }
    check(waitFor([] { return findTop<QMessageBox>("updateRestart") != nullptr; }), "restart prompt");
    if (auto* box = findTop<QMessageBox>("updateRestart")) {
      save(box, QStringLiteral("update-restart"), theme);
      box->findChild<QPushButton*>(QStringLiteral("restartLater"))->click();
    }
    closeAll();

    // 2. an unsigned release (like v0.1.8): Install is off, with the reason
    serve(QStringLiteral("release-0.2.0-unsigned.json"), true, false);
    win.updates()->checkNow();
    check(waitFor([] { return findTop<UpdateDialog>("updateDialog") != nullptr; }), "unsigned offer");
    if (auto* dlg = findTop<UpdateDialog>("updateDialog")) {
      check(!dlg->installButton()->isEnabled(), "unsigned: install disabled");
      save(dlg, QStringLiteral("update-unsigned"), theme);
    }
    closeAll();

    // 3. a signature made with another key: nothing is downloaded or installed
    serve(QStringLiteral("release-0.2.0.json"), false, false);
    win.updates()->checkNow();
    check(waitFor([] { return findTop<UpdateDialog>("updateDialog") != nullptr; }), "offer (bad signature)");
    if (auto* dlg = findTop<UpdateDialog>("updateDialog")) {
      dlg->installButton()->click();
    }
    check(waitFor([] { return findTop<QMessageBox>("updateMessage") != nullptr; }), "bad signature message");
    if (auto* box = findTop<QMessageBox>("updateMessage")) {
      save(box, QStringLiteral("update-badsignature"), theme);
    }
    closeAll();

    // 4. the shipping state: no signing key built in yet
    setUpdateSigningPublicKeyForTests(QString());
    serve(QStringLiteral("release-0.2.0.json"), true, false);
    win.updates()->checkNow();
    check(waitFor([] { return findTop<UpdateDialog>("updateDialog") != nullptr; }), "no-key offer");
    if (auto* dlg = findTop<UpdateDialog>("updateDialog")) {
      check(!dlg->installButton()->isEnabled(), "no key: install disabled");
      save(dlg, QStringLiteral("update-nokey"), theme);
    }
    closeAll();

    // 5. the private repository without a token
    gh.requireToken = QStringLiteral("a-read-only-token");
    win.updates()->checkNow();
    check(waitFor([] { return findTop<QMessageBox>("updateMessage") != nullptr; }), "private repository message");
    if (auto* box = findTop<QMessageBox>("updateMessage")) {
      save(box, QStringLiteral("update-needs-token"), theme);
    }
    closeAll();
    gh.requireToken.clear();

    // 6. Help menu and Preferences > Updates
    if (QMenu* help = win.menu(QStringLiteral("helpMenu"))) {
      help->popup(win.mapToGlobal(QPoint(520, 24)));
      QTest::qWait(250);
      const QString file = QStringLiteral("help-menu-%1.png").arg(theme);
      help->grab().save(QDir(out).filePath(file));
      std::printf("saved %s\n", qPrintable(file));
      help->close();
    }
    win.showPreferences(PreferencesDialog::Updates);
    if (auto* prefs = win.preferencesDialog()) {
      prefs->updateServerEdit()->setText(QStringLiteral("http://192.168.8.77:3000"));
      prefs->updateTokenEdit()->setText(QStringLiteral("not-a-real-token"));
      save(prefs, QStringLiteral("prefs-updates"), theme);
      prefs->close();
    }
    UpdateSettings clean = UpdateSettings::load(*win.settings());
    clean.token.clear();
    clean.serverUrl.clear();
    clean.save(*win.settings());
  }
  return failures ? 1 : 0;
}
