#include "MainWindow.hpp"

#include "AppIcon.hpp"
#include "AppearanceDialog.hpp"
#include "InfinitySpinner.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"
#include "Version.hpp"
#include "WatchFoldersDialog.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace zreader {

bool MainWindow::dialogsEnabled() { return !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS"); }

MainWindow::MainWindow(Options options, QWidget* parent)
    : QMainWindow(parent), library_(options.library), options_(options) {
  setAcceptDrops(true);
  setWindowIcon(appIcon());
  // Settings: next to the data when the data dir is overridden (tests, screenshots), else the user's config.
  if (qEnvironmentVariableIsSet("ZREADER_DATA_DIR")) {
    settings_ = std::make_unique<QSettings>(Library::defaultDataDir() + QStringLiteral("/settings.ini"),
                                            QSettings::IniFormat);
  } else {
    settings_ = std::make_unique<QSettings>();
  }
  readerSettings_ = ReaderSettings::load(*settings_);

  libraryOpened_ = library_.open(&libraryError_);
  if (!libraryOpened_) {
    setCentralWidget(new QLabel(tr("The library could not be opened:\n%1").arg(libraryError_), this));
    return;
  }
  service_ = std::make_unique<LibraryService>(options_.library);

  stack_ = new QStackedWidget(this);
  libraryWidget_ = new LibraryWidget(&library_, stack_);
  reader_ = new ReaderWidget(&library_, stack_);
  stack_->addWidget(libraryWidget_);
  stack_->addWidget(reader_);
  setCentralWidget(stack_);

  buildMenus();
  buildToolbars();
  buildStatusBar();

  connect(libraryWidget_, &LibraryWidget::openBookRequested, this, &MainWindow::openBook);
  connect(libraryWidget_, &LibraryWidget::statusMessage, this, [this](const QString& m) { showMessage(m); });
  connect(libraryWidget_, &LibraryWidget::libraryEdited, this, &MainWindow::updateCountLabel);

  connect(service_.get(), &LibraryService::busyChanged, this,
          [this](bool on, const QString& msg) { setBusy(QStringLiteral("library"), on, msg); });
  connect(service_.get(), &LibraryService::statusMessage, this, [this](const QString& m) {
    // The phase text ("Importing X…", then "Indexing X…") goes next to the spinner.
    if (isBusy()) {
      busyText_ = m;
      busyLabel_->setText(m);
    }
  });
  connect(service_.get(), &LibraryService::importFinished, this, &MainWindow::onImportFinished);
  connect(service_.get(), &LibraryService::scanFinished, this, &MainWindow::onScanFinished);
  connect(service_.get(), &LibraryService::libraryChanged, this, [this] {
    libraryWidget_->reload();
    updateCountLabel();
  });

  connect(reader_, &ReaderWidget::backRequested, this, &MainWindow::showLibrary);
  connect(reader_, &ReaderWidget::loadingChanged, this,
          [this](bool on, const QString& msg) { setBusy(QStringLiteral("reader"), on, msg); });
  connect(reader_, &ReaderWidget::statusMessage, this, [this](const QString& m) { showMessage(m); });
  connect(reader_, &ReaderWidget::openFailed, this, [this](const QString& m) {
    showMessage(m);
    showLibrary();
    if (dialogsEnabled()) {
      QMessageBox::warning(this, tr("Could not open the book"), m);
    }
  });
  connect(reader_, &ReaderWidget::positionChanged, this, [this](double) { progressLabel_->setText(reader_->positionText()); });
  connect(reader_, &ReaderWidget::pageInfoChanged, this, [this] { progressLabel_->setText(reader_->positionText()); });
  connect(reader_, &ReaderWidget::appearanceRequested, this, [this] {
    if (!appearance_) {
      appearance_ = new AppearanceDialog(readerSettings_, this);
      connect(appearance_, &AppearanceDialog::settingsChanged, this, &MainWindow::applyReaderSettings);
    } else {
      appearance_->setSettings(readerSettings_);
    }
    appearance_->show();
    appearance_->raise();
  });
  connect(reader_, &ReaderWidget::settingsChanged, this, [this](const ReaderSettings& s) {
    readerSettings_ = s;
    readerSettings_.save(*settings_);
    if (appearance_) {
      appearance_->setSettings(s);
    }
    syncPagedActions();
  });

  searchTimer_.setSingleShot(true);
  searchTimer_.setInterval(180);
  connect(&searchTimer_, &QTimer::timeout, this, [this] { libraryWidget_->setSearchText(searchBox_->text()); });

  loadSettings();
  showPage(false);
  updateCountLabel();
  updateWindowTitle();
  if (options_.startScanner) {
    service_->startScanning(options_.scanIntervalMs);
  }
}

MainWindow::~MainWindow() {
  if (service_) {
    service_->stopScanning();
  }
}

bool MainWindow::readerShown() const { return stack_ && stack_->currentWidget() == reader_; }

void MainWindow::buildMenus() {
  QMenu* file = menuBar()->addMenu(tr("&File"));
  importAction_ = file->addAction(tr("&Import ePubs…"));
  importAction_->setShortcut(QKeySequence::Open);
  connect(importAction_, &QAction::triggered, this, &MainWindow::importDialog);
  addWatchAction_ = file->addAction(tr("Add &watch folder…"));
  connect(addWatchAction_, &QAction::triggered, this, &MainWindow::addWatchFolder);
  watchFoldersAction_ = file->addAction(tr("Watch f&olders…"));
  connect(watchFoldersAction_, &QAction::triggered, this, &MainWindow::showWatchFolders);
  file->addSeparator();
  QAction* quit = file->addAction(tr("&Quit"));
  quit->setShortcut(QKeySequence::Quit);
  connect(quit, &QAction::triggered, this, &QWidget::close);

  QMenu* view = menuBar()->addMenu(tr("&View"));
  viewGroup_ = new QActionGroup(this);
  gridAction_ = view->addAction(tr("Cover &grid"));
  gridAction_->setCheckable(true);
  gridAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
  listAction_ = view->addAction(tr("&List"));
  listAction_->setCheckable(true);
  listAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
  viewGroup_->addAction(gridAction_);
  viewGroup_->addAction(listAction_);
  gridAction_->setChecked(true);
  connect(gridAction_, &QAction::triggered, this, [this] { setViewMode(LibraryWidget::ViewMode::Grid); });
  connect(listAction_, &QAction::triggered, this, [this] { setViewMode(LibraryWidget::ViewMode::List); });

  QMenu* themeMenu = view->addMenu(tr("&Theme"));
  themeGroup_ = new QActionGroup(this);
  for (const ReaderTheme& t : readerThemes()) {
    QAction* a = themeMenu->addAction(t.name);
    a->setCheckable(true);
    a->setData(t.id);
    themeGroup_->addAction(a);
    const QString id = t.id;
    connect(a, &QAction::triggered, this, [this, id] { setThemeId(id); });
  }
  view->addSeparator();
  pagedAction_ = view->addAction(tr("&Paged reading"));
  pagedAction_->setCheckable(true);
  pagedAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
  pagedAction_->setToolTip(tr("Turn pages instead of scrolling"));
  twoPageAction_ = view->addAction(tr("&Two pages side by side"));
  twoPageAction_->setCheckable(true);
  connect(pagedAction_, &QAction::triggered, this, [this](bool on) {
    ReaderSettings s = readerSettings_;
    s.paged = on;
    applyReaderSettings(s);
  });
  connect(twoPageAction_, &QAction::triggered, this, [this](bool on) {
    ReaderSettings s = readerSettings_;
    s.columns = on ? 2 : 1;
    applyReaderSettings(s);
  });
  view->addSeparator();

  QMenu* readerMenu = menuBar()->addMenu(tr("&Reader"));
  // The reader's own actions (also on its toolbar).
  readerActions_ = {reader_->backAction(),     reader_->previousAction(),     reader_->nextAction(),
                    reader_->contentsAction(), reader_->bookmarkAction(),     reader_->searchAction(),
                    reader_->findNextAction(), reader_->findPreviousAction(), reader_->appearanceAction(),
                    reader_->biggerTextAction(), reader_->smallerTextAction()};
  readerMenu->addAction(reader_->backAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->previousAction());
  readerMenu->addAction(reader_->nextAction());
  readerMenu->addAction(reader_->contentsAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->bookmarkAction());
  readerMenu->addAction(reader_->searchAction());
  readerMenu->addAction(reader_->findNextAction());
  readerMenu->addAction(reader_->findPreviousAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->appearanceAction());
  readerMenu->addAction(reader_->biggerTextAction());
  readerMenu->addAction(reader_->smallerTextAction());
  view->addAction(reader_->appearanceAction());

  QMenu* help = menuBar()->addMenu(tr("&Help"));
  QAction* about = help->addAction(tr("&About zreader"));
  connect(about, &QAction::triggered, this, &MainWindow::showAbout);
  QAction* aboutQt = help->addAction(tr("About &Qt"));
  connect(aboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

void MainWindow::buildToolbars() {
  libraryToolbar_ = addToolBar(tr("Library"));
  libraryToolbar_->setObjectName(QStringLiteral("libraryToolbar"));
  libraryToolbar_->setMovable(false);
  libraryToolbar_->addAction(importAction_);
  libraryToolbar_->addSeparator();
  searchBox_ = new QLineEdit(libraryToolbar_);
  searchBox_->setPlaceholderText(tr("Search title or author…"));
  searchBox_->setClearButtonEnabled(true);
  searchBox_->setMinimumWidth(260);
  searchBox_->setMaximumWidth(420);
  libraryToolbar_->addWidget(searchBox_);
  auto* spacer = new QWidget(libraryToolbar_);
  spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  libraryToolbar_->addWidget(spacer);
  libraryToolbar_->addWidget(new QLabel(tr("Sort: "), libraryToolbar_));
  sortCombo_ = new QComboBox(libraryToolbar_);
  sortCombo_->addItem(tr("Title"), int(SortField::Title));
  sortCombo_->addItem(tr("Author"), int(SortField::Author));
  sortCombo_->addItem(tr("Date added"), int(SortField::DateAdded));
  sortCombo_->addItem(tr("Last opened"), int(SortField::LastOpened));
  libraryToolbar_->addWidget(sortCombo_);
  orderButton_ = new QToolButton(libraryToolbar_);
  orderButton_->setText(QStringLiteral("↑"));
  orderButton_->setToolTip(tr("Ascending / descending"));
  libraryToolbar_->addWidget(orderButton_);
  libraryToolbar_->addSeparator();
  libraryToolbar_->addAction(gridAction_);
  libraryToolbar_->addAction(listAction_);

  findLibraryAction_ = new QAction(tr("Find in library"), this);
  findLibraryAction_->setShortcut(QKeySequence::Find);
  connect(findLibraryAction_, &QAction::triggered, this, [this] {
    searchBox_->setFocus();
    searchBox_->selectAll();
  });
  addAction(findLibraryAction_);

  connect(searchBox_, &QLineEdit::textChanged, this, [this] { searchTimer_.start(); });
  connect(sortCombo_, &QComboBox::currentIndexChanged, this, [this] { applySort(); });
  connect(orderButton_, &QToolButton::clicked, this, [this] {
    sortOrder_ = sortOrder_ == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder;
    orderButton_->setText(sortOrder_ == Qt::AscendingOrder ? QStringLiteral("↑") : QStringLiteral("↓"));
    applySort();
  });

  readerToolbar_ = addToolBar(tr("Reader"));
  readerToolbar_->setObjectName(QStringLiteral("readerToolbar"));
  readerToolbar_->setMovable(false);
  readerToolbar_->addAction(reader_->backAction());
  readerToolbar_->addSeparator();
  readerToolbar_->addAction(reader_->previousAction());
  readerToolbar_->addAction(reader_->nextAction());
  readerToolbar_->addSeparator();
  readerToolbar_->addAction(reader_->contentsAction());
  readerToolbar_->addAction(reader_->bookmarkAction());
  readerToolbar_->addAction(reader_->searchAction());
  readerToolbar_->addSeparator();
  readerToolbar_->addAction(reader_->smallerTextAction());
  readerToolbar_->addAction(reader_->biggerTextAction());
  readerToolbar_->addAction(reader_->appearanceAction());
}

void MainWindow::buildStatusBar() {
  busyLabel_ = new QLabel(statusBar());
  statusBar()->addPermanentWidget(busyLabel_);
  progressLabel_ = new QLabel(statusBar());
  statusBar()->addPermanentWidget(progressLabel_);
  countLabel_ = new QLabel(statusBar());
  statusBar()->addPermanentWidget(countLabel_);
  spinner_ = new InfinitySpinner(statusBar());
  spinner_->setScale(0.75);
  spinner_->setToolTip(tr("Shows when zreader is importing, indexing or loading a book"));
  statusBar()->addPermanentWidget(spinner_);
}

QString MainWindow::busyMessage() const { return busyText_; }

void MainWindow::setBusy(const QString& key, bool on, const QString& message) {
  if (on) {
    busy_.insert(key);
    if (!message.isEmpty()) {
      busyText_ = message;
      busyLabel_->setText(message);
    }
  } else {
    busy_.remove(key);
  }
  if (busy_.isEmpty()) {
    spinner_->stop();
    busyLabel_->clear();
    busyText_.clear();
    statusBar()->clearMessage();
  } else {
    spinner_->start();
  }
}

void MainWindow::showMessage(const QString& text, int ms) { statusBar()->showMessage(text, ms); }

void MainWindow::updateCountLabel() {
  const int n = library_.bookCount();
  countLabel_->setText(tr("%n book(s)", nullptr, n));
}

void MainWindow::updateWindowTitle() {
  if (readerShown() && reader_->hasBook()) {
    setWindowTitle(tr("%1 — zreader").arg(reader_->bookTitle()));
  } else {
    setWindowTitle(tr("zreader"));
  }
}

void MainWindow::showPage(bool readerPage) {
  stack_->setCurrentWidget(readerPage ? static_cast<QWidget*>(reader_) : libraryWidget_);
  libraryToolbar_->setVisible(!readerPage);
  readerToolbar_->setVisible(readerPage);
  importAction_->setEnabled(true);
  gridAction_->setEnabled(!readerPage);
  listAction_->setEnabled(!readerPage);
  findLibraryAction_->setEnabled(!readerPage);
  for (QAction* a : std::as_const(readerActions_)) {
    a->setEnabled(readerPage);
  }
  progressLabel_->setVisible(readerPage);
  if (!readerPage) {
    progressLabel_->clear();
  }
  updateWindowTitle();
  if (readerPage) {
    reader_->setFocus();
  } else {
    libraryWidget_->setFocus();
  }
}

void MainWindow::openBook(qint64 bookId) {
  if (!libraryOpened_) {
    return;
  }
  showPage(true);
  connect(reader_, &ReaderWidget::bookOpened, this, [this](qint64, const QString&) { updateWindowTitle(); },
          Qt::SingleShotConnection);
  reader_->openBook(bookId);
}

void MainWindow::showLibrary() {
  reader_->closeBook();
  showPage(false);
  libraryWidget_->reload();  // progress and the Continue Reading shelf may have changed
  updateCountLabel();
}

void MainWindow::setViewMode(LibraryWidget::ViewMode mode) {
  libraryWidget_->setViewMode(mode);
  (mode == LibraryWidget::ViewMode::Grid ? gridAction_ : listAction_)->setChecked(true);
  settings_->setValue(QStringLiteral("ui/viewMode"), mode == LibraryWidget::ViewMode::Grid ? QStringLiteral("grid")
                                                                                          : QStringLiteral("list"));
}

void MainWindow::setThemeId(const QString& id) {
  ReaderSettings s = readerSettings_;
  s.themeId = readerThemeById(id).id;
  applyReaderSettings(s);
}

void MainWindow::applyReaderSettings(const ReaderSettings& settings) {
  ReaderSettings s = settings;
  s.sanitize();
  readerSettings_ = s;
  const ReaderTheme& theme = readerThemeById(s.themeId);
  qApp->setPalette(paletteForTheme(theme));
  qApp->setStyleSheet(styleSheetForTheme(theme));
  spinner_->setTheme(theme.spinner);
  for (QAction* a : themeGroup_->actions()) {
    a->setChecked(a->data().toString() == theme.id);
  }
  reader_->setSettings(s);
  if (appearance_) {
    appearance_->setSettings(s);
  }
  syncPagedActions();
  s.save(*settings_);
}

void MainWindow::syncPagedActions() {
  if (!pagedAction_) {
    return;
  }
  QSignalBlocker b1(pagedAction_);
  QSignalBlocker b2(twoPageAction_);
  pagedAction_->setChecked(readerSettings_.paged);
  twoPageAction_->setChecked(readerSettings_.columns == 2);
  twoPageAction_->setEnabled(readerSettings_.paged);
  progressLabel_->setText(reader_->positionText());
}

void MainWindow::applySort() {
  const auto field = static_cast<SortField>(sortCombo_->currentData().toInt());
  libraryWidget_->setSort(field, sortOrder_);
  settings_->setValue(QStringLiteral("ui/sortField"), sortCombo_->currentData().toInt());
  settings_->setValue(QStringLiteral("ui/sortOrder"), int(sortOrder_));
}

void MainWindow::loadSettings() {
  restoreGeometry(settings_->value(QStringLiteral("window/geometry")).toByteArray());
  restoreState(settings_->value(QStringLiteral("window/state")).toByteArray());
  const bool list = settings_->value(QStringLiteral("ui/viewMode")).toString() == QLatin1String("list");
  libraryWidget_->setViewMode(list ? LibraryWidget::ViewMode::List : LibraryWidget::ViewMode::Grid);
  (list ? listAction_ : gridAction_)->setChecked(true);
  const int field = settings_->value(QStringLiteral("ui/sortField"), int(SortField::Title)).toInt();
  sortOrder_ = static_cast<Qt::SortOrder>(settings_->value(QStringLiteral("ui/sortOrder"), int(Qt::AscendingOrder)).toInt());
  {
    QSignalBlocker b(sortCombo_);
    sortCombo_->setCurrentIndex(std::max(0, sortCombo_->findData(field)));
  }
  orderButton_->setText(sortOrder_ == Qt::AscendingOrder ? QStringLiteral("↑") : QStringLiteral("↓"));
  applySort();
  applyReaderSettings(readerSettings_);
}

void MainWindow::saveSettings() {
  settings_->setValue(QStringLiteral("window/geometry"), saveGeometry());
  settings_->setValue(QStringLiteral("window/state"), saveState());
  settings_->setValue(QStringLiteral("ui/viewMode"),
                      libraryWidget_->viewMode() == LibraryWidget::ViewMode::Grid ? QStringLiteral("grid")
                                                                                  : QStringLiteral("list"));
  readerSettings_.save(*settings_);
  settings_->sync();
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (libraryOpened_) {
    reader_->closeBook();
    saveSettings();
  }
  QMainWindow::closeEvent(event);
}

// ---- import ----

void MainWindow::importDialog() {
  const QStringList files = QFileDialog::getOpenFileNames(this, tr("Import ePubs"), QString(),
                                                          tr("ePub books (*.epub);;All files (*)"));
  importPaths(files);
}

void MainWindow::importPaths(const QStringList& paths) {
  if (!libraryOpened_) {
    return;
  }
  QStringList files;
  for (const QString& p : paths) {
    const QFileInfo fi(p);
    if (fi.isDir()) {
      QDirIterator it(p, {QStringLiteral("*.epub"), QStringLiteral("*.EPUB")}, QDir::Files, QDirIterator::Subdirectories);
      while (it.hasNext()) {
        files.append(it.next());
      }
    } else if (fi.isFile() && fi.suffix().compare(QLatin1String("epub"), Qt::CaseInsensitive) == 0) {
      files.append(fi.absoluteFilePath());
    }
  }
  files.removeDuplicates();
  if (files.isEmpty()) {
    if (!paths.isEmpty()) {
      showMessage(tr("No .epub files to import."));
    }
    return;
  }
  service_->importFiles(files);
}

void MainWindow::onImportFinished(const ImportSummary& s) {
  QStringList parts;
  if (s.imported > 0) {
    parts << tr("%n imported", nullptr, s.imported);
  }
  if (s.duplicates > 0) {
    parts << tr("%n already in the library", nullptr, s.duplicates);
  }
  if (s.failed > 0) {
    parts << tr("%n failed", nullptr, s.failed);
  }
  showMessage(tr("Import finished: %1.").arg(parts.isEmpty() ? tr("nothing to do") : parts.join(QStringLiteral(", "))));
  if (s.failed > 0 && dialogsEnabled()) {
    QMessageBox::warning(this, tr("Some books could not be imported"), s.errors.join(QLatin1Char('\n')));
  }
}

void MainWindow::onScanFinished(const ScanReport& r) {
  if (r.imported > 0 || r.failed > 0) {
    showMessage(tr("Watch folders: %1 new, %2 failed.").arg(r.imported).arg(r.failed));
  } else if (!r.skippedFolders.isEmpty()) {
    showMessage(tr("Watch folders: skipped %1.").arg(r.skippedFolders.join(QStringLiteral("; "))));
  }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasUrls()) {
    for (const QUrl& u : event->mimeData()->urls()) {
      if (u.isLocalFile()) {
        event->acceptProposedAction();
        return;
      }
    }
  }
}

void MainWindow::dropEvent(QDropEvent* event) {
  QStringList paths;
  for (const QUrl& u : event->mimeData()->urls()) {
    if (u.isLocalFile()) {
      paths << u.toLocalFile();
    }
  }
  event->acceptProposedAction();
  importPaths(paths);
}

// ---- watch folders ----

void MainWindow::showWatchFolders() {
  WatchFoldersDialog dlg(&library_, service_.get(), this);
  connect(&dlg, &WatchFoldersDialog::foldersChanged, this, [this] { libraryWidget_->reload(); });
  dlg.exec();
}

void MainWindow::addWatchFolder() {
  const QString dir = QFileDialog::getExistingDirectory(this, tr("Add watch folder"), QString(),
                                                        QFileDialog::ShowDirsOnly | QFileDialog::ReadOnly);
  if (dir.isEmpty()) {
    return;
  }
  if (library_.addWatchFolder(dir) > 0) {
    showMessage(tr("Watching %1.").arg(dir));
    service_->scanNow();
  } else {
    showMessage(tr("Could not add the watch folder: %1").arg(library_.lastError()));
  }
}

// ---- about ----

void MainWindow::showAbout() {
  QDialog dlg(this);
  dlg.setWindowTitle(tr("About zreader"));
  dlg.setWindowIcon(appIcon());
  auto* l = new QVBoxLayout(&dlg);
  auto* iconLabel = new QLabel(&dlg);
  iconLabel->setObjectName(QStringLiteral("aboutIcon"));
  const qreal dpr = devicePixelRatioF();
  QPixmap iconPixmap = appIcon().pixmap(QSize(128, 128), dpr);
  iconLabel->setPixmap(iconPixmap);
  iconLabel->setAlignment(Qt::AlignCenter);
  l->addWidget(iconLabel, 0, Qt::AlignHCenter);
  auto* sp = new InfinitySpinner(&dlg);
  sp->setScale(3.0);
  sp->setTheme(readerThemeById(readerSettings_.themeId).spinner);
  sp->start();
  l->addWidget(sp, 0, Qt::AlignHCenter);
  auto* title = new QLabel(tr("<h2>zreader %1</h2>").arg(versionString()), &dlg);
  title->setAlignment(Qt::AlignCenter);
  l->addWidget(title);
  auto* text = new QLabel(tr("A native ePub reader and library.<br>Local only: no cloud, no telemetry.<br><br>"
                             "Library: %1<br><br>"
                             "<small>Equations: MathJax 3.2.2 (Apache-2.0; TeX font data under the SIL OFL 1.1), bundled.<br>"
                             "Built with Qt 6 and libzip. See THIRD_PARTY_NOTICES.md.</small>")
                              .arg(library_.dbPath().toHtmlEscaped()),
                          &dlg);
  text->setAlignment(Qt::AlignCenter);
  text->setTextInteractionFlags(Qt::TextSelectableByMouse);
  l->addWidget(text);
  auto* ok = new QPushButton(tr("OK"), &dlg);
  connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
  l->addWidget(ok, 0, Qt::AlignHCenter);
  if (dialogsEnabled()) {
    dlg.exec();
  }
}

}  // namespace zreader
