#include "PreferencesDialog.hpp"

#include "AppearanceDialog.hpp"
#include "Minisign.hpp"
#include "Shortcuts.hpp"
#include "SpeechForm.hpp"
#include "Update.hpp"

#include <QAction>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace zreader {

namespace {
QString plainText(const QAction* a) {
  QString t = a->property("shortcutLabel").toString();
  if (t.isEmpty()) {
    t = a->text();
  }
  t.remove(QLatin1Char('&'));
  return t;
}
}  // namespace

PreferencesDialog::PreferencesDialog(const Init& init, QWidget* parent)
    : QDialog(parent), settings_(init.settings), registry_(init.shortcuts) {
  setWindowTitle(tr("Preferences"));
  setObjectName(QStringLiteral("preferencesDialog"));
  resize(620, 520);
  tabs_ = new QTabWidget(this);

  // ---- General ----
  auto* general = new QWidget(tabs_);
  auto* gform = new QFormLayout(general);
  libraryPath_ = new QLabel(init.dataDir.toHtmlEscaped(), general);
  libraryPath_->setObjectName(QStringLiteral("libraryPathLabel"));
  libraryPath_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  libraryPath_->setWordWrap(true);
  auto* showFolder = new QPushButton(tr("Show Library Folder"), general);
  connect(showFolder, &QPushButton::clicked, this, &PreferencesDialog::showLibraryFolderRequested);
  auto* pathRow = new QWidget(general);
  auto* pathLayout = new QHBoxLayout(pathRow);
  pathLayout->setContentsMargins(0, 0, 0, 0);
  pathLayout->addWidget(libraryPath_, 1);
  pathLayout->addWidget(showFolder);
  gform->addRow(tr("Library location"), pathRow);
  auto* pathNote = new QLabel(
      tr("<small>Books are kept in <i>%1</i>. To use another location start zreader with <tt>--data-dir</tt> "
         "(or set <tt>ZREADER_DATA_DIR</tt>); moving a live library from inside the app is not supported yet.</small>")
          .arg(init.booksDir.toHtmlEscaped()),
      general);
  pathNote->setWordWrap(true);
  gform->addRow(QString(), pathNote);

  copyOnImport_ = new QCheckBox(tr("Copy books into the library when importing"), general);
  copyOnImport_->setObjectName(QStringLiteral("copyOnImportCheck"));
  copyOnImport_->setChecked(true);
  copyOnImport_->setEnabled(false);
  copyOnImport_->setToolTip(tr("Always on: zreader keeps its own copy and never changes or moves the file you imported."));
  gform->addRow(tr("Import"), copyOnImport_);
  auto* copyNote = new QLabel(
      tr("<small>Always on. zreader keeps its own copy of every book and never changes, moves or deletes the file "
         "you imported.</small>"),
      general);
  copyNote->setWordWrap(true);
  gform->addRow(QString(), copyNote);

  scanMinutes_ = new QSpinBox(general);
  scanMinutes_->setObjectName(QStringLiteral("scanMinutesSpin"));
  scanMinutes_->setRange(0, 24 * 60);
  scanMinutes_->setSpecialValueText(tr("Never (use Library > Rescan Watch Folders Now)"));
  scanMinutes_->setSuffix(tr(" min"));
  scanMinutes_->setValue(init.scanMinutes);
  gform->addRow(tr("Check watch folders every"), scanMinutes_);
  connect(scanMinutes_, &QSpinBox::valueChanged, this, [this](int v) {
    if (settings_) {
      settings_->setValue(QStringLiteral("library/scanMinutes"), v);
    }
    emit scanMinutesChanged(v);
  });
  auto* folders = new QPushButton(tr("Watch Folders…"), general);
  connect(folders, &QPushButton::clicked, this, &PreferencesDialog::watchFoldersRequested);
  gform->addRow(tr("Watch folders"), folders);
  auto* settingsNote = new QLabel(tr("<small>Settings file: %1</small>").arg(init.settingsPath.toHtmlEscaped()), general);
  settingsNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
  settingsNote->setWordWrap(true);
  gform->addRow(QString(), settingsNote);
  tabs_->addTab(general, tr("General"));

  // ---- Reading ----
  appearance_ = new AppearanceForm(init.reader, tabs_);
  connect(appearance_, &AppearanceForm::settingsChanged, this, &PreferencesDialog::readerSettingsChanged);
  tabs_->addTab(appearance_, tr("Reading"));

  // ---- Shortcuts ----
  auto* sc = new QWidget(tabs_);
  auto* sl = new QVBoxLayout(sc);
  table_ = new QTableWidget(0, 2, sc);
  table_->setObjectName(QStringLiteral("shortcutTable"));
  table_->setHorizontalHeaderLabels({tr("Action"), tr("Shortcut")});
  table_->horizontalHeader()->setStretchLastSection(true);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->verticalHeader()->hide();
  sl->addWidget(table_, 1);
  message_ = new QLabel(sc);
  message_->setObjectName(QStringLiteral("shortcutMessage"));
  message_->setWordWrap(true);
  sl->addWidget(message_);
  auto* row = new QHBoxLayout;
  resetOne_ = new QPushButton(tr("Reset Selected"), sc);
  resetAll_ = new QPushButton(tr("Reset All"), sc);
  row->addStretch(1);
  row->addWidget(resetOne_);
  row->addWidget(resetAll_);
  sl->addLayout(row);
  tabs_->addTab(sc, tr("Shortcuts"));
  fillShortcuts();
  connect(resetOne_, &QPushButton::clicked, this, [this] {
    const int r = table_->currentRow();
    if (r >= 0 && settings_ && registry_) {
      registry_->reset(*settings_, table_->item(r, 0)->data(Qt::UserRole).toString());
      refreshRow(r);
      message_->clear();
      emit shortcutsChanged();
    }
  });
  connect(resetAll_, &QPushButton::clicked, this, [this] {
    if (settings_ && registry_) {
      registry_->resetAll(*settings_);
      for (int r = 0; r < table_->rowCount(); ++r) {
        refreshRow(r);
      }
      message_->clear();
      emit shortcutsChanged();
    }
  });

  // ---- Updates ----
  auto* updates = new QWidget(tabs_);
  auto* uform = new QFormLayout(updates);
  updateCheck_ = new QCheckBox(tr("Check for updates when zreader starts (at most once an hour)"), updates);
  updateCheck_->setObjectName(QStringLiteral("updateCheckBox"));
  uform->addRow(tr("Startup"), updateCheck_);
  updateServer_ = new QLineEdit(updates);
  updateServer_->setObjectName(QStringLiteral("updateServerEdit"));
  updateServer_->setPlaceholderText(defaultUpdateServer());
  uform->addRow(tr("Update server"), updateServer_);
  updateToken_ = new QLineEdit(updates);
  updateToken_->setObjectName(QStringLiteral("updateTokenEdit"));
  updateToken_->setEchoMode(QLineEdit::Password);
  updateToken_->setPlaceholderText(tr("Only for a private mirror"));
  uform->addRow(tr("Access token"), updateToken_);
  updateStatus_ = new QLabel(updates);
  updateStatus_->setObjectName(QStringLiteral("updateStatusLabel"));
  updateStatus_->setWordWrap(true);
  uform->addRow(QString(), updateStatus_);
  auto* updateNote = new QLabel(
      tr("<small>zreader looks for new versions on GitHub (github.com/%1) and nowhere else; it contacts nothing when "
         "this is off, and an automatic check that cannot reach the server says nothing. Leave the server and token empty "
         "unless you run your own Gitea mirror of the repository. A token is kept in the settings file, readable only by "
         "you, and is sent only to that mirror, never to GitHub (over plain http only to an address on your own network). "
         "An update is installed only if the release's SHA256SUMS carries a minisign signature made with the release key "
         "built into this version.</small>")
          .arg(updateRepository()),
      updates);
  updateNote->setWordWrap(true);
  uform->addRow(QString(), updateNote);
  updateKey_ = new QLabel(updates);
  updateKey_->setObjectName(QStringLiteral("updateKeyLabel"));
  updateKey_->setWordWrap(true);
  updateKey_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  {
    QString keyError;
    const auto key = MinisignPublicKey::parse(updateSigningPublicKey(), &keyError);
    updateKey_->setText(key ? tr("<small>Release signing key built in: %1.</small>").arg(key->keyIdHex())
                            : tr("<small>No release signing key is built into this version, so updates can be found but "
                                 "not installed from here.</small>"));
  }
  uform->addRow(QString(), updateKey_);
  auto* checkNow = new QPushButton(tr("Check for Updates Now"), updates);
  checkNow->setObjectName(QStringLiteral("updateCheckNow"));
  connect(checkNow, &QPushButton::clicked, this, &PreferencesDialog::checkForUpdatesRequested);
  uform->addRow(QString(), checkNow);
  tabs_->addTab(updates, tr("Updates"));
  if (settings_) {
    const UpdateSettings us = UpdateSettings::load(*settings_);
    updateCheck_->setChecked(us.checkAtStartup);
    updateServer_->setText(us.serverUrl);
    updateToken_->setText(us.token);
  }
  auto showUpdateStatus = [this] {
    const QString typed = updateServer_->text().trimmed();
    if (!typed.isEmpty() && normalizeServerUrl(typed).isEmpty()) {
      updateStatus_->setText(tr("That is not an http(s) address; the default server (%1) is used instead.")
                                 .arg(defaultUpdateServer()));
    } else if (!updateToken_->text().trimmed().isEmpty() && !tokenMayBeSentTo(QUrl(normalizeServerUrl(typed).isEmpty()
                                                                                       ? defaultUpdateServer()
                                                                                       : normalizeServerUrl(typed)))) {
      updateStatus_->setText(tr("The token is not sent to this server: it is on plain http beyond your own network. Use "
                                "https."));
    } else {
      updateStatus_->clear();
    }
    updateStatus_->setVisible(!updateStatus_->text().isEmpty());
  };
  showUpdateStatus();
  auto saveUpdates = [this, showUpdateStatus] {
    if (!settings_) {
      return;
    }
    UpdateSettings us = UpdateSettings::load(*settings_);
    us.checkAtStartup = updateCheck_->isChecked();
    us.serverUrl = updateServer_->text().trimmed();
    us.token = updateToken_->text().trimmed();
    us.save(*settings_);
    showUpdateStatus();
  };
  connect(updateCheck_, &QCheckBox::toggled, this, saveUpdates);
  connect(updateServer_, &QLineEdit::editingFinished, this, saveUpdates);
  connect(updateToken_, &QLineEdit::editingFinished, this, saveUpdates);

  // ---- Read Aloud ----
  if (init.readAloud && settings_) {
    speech_ = new SpeechForm(settings_, tabs_);
    connect(speech_, &SpeechForm::piperChanged, this, &PreferencesDialog::piperChanged);
    connect(speech_, &SpeechForm::speedChanged, this, &PreferencesDialog::speechSpeedChanged);
    tabs_->addTab(speech_, tr("Read Aloud"));
  }

  auto* layout = new QVBoxLayout(this);
  layout->addWidget(tabs_);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
  layout->addWidget(buttons);
}

