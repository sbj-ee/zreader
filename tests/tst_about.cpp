// The window title ("zreader <version> (<commit>)") and Help > About (version + commit, license, third-party notices).
// Uses a temporary library (ZREADER_DATA_DIR). Needs a display (run under zr-headless / xvfb): the main window holds
// the QtWebEngine reader.
#include "AboutDialog.hpp"
#include "BuildInfo.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryService.hpp"
#include "MainWindow.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"
#include "Version.hpp"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

namespace {
// zreader <version> (<7 hex> | <7 hex>-dirty | tarball), optionally preceded by "<book> — "
const QRegularExpression kTitleRe(
    QStringLiteral("^(?:.+ — )?zreader \\d+\\.\\d+\\.\\d+ \\((?:[0-9a-f]{7}|[0-9a-f]{7}-dirty|tarball)\\)$"));
const QRegularExpression kBareTitleRe(
    QStringLiteral("^zreader \\d+\\.\\d+\\.\\d+ \\((?:[0-9a-f]{7}|[0-9a-f]{7}-dirty|tarball)\\)$"));
}  // namespace

class TstAbout : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;

  MainWindow::Options optionsFor(const QString& d) {
    MainWindow::Options o;
    o.library.dbPath = d + QStringLiteral("/library.db");
    o.library.booksDir = d + QStringLiteral("/books");
    o.startScanner = false;
    return o;
  }
  QString useData(const QString& name) {
    const QString d = dir_.filePath(name);
    QDir().mkpath(d);
    qputenv("ZREADER_DATA_DIR", d.toUtf8());
    return d;
  }
  QAction* helpAbout(MainWindow* winp) {
    MainWindow& win = *winp;
    for (QAction* a : win.menu("helpMenu")->actions()) {
      if (a->text().remove(QLatin1Char('&')) == QLatin1String("About zreader")) {
        return a;
      }
    }
    return nullptr;
  }

  struct Seen {
    bool found = false;
    QString objectName, version, license, notices, infoText, windowTitle;
    int tabCount = 0;
    QStringList tabTitles;
    int licenseScrollMax = -1, noticesScrollMax = -1;
    QPixmap shot;
  };
  // Triggers Help > About; a timer inspects the modal dialog while it is open, then closes it.
  Seen openAboutFromMenu(MainWindow& win) {
    Seen seen;
    qunsetenv("ZREADER_NO_DIALOGS");  // showAbout() only opens a window when dialogs are enabled
    auto* poll = new QTimer(this);
    int tries = 0;
    connect(poll, &QTimer::timeout, this, [&, poll] {
      QWidget* w = QApplication::activeModalWidget();
      if (!w && ++tries < 100) {
        return;
      }
      poll->stop();
      if (auto* dlg = qobject_cast<AboutDialog*>(w)) {
        seen.found = true;
        seen.objectName = dlg->objectName();
        seen.windowTitle = dlg->windowTitle();
        seen.version = dlg->findChild<QLabel*>(QStringLiteral("aboutVersion"))->text();
        seen.license = dlg->licenseText();
        seen.notices = dlg->noticesText();
        seen.infoText = dlg->findChild<QTextBrowser*>(QStringLiteral("aboutInfo"))->toPlainText();
        seen.tabCount = dlg->tabs()->count();
        for (int i = 0; i < dlg->tabs()->count(); ++i) {
          seen.tabTitles << dlg->tabs()->tabText(i);
        }
        dlg->show();
        dlg->tabs()->setCurrentIndex(1);
        QCoreApplication::processEvents();
        seen.licenseScrollMax = dlg->findChild<QPlainTextEdit*>(QStringLiteral("aboutLicense"))->verticalScrollBar()->maximum();
        dlg->tabs()->setCurrentIndex(2);
        QCoreApplication::processEvents();
        seen.noticesScrollMax = dlg->findChild<QTextBrowser*>(QStringLiteral("aboutNotices"))->verticalScrollBar()->maximum();
        seen.shot = dlg->grab();
        dlg->accept();
      } else if (w) {
        static_cast<QDialog*>(w)->reject();
      }
    });
    poll->start(50);
    helpAbout(&win)->trigger();  // modal: returns when the timer closes it
    poll->deleteLater();
    qputenv("ZREADER_NO_DIALOGS", "1");
    return seen;
  }

 private slots:
  void initTestCase() { QVERIFY(dir_.isValid()); }
  void cleanup() { qunsetenv("ZREADER_DATA_DIR"); }

  void windowTitleShowsVersionAndCommit() {
    const QString d = useData(QStringLiteral("title"));
    MainWindow win(optionsFor(d));
    QVERIFY(win.libraryOpened());
    QVERIFY2(kBareTitleRe.match(win.windowTitle()).hasMatch(), qPrintable(win.windowTitle()));
    QCOMPARE(win.windowTitle(), QStringLiteral("zreader %1 (%2)").arg(versionString(), buildCommitLabel()));
    QCOMPARE(win.windowTitle(), buildWindowTitle());
  }

  void windowTitleKeepsTheBookTitleWhileReading() {
    const QString d = useData(QStringLiteral("book"));
    MainWindow win(optionsFor(d));
    QVERIFY(win.libraryOpened());
    QDir().mkpath(dir_.filePath(QStringLiteral("src")));
    const QString epub = writeSimpleEpub(dir_.filePath(QStringLiteral("src")), QStringLiteral("t.epub"),
                                         QStringLiteral("Title Book"), QStringLiteral("An Author"),
                                         {QStringLiteral("Some body text.")});
    win.importPaths({epub});
    win.service()->waitForIdle();
    qint64 id = -1;
    for (const BookRecord& b : win.library()->listBooks()) {
      if (b.title == QLatin1String("Title Book")) {
        id = b.id;
      }
    }
    QVERIFY(id > 0);
    win.openBook(id);
    QTRY_VERIFY2(win.windowTitle().startsWith(QStringLiteral("Title Book — zreader ")), qPrintable(win.windowTitle()));
    QVERIFY2(kTitleRe.match(win.windowTitle()).hasMatch(), qPrintable(win.windowTitle()));
    QCOMPARE(win.windowTitle(), buildWindowTitle(QStringLiteral("Title Book")));
    win.showLibrary();
    QTRY_VERIFY2(kBareTitleRe.match(win.windowTitle()).hasMatch(), qPrintable(win.windowTitle()));
  }

  void helpAboutOpensWithVersionLicenseAndNotices_data() {
    QTest::addColumn<QString>("theme");
    for (const ReaderTheme& t : readerThemes()) {
      QTest::newRow(qPrintable(t.id)) << t.id;
    }
  }
  void helpAboutOpensWithVersionLicenseAndNotices() {
    QFETCH(QString, theme);
    const QString d = useData(QStringLiteral("about-") + theme);
    MainWindow win(optionsFor(d));
    QVERIFY(win.libraryOpened());
    win.setThemeId(theme);
    QVERIFY(helpAbout(&win) != nullptr);
    QCOMPARE(helpAbout(&win)->menuRole(), QAction::AboutRole);

    const Seen seen = openAboutFromMenu(win);
    QVERIFY2(seen.found, "Help > About did not open an AboutDialog");
    QCOMPARE(seen.objectName, QStringLiteral("aboutDialog"));
    QCOMPARE(seen.windowTitle, QStringLiteral("About zreader"));
    // the same version + commit as the window title
    const QString versionPart = buildVersionLabel();
    QVERIFY2(seen.version.contains(versionPart), qPrintable(seen.version));
    QVERIFY(win.windowTitle().contains(versionPart));
    static const QRegularExpression ver(QStringLiteral("\\d+\\.\\d+\\.\\d+ \\((?:[0-9a-f]{7}|[0-9a-f]{7}-dirty|tarball)\\)$"));
    QVERIFY2(ver.match(seen.version).hasMatch(), qPrintable(seen.version));
    // tabs and content
    QCOMPARE(seen.tabTitles, (QStringList{"About", "License", "Third-party notices"}));
    QVERIFY(seen.infoText.contains(QStringLiteral("Stephen B. Johnson")));
    QVERIFY(seen.infoText.contains(QString::fromLatin1(AboutDialog::kRepoUrl)));
    QVERIFY(seen.infoText.contains(QStringLiteral("private Gitea")));
    QVERIFY2(!seen.license.trimmed().isEmpty(), "license pane is empty");
    QVERIFY2(!seen.notices.trimmed().isEmpty(), "notices pane is empty");
    QVERIFY(seen.notices.contains(QStringLiteral("MathJax")));
    QVERIFY(seen.notices.contains(QStringLiteral("LGPL")));
    QVERIFY(seen.notices.contains(QStringLiteral("libzip")));
    QVERIFY(seen.notices.contains(QStringLiteral("SQLite")));
    // the notices are long enough to need the scroll bar
    QVERIFY2(seen.noticesScrollMax > 0, "notices pane is not scrollable");
    QVERIFY(seen.licenseScrollMax >= 0);
    QVERIFY(!seen.shot.isNull());
  }

  void licenseAndNoticesComeFromResources() {
    QVERIFY(!AboutDialog::readResource(QStringLiteral(":/about/LICENSE.txt")).trimmed().isEmpty());
    QVERIFY(!AboutDialog::readResource(QStringLiteral(":/about/THIRD_PARTY_NOTICES.md")).trimmed().isEmpty());
    QVERIFY(AboutDialog::readResource(QStringLiteral(":/about/does-not-exist")).isEmpty());
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_about: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  qputenv("ZREADER_NO_DIALOGS", "1");
  QApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("zreader-test"));
  app.setOrganizationName(QStringLiteral("zreader-test"));
  TstAbout t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_about.moc"
