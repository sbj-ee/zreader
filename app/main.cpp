// zreader GUI entry point.
#include "AppIcon.hpp"
#include "BuildInfo.hpp"
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"
#include "UpdateManager.hpp"
#include "Version.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QStyleFactory>
#include <QTimer>

namespace {

// macOS hands files opened from Finder ("Open With", double-click) to the app as QFileOpenEvents, not in argv:
// one event per file, sent to the application object. They are collected and handed to the window in one batch
// (selecting several books gives one import), which imports them and opens the first. Paths that arrive before
// the window exists wait for setWindow(). Overriding event() only sees events sent to the application itself,
// unlike an application-wide event filter.
class Application : public QApplication {
 public:
  using QApplication::QApplication;

  void setWindow(zreader::MainWindow* window) {
    window_ = window;
    flush();
  }

 protected:
  bool event(QEvent* event) override {
    if (event->type() != QEvent::FileOpen) {
      return QApplication::event(event);
    }
    const QString path = static_cast<QFileOpenEvent*>(event)->file();
    if (!path.isEmpty()) {
      if (pending_.isEmpty()) {
        QTimer::singleShot(0, this, [this] { flush(); });
      }
      pending_ << path;
    }
    return true;
  }

 private:
  void flush() {
    if (window_ != nullptr && !pending_.isEmpty()) {
      window_->importAndOpen(pending_);
      pending_.clear();
    }
  }

  zreader::MainWindow* window_ = nullptr;
  QStringList pending_;
};

}  // namespace

int main(int argc, char* argv[]) {
  // Chromium needs to know the epub:// scheme before the application exists.
  zreader::registerEpubScheme();

  Application app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setApplicationVersion(zreader::buildVersionLabel());  // "0.1.0 (abc1234)", also shown by --version
  QApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  QApplication::setWindowIcon(zreader::appIcon());
  QGuiApplication::setDesktopFileName(QStringLiteral("zreader"));  // matches zreader.desktop (Wayland app id)
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);  // themes are palettes; Fusion honours them everywhere
  }

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral("zreader: a native ePub reader and library"));
  parser.addHelpOption();
  parser.addVersionOption();
  QCommandLineOption dataDir(QStringList{QStringLiteral("data-dir")},
                             QStringLiteral("Keep the library database, books and settings in DIR "
                                            "(default ~/.local/share/zreader; also ZREADER_DATA_DIR)."),
                             QStringLiteral("DIR"));
  QCommandLineOption noScan(QStringList{QStringLiteral("no-scan")}, QStringLiteral("Do not scan watch folders."));
  QCommandLineOption openFile(QStringList{QStringLiteral("open")},
                              QStringLiteral("Import this ePub if needed and open it."), QStringLiteral("FILE"));
  parser.addOption(dataDir);
  parser.addOption(noScan);
  parser.addOption(openFile);
  parser.addPositionalArgument(QStringLiteral("files"), QStringLiteral("ePub files to import."), QStringLiteral("[files...]"));
  parser.process(app);
  if (parser.isSet(dataDir)) {
    qputenv("ZREADER_DATA_DIR", QDir(parser.value(dataDir)).absolutePath().toUtf8());
  }

  zreader::MainWindow::Options options;
  options.startScanner = !parser.isSet(noScan);
  zreader::MainWindow window(options);
  if (!window.libraryOpened()) {
    QMessageBox::critical(nullptr, QStringLiteral("zreader"),
                          QStringLiteral("The library could not be opened:\n%1").arg(window.libraryError()));
    return 1;
  }
  window.resize(1180, 760);
  window.show();
  if (!parser.positionalArguments().isEmpty()) {
    window.importPaths(parser.positionalArguments());
  }
  if (parser.isSet(openFile)) {
    window.importAndOpen({parser.value(openFile)});
  }
  app.setWindow(&window);
  // The quiet startup check (Preferences > Updates): at most once an hour, says nothing unless there is a newer release.
  window.updates()->scheduleStartupCheck();
  return QApplication::exec();
}