void PreferencesDialog::showTab(Tab tab) { tabs_->setCurrentIndex(int(tab)); }
PreferencesDialog::Tab PreferencesDialog::currentTab() const { return Tab(tabs_->currentIndex()); }
void PreferencesDialog::setReaderSettings(const ReaderSettings& s) { appearance_->setSettings(s); }

int PreferencesDialog::rowFor(const QString& id) const {
  for (int r = 0; r < table_->rowCount(); ++r) {
    if (table_->item(r, 0)->data(Qt::UserRole).toString() == id) {
      return r;
    }
  }
  return -1;
}

void PreferencesDialog::fillShortcuts() {
  if (!registry_) {
    return;
  }
  filling_ = true;
  const QList<QAction*> actions = registry_->actions();
  table_->setRowCount(int(actions.size()));
  for (int r = 0; r < actions.size(); ++r) {
    QAction* a = actions.at(r);
    auto* name = new QTableWidgetItem(plainText(a));
    name->setData(Qt::UserRole, a->objectName());
    table_->setItem(r, 0, name);
    auto* edit = new QKeySequenceEdit(table_);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    edit->setMaximumSequenceLength(1);  // one key combination, not a chord
    edit->setClearButtonEnabled(true);
#endif
    edit->setProperty("actionId", a->objectName());
    table_->setCellWidget(r, 1, edit);
    connect(edit, &QKeySequenceEdit::editingFinished, this, [this, edit] {
      if (filling_) {
        return;
      }
      assignShortcut(edit->property("actionId").toString(), edit->keySequence());
    });
  }
  table_->resizeColumnToContents(1);
  for (int r = 0; r < table_->rowCount(); ++r) {
    refreshRow(r);
  }
  filling_ = false;
}

