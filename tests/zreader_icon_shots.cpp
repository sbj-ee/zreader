// Saves screenshots of the icon in the real UI: the main window (title-bar icon, library) and the About box,
// plus the icon at its launcher sizes on light and dark backgrounds. Manual tool. Run under xvfb:
//
//   zreader_icon_shots OUTDIR [--epub FILE]...   (data dir: a fresh temp dir; never the real library)
#include "AppIcon.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <cstdio>

using namespace zreader;

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setWindowIcon(appIcon());
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  QString out = QStringLiteral(".");
  QStringList epubs;
  const QStringList args = QCoreApplication::arguments();
  for (int i = 1; i < args.size(); ++i) {
    if (args[i] == QLatin1String("--epub") && i + 1 < args.size()) {
      epubs << args[++i];
    } else {
      out = args[i];
    }
  }
  QDir().mkpath(out);
  QTemporaryDir data;
  qputenv("ZREADER_DATA_DIR", data.path().toUtf8());
  qputenv("ZREADER_NO_DIALOGS", "1");  // only the About box is shown, by us

  // The icon at launcher sizes, on a light and a dark strip.
  {
    const int sizes[] = {16, 24, 32, 48, 64, 96, 128};
    QPixmap strip(640, 300);
    QPainter p(&strip);
    p.fillRect(0, 0, 640, 150, QColor(0xf2, 0xf2, 0xf5));
    p.fillRect(0, 150, 640, 150, QColor(0x2b, 0x2b, 0x30));
    int x = 14;
    for (int size : sizes) {
      const QPixmap pm = appIcon().pixmap(QSize(size, size));
      p.drawPixmap(x, 10 + (128 - size) / 2, pm);
      p.drawPixmap(x, 160 + (128 - size) / 2, pm);
      x += size + 20;
    }
    p.end();
    strip.save(QDir(out).filePath(QStringLiteral("icon-sizes.png")));
  }

  MainWindow window(MainWindow::Options{});
  if (!window.libraryOpened()) {
    std::printf("FAIL library\n");
    return 1;
  }
  window.resize(1000, 640);
  window.show();
  if (!epubs.isEmpty()) {
    window.importPaths(epubs);
  }
  QTest::qWait(6000);
  window.grab().save(QDir(out).filePath(QStringLiteral("main-window.png")));
  std::printf("window icon null: %d\n", int(window.windowIcon().isNull()));

  QAction* about = nullptr;
  for (QAction* a : window.findChildren<QAction*>()) {
    if (a->text().contains(QLatin1String("About zreader"))) {
      about = a;
    }
  }
  if (!about) {
    std::printf("FAIL about action\n");
    return 1;
  }
  qunsetenv("ZREADER_NO_DIALOGS");
  QTimer::singleShot(1200, [&out] {
    if (QWidget* dlg = QApplication::activeModalWidget()) {
      dlg->grab().save(QDir(out).filePath(QStringLiteral("about-box.png")));
      static_cast<QDialog*>(dlg)->accept();
    }
  });
  about->trigger();  // modal: returns when the timer closes it
  std::printf("done\n");
  return 0;
}
