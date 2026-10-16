// Screenshots of the window title (version + commit) and Help > About, in two or more themes, through the real
// MainWindow with a throwaway data dir (never the real library):
//
//   zreader_about_shots OUTDIR [theme ...]        (default themes: light dark)
//
// Run under zr-headless. A virtual display has no window manager, so a grab of the window has no title bar; the
// "-window" pictures therefore put a drawn title strip (the window's real windowTitle() text) on top of the grab.
#include "AboutDialog.hpp"
#include "BuildInfo.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryService.hpp"
#include "MainWindow.hpp"
#include "ReaderTheme.hpp"

#include <QApplication>
#include <QDir>
#include <QFontMetrics>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <cstdio>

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
    std::printf("usage: zreader_about_shots OUTDIR [theme ...]\n");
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
  QDir().mkpath(data.filePath(QStringLiteral("src")));
  const QString epub = testing::writeSimpleEpub(
      data.filePath(QStringLiteral("src")), QStringLiteral("a.epub"), QStringLiteral("The Calm Heron"),
      QStringLiteral("An Author"), {QStringLiteral("A calm paragraph about herons standing in still water.")});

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
  win.importPaths({epub});
  win.service()->waitForIdle();
  QTest::qWait(500);
  std::printf("title: %s\n", qPrintable(win.windowTitle()));

  int failures = 0;
  for (const QString& theme : themes) {
    win.setThemeId(theme);
    QTest::qWait(400);
    withTitleStrip(win.grab(), win.windowTitle()).save(QDir(out).filePath(QStringLiteral("title-window-%1.png").arg(theme)));
    std::printf("saved title-window-%s.png (%s)\n", qPrintable(theme), qPrintable(win.windowTitle()));

    AboutDialog dlg(readerThemeById(theme), win.library()->dbPath(), &win);
    dlg.show();
    const char* names[] = {"about", "license", "notices"};
    for (int i = 0; i < 3; ++i) {
      dlg.tabs()->setCurrentIndex(i);
      QTest::qWait(250);
      dlg.grab().save(QDir(out).filePath(QStringLiteral("about-%1-%2.png").arg(QLatin1String(names[i]), theme)));
      std::printf("saved about-%s-%s.png\n", names[i], qPrintable(theme));
    }
    if (dlg.versionText().isEmpty() || dlg.licenseText().isEmpty() || dlg.noticesText().isEmpty()) {
      std::printf("FAIL empty about content\n");
      ++failures;
    }
    dlg.close();
  }
  return failures ? 1 : 0;
}
