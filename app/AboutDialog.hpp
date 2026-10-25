#pragma once

#include "ReaderTheme.hpp"

#include <QDialog>

class QPlainTextEdit;
class QTabWidget;
class QTextBrowser;
class QLabel;

namespace zreader {

// Help > About zreader: the name, version and short git commit (the same text as the window title), copyright, the
// repository, the license and the third-party notices. License and notices are read from compiled-in resources
// (:/about/LICENSE.txt and :/about/THIRD_PARTY_NOTICES.md, see app/zreader_about.qrc.in), so they are always the
// files of the build, in the installed app too. Colours come from the reader theme, nothing else.
class AboutDialog : public QDialog {
  Q_OBJECT

 public:
  static constexpr const char* kRepoUrl = "http://192.168.8.77:3000/stevebj/zreader-releases";

  AboutDialog(const ReaderTheme& theme, const QString& libraryPath, QWidget* parent = nullptr);

  // The same value as the window title's version part, e.g. "0.1.0 (abc1234)".
  QString versionText() const;
  QString licenseText() const;
  QString noticesText() const;
  QTabWidget* tabs() const { return tabs_; }

  // Reads a resource as UTF-8 text; empty when the resource does not exist.
  static QString readResource(const QString& path);

 private:
  QTabWidget* tabs_ = nullptr;
  QLabel* version_ = nullptr;
  QPlainTextEdit* license_ = nullptr;
  QTextBrowser* notices_ = nullptr;
};

}  // namespace zreader
