#include "AboutDialog.hpp"

#include "AppIcon.hpp"
#include "BuildInfo.hpp"
#include "InfinitySpinner.hpp"

#include <QDialogButtonBox>
#include <QFile>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

// Q_INIT_RESOURCE must run at global scope: the resource lives in a static library and would otherwise be dropped
// by the linker (same as AppIcon.cpp).
static void initAboutResource() { Q_INIT_RESOURCE(zreader_about); }

namespace zreader {

QString AboutDialog::readResource(const QString& path) {
  initAboutResource();
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return QString();
  }
  return QString::fromUtf8(f.readAll());
}

AboutDialog::AboutDialog(const ReaderTheme& theme, const QString& libraryPath, QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("aboutDialog"));
  setWindowTitle(tr("About zreader"));
  setWindowIcon(appIcon());
  resize(620, 520);

  // The text panes sit on the theme's surface colour (never pure black or white, whatever the theme's page colour is).
  QPalette pal = palette();
  pal.setColor(QPalette::Base, theme.surface);
  pal.setColor(QPalette::Text, theme.text);

  auto* root = new QVBoxLayout(this);
  root->setSpacing(12);

  // ---- header: icon, name, version, and the small infinity spinner ----
  auto* header = new QHBoxLayout;
  header->setSpacing(16);
  auto* iconLabel = new QLabel(this);
  iconLabel->setObjectName(QStringLiteral("aboutIcon"));
  iconLabel->setPixmap(appIcon().pixmap(QSize(96, 96), devicePixelRatioF()));
  header->addWidget(iconLabel, 0, Qt::AlignTop);

  auto* names = new QVBoxLayout;
  names->setSpacing(2);
  auto* name = new QLabel(tr("zreader"), this);
  name->setObjectName(QStringLiteral("aboutName"));
  QFont nf = name->font();
  nf.setPointSizeF(nf.pointSizeF() * 1.7);
  nf.setWeight(QFont::DemiBold);
  name->setFont(nf);
  names->addWidget(name);
  version_ = new QLabel(tr("Version %1").arg(buildVersionLabel()), this);
  version_->setObjectName(QStringLiteral("aboutVersion"));
  version_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  names->addWidget(version_);
  auto* tagline = new QLabel(tr("A native ePub reader and library. No cloud, no telemetry; the only network use is the optional update check."), this);
  tagline->setObjectName(QStringLiteral("aboutTagline"));
  tagline->setWordWrap(true);
  QPalette mutedPal = tagline->palette();
  mutedPal.setColor(QPalette::WindowText, theme.muted);
  tagline->setPalette(mutedPal);
  names->addWidget(tagline);
  names->addStretch(1);
  header->addLayout(names, 1);

  auto* spinner = new InfinitySpinner(this);
  spinner->setScale(2.0);
  spinner->setTheme(theme.spinner);
  spinner->start();
  header->addWidget(spinner, 0, Qt::AlignTop);
  root->addLayout(header);

  // ---- tabs ----
  tabs_ = new QTabWidget(this);
  tabs_->setObjectName(QStringLiteral("aboutTabs"));

  auto* about = new QTextBrowser(tabs_);
  about->setObjectName(QStringLiteral("aboutInfo"));
  about->setPalette(pal);
  about->setOpenExternalLinks(true);
  about->setFrameShape(QFrame::NoFrame);
  const QString repo = QString::fromLatin1(kRepoUrl);
  about->setHtml(
      QStringLiteral("<p>%1</p><p>%2<br><a href=\"%3\">%3</a><br><small>%4</small></p><p>%5<br>%6</p>"
                     "<p><small>%7</small></p>")
          .arg(tr("Copyright © 2026 Stephen B. Johnson."),
               tr("Repository:"), repo,
               tr("Stephen's private Gitea on his home network; it opens only from inside that network."),
               tr("Library:"), libraryPath.toHtmlEscaped(),
               tr("Equations are typeset with the bundled MathJax. Built with Qt 6 and libzip. See the License "
                  "and Third-party notices tabs.")));
  tabs_->addTab(about, tr("About"));

  license_ = new QPlainTextEdit(tabs_);
  license_->setObjectName(QStringLiteral("aboutLicense"));
  license_->setReadOnly(true);
  license_->setPalette(pal);
  license_->setFrameShape(QFrame::NoFrame);
  license_->setPlainText(readResource(QStringLiteral(":/about/LICENSE.txt")));
  tabs_->addTab(license_, tr("License"));

  notices_ = new QTextBrowser(tabs_);
  notices_->setObjectName(QStringLiteral("aboutNotices"));
  notices_->setPalette(pal);
  notices_->setOpenExternalLinks(true);
  notices_->setFrameShape(QFrame::NoFrame);
  notices_->setMarkdown(readResource(QStringLiteral(":/about/THIRD_PARTY_NOTICES.md")));
  tabs_->addTab(notices_, tr("Third-party notices"));
  root->addWidget(tabs_, 1);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
  buttons->button(QDialogButtonBox::Close)->setDefault(true);
  root->addWidget(buttons);
}

QString AboutDialog::versionText() const { return buildVersionLabel(); }
QString AboutDialog::licenseText() const { return license_->toPlainText(); }
QString AboutDialog::noticesText() const { return notices_->toPlainText(); }

}  // namespace zreader
