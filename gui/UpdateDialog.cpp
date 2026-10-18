#include "UpdateDialog.hpp"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

namespace zreader {

UpdateDialog::UpdateDialog(const ReleaseInfo& release, const QString& currentVersion, const QString& server,
                           QWidget* parent)
    : QDialog(parent) {
  setObjectName(QStringLiteral("updateDialog"));
  setWindowTitle(tr("Update Available"));
  auto* layout = new QVBoxLayout(this);

  auto* heading = new QLabel(tr("<h3>zreader %1 is available</h3>").arg(release.tag.toHtmlEscaped()), this);
  heading->setObjectName(QStringLiteral("updateHeading"));
  layout->addWidget(heading);
  QString sub = tr("You have %1.").arg(currentVersion.toHtmlEscaped());
  if (release.publishedAt.isValid()) {
    sub += tr(" Released %1.").arg(QLocale().toString(release.publishedAt.toLocalTime().date(), QLocale::ShortFormat));
  }
  if (release.prerelease) {
    sub += tr(" <b>This is a pre-release.</b>");
  }
  if (isTrustedReleasePageUrl(release.htmlUrl, server)) {
    sub += tr(" <a href=\"%1\">Release page</a>").arg(release.htmlUrl.toHtmlEscaped());
  }
  auto* subLabel = new QLabel(sub, this);
  subLabel->setObjectName(QStringLiteral("updateSubheading"));
  subLabel->setOpenExternalLinks(true);
  subLabel->setWordWrap(true);
  layout->addWidget(subLabel);

  notes_ = new QTextBrowser(this);
  notes_->setObjectName(QStringLiteral("releaseNotes"));
  // Links in the notes open in the browser only if they are https.
  notes_->setOpenLinks(false);
  connect(notes_, &QTextBrowser::anchorClicked, this, [](const QUrl& url) {
    if (url.scheme() == QLatin1String("https")) {
      QDesktopServices::openUrl(url);
    }
  });
  notes_->setMarkdown(release.notes.trimmed().isEmpty() ? tr("*No release notes.*") : release.notes);
  notes_->setMinimumSize(520, 240);
  layout->addWidget(notes_, 1);

  const Installability can = installability(release);
  installNote_ = new QLabel(this);
  installNote_->setObjectName(QStringLiteral("updateInstallNote"));
  installNote_->setWordWrap(true);
  installNote_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  if (can.ok) {
#if defined(Q_OS_MACOS)
    installNote_->setText(tr("<small>Install downloads %1 and the signed SHA256SUMS, checks the signature and the SHA256, "
                             "then opens the disk image so you can drag <tt>zreader.app</tt> to Applications.</small>")
                              .arg(release.expectedPackageName().toHtmlEscaped()));
#else
    installNote_->setText(tr("<small>Install downloads %1 and the signed SHA256SUMS, checks the signature and the SHA256, "
                             "then runs <tt>pkexec apt install</tt> (you'll be asked for your password).</small>")
                              .arg(release.expectedPackageName().toHtmlEscaped()));
#endif
  } else {
    installNote_->setText(QStringLiteral("<small>%1</small>").arg(can.reason.toHtmlEscaped()));
  }
  layout->addWidget(installNote_);

  auto* buttons = new QDialogButtonBox(this);
  install_ = buttons->addButton(tr("&Install"), QDialogButtonBox::AcceptRole);
  install_->setObjectName(QStringLiteral("install"));
  install_->setEnabled(can.ok);
  later_ = buttons->addButton(tr("&Later"), QDialogButtonBox::RejectRole);
  later_->setObjectName(QStringLiteral("later"));
  skip_ = buttons->addButton(tr("&Skip This Version"), QDialogButtonBox::DestructiveRole);
  skip_->setObjectName(QStringLiteral("skip"));
  (can.ok ? install_ : later_)->setDefault(true);
  layout->addWidget(buttons);

  connect(install_, &QPushButton::clicked, this, [this] {
    choice_ = Install;
    done(Install);
  });
  connect(later_, &QPushButton::clicked, this, [this] {
    choice_ = Later;
    done(Later);
  });
  connect(skip_, &QPushButton::clicked, this, [this] {
    choice_ = Skip;
    done(Skip);
  });
  resize(600, 440);
}

}  // namespace zreader