void PreferencesDialog::refreshRow(int row) {
  const QString id = table_->item(row, 0)->data(Qt::UserRole).toString();
  QAction* a = registry_->action(id);
  auto* edit = qobject_cast<QKeySequenceEdit*>(table_->cellWidget(row, 1));
  if (!a || !edit) {
    return;
  }
  const bool was = filling_;
  filling_ = true;
  edit->setKeySequence(a->shortcuts().isEmpty() ? QKeySequence() : a->shortcuts().first());
  filling_ = was;
  QFont f = table_->item(row, 0)->font();
  f.setBold(registry_->isCustomised(id));
  table_->item(row, 0)->setFont(f);
}

bool PreferencesDialog::assignShortcut(const QString& actionId, const QKeySequence& sequence) {
  const int row = rowFor(actionId);
  if (row < 0 || !registry_ || !settings_) {
    return false;
  }
  QString conflict;
  if (!registry_->setShortcut(*settings_, actionId, sequence, &conflict)) {
    const QAction* other = registry_->action(conflict);
    message_->setText(tr("%1 is already used by “%2”. Choose another shortcut.")
                          .arg(sequence.toString(QKeySequence::NativeText), other ? plainText(other) : conflict));
    refreshRow(row);  // back to what the action really has
    return false;
  }
  message_->clear();
  refreshRow(row);
  emit shortcutsChanged();
  return true;
}

}  // namespace zreader
