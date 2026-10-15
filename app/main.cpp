// zreader GUI entry point. Placeholder until the library window and the reader
// view (QtWebEngine) are built on top of zreader_core.
#include "Version.hpp"

#include <QApplication>
#include <QLabel>
#include <QMainWindow>

int main(int argc, char* argv[]) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setApplicationVersion(zreader::versionString());
  QApplication::setOrganizationName(QStringLiteral("sbj-ee"));

  QMainWindow window;
  window.setWindowTitle(QStringLiteral("zreader %1").arg(zreader::versionString()));
  window.setCentralWidget(new QLabel(QStringLiteral("zreader: library and reader view coming soon."),
                                     &window));
  window.resize(900, 600);
  window.show();
  return QApplication::exec();
}
