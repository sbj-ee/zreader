#pragma once

#include "Update.hpp"

#include <QDialog>

class QLabel;
class QPushButton;
class QTextBrowser;

namespace zreader {

// "zreader X is available": version, release notes, Install / Later / Skip This Version. Install is disabled, with the
// reason shown (an unsigned release, no signing key in this build, a missing package), when the release can't be
// verified; the release page link is always there. objectNames: updateDialog, updateHeading, updateSubheading,
// releaseNotes, updateInstallNote, install, later, skip.
class UpdateDialog : public QDialog {
  Q_OBJECT
 public:
  enum Choice { Later = 0, Install = 1, Skip = 2 };

  UpdateDialog(const ReleaseInfo& release, const QString& currentVersion, const QString& server,
               QWidget* parent = nullptr);
  Choice choice() const { return choice_; }
  QPushButton* installButton() const { return install_; }
  QPushButton* laterButton() const { return later_; }
  QPushButton* skipButton() const { return skip_; }
  QTextBrowser* notes() const { return notes_; }
  QLabel* installNote() const { return installNote_; }

 private:
  Choice choice_ = Later;
  QPushButton* install_;
  QPushButton* later_;
  QPushButton* skip_;
  QTextBrowser* notes_;
  QLabel* installNote_;
};

}  // namespace zreader
