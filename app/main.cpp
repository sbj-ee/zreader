// zreader GUI entry point.
#include "AppIcon.hpp"
#include "BuildInfo.hpp"
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"
#include "Version.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QStyleFactory>

namespace {

// macOS hands files opened from Finder ("Open With", double-click) to the app as a QFileOpenEvent, not in argv.
// Paths that arrive before the main window exists are kept until setWindow().
class FileOpenFilter : public QObject {
 public:
  void setWindow(zreader::MainWindow* window) {
    window_ = window;
    if (!pending_.isEmpty()) {
      window_->importPaths(pending_);
      pending_.clear();
    }
  }

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() != QEvent::FileOpen) {
      return QObject::eventFilter(watched, event);
    }
    const QString path = static_cast<QFileOpenEvent*>(event)->file();
    if (!path.isEmpty()) {
      if (window_ != nullptr) {
        window_->importPaths({path});
      } else {
        pending_ << path;
      }
    }
    return true;
  }

 private:
  zreader::MainWindow* window_ = nullptr;
  QStringList pending_;
};

}  // namespace

int main(int argc, char* argv[]) {
  // Chromium needs to know the epub:// scheme before the application exists.
  zreader::registerEpubScheme();

  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setApplicationVersion(zreader::buildVersionLabel());  // "0.1.0 (abc1234)", also shown by --version
  QApplication::setOrganizationName(QStringLiteral("sbj-ee"));
  QApplication::setWindowIcon(zreader::appIcon());
  QGuiApplication::setDesktopFileName(QStringLiteral("zreader"));  // matches zreader.desktop (Wayland app id)
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);  // themes are palettes; Fusion honours them everywhere
  }
  FileOpenFilter fileOpen;
  app.installEventFilter(&fileOpen);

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
  QStringList toImport = parser.positionalArguments();
  if (parser.isSet(openFile)) {
    toImport << parser.value(openFile);
  }
  if (!toImport.isEmpty()) {
    window.importPaths(toImport);
  }
  fileOpen.setWindow(&window);
  return QApplication::exec();
}
