#include "MainWindow.hpp"

#include "AboutDialog.hpp"
#include "UpdateManager.hpp"
#include "AppIcon.hpp"
#include "AppearanceDialog.hpp"
#include "BuildInfo.hpp"
#include "InfinitySpinner.hpp"
#include "PreferencesDialog.hpp"
#include "SpeechForm.hpp"
#include "AnnotationsDialog.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"
#include "PdfReaderWidget.hpp"
#ifdef ZREADER_HAVE_AUDIO
#include "QtAudioOutput.hpp"
#include "SpeechEngine.hpp"
#include "SpeechSettings.hpp"
#endif
#include "Version.hpp"
#include "WatchFoldersDialog.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFormLayout>
#include <QLocale>
#include <QDialogButtonBox>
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
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QUrl>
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
  updates_ = new UpdateManager(settings_.get(), this);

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
  pdfReader_ = new PdfReaderWidget(&library_, stack_);
  stack_->addWidget(pdfReader_);
  setCentralWidget(stack_);

#ifdef ZREADER_HAVE_AUDIO
  auto* speech = new SpeechEngine(piperConfig(*settings_), new QtAudioOutput);
  // When Piper or the voice is missing, the page that says how to install them opens.
  connect(speech, &SpeechEngine::failed, this, [this, speech] {
    const PiperConfig& config = speech->server()->config();
    if (!QFileInfo(config.python).isExecutable() || !QFileInfo(config.voice).isFile()) {
      showPreferences(PreferencesDialog::ReadAloud);
    }
  });
  speech->setSpeed(settings_->value(QStringLiteral("speech/speed"), 1.0).toDouble());
  speech->setParent(this);  // one Piper for both readers
  reader_->setSpeechEngine(speech);
  pdfReader_->setSpeechEngine(speech);
  connect(pdfReader_, &PdfReaderWidget::speechSpeedChanged, this,
          [this](double speed) { settings_->setValue(QStringLiteral("speech/speed"), speed); });
  connect(reader_, &ReaderWidget::speechSpeedChanged, this,
          [this](double speed) { settings_->setValue(QStringLiteral("speech/speed"), speed); });
#endif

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
  connect(service_.get(), &LibraryService::indexRebuilt, this, [this](int n, const QString& error) {
    showMessage(n >= 0 ? tr("Search index rebuilt for %n book(s).", nullptr, n) : tr("Could not rebuild the search index: %1").arg(error));
  });
  connect(service_.get(), &LibraryService::libraryChanged, this, [this] {
    libraryWidget_->reload();
    updateCountLabel();
  });

  connect(reader_, &ReaderWidget::backRequested, this, &MainWindow::showLibrary);
  connect(pdfReader_, &PdfReaderWidget::backRequested, this, &MainWindow::showLibrary);
  connect(pdfReader_, &PdfReaderWidget::allAnnotationsRequested, this, &MainWindow::showAnnotations);
  connect(pdfReader_, &PdfReaderWidget::statusMessage, this, [this](const QString& m) { showMessage(m); });
  connect(pdfReader_, &PdfReaderWidget::positionChanged, this, [this] {
    if (pdfReaderShown()) {
      progressLabel_->setText(pdfReader_->positionText());
    }
  });
  connect(reader_, &ReaderWidget::allAnnotationsRequested, this, &MainWindow::showAnnotations);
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
    if (preferences_) {
      preferences_->setReaderSettings(s);
    }
    syncPagedActions();
  });

  searchTimer_.setSingleShot(true);
  searchTimer_.setInterval(180);
  connect(&searchTimer_, &QTimer::timeout, this, [this] { libraryWidget_->setSearchText(searchBox_->text()); });

  loadSettings();
  if (libraryWidget_->viewMode() == LibraryWidget::ViewMode::Shelf) {
    measureBooksForShelf();
  }
  showPage(false);
  updateCountLabel();
  updateWindowTitle();
  if (options_.startScanner && scanIntervalMs() > 0) {
    service_->startScanning(scanIntervalMs());
  }
}

MainWindow::~MainWindow() {
  if (service_) {
    service_->stopScanning();
  }
}

bool MainWindow::readerShown() const { return stack_ && stack_->currentWidget() == reader_; }
bool MainWindow::pdfReaderShown() const { return stack_ && stack_->currentWidget() == pdfReader_; }

QMenu* MainWindow::menu(const QString& objectName) const {
  return menuBar()->findChild<QMenu*>(objectName);
}

void MainWindow::buildMenus() {
  // On macOS the menu bar is the native one at the top of the screen; About, Preferences and Quit carry the
  // roles that make Qt move them into the application menu. Elsewhere it sits in the window.
  menuBar()->setNativeMenuBar(true);
  auto addMenu = [this](const QString& title, const QString& name) {
    QMenu* m = menuBar()->addMenu(title);
    m->setObjectName(name);
    return m;
  };

  // ---- File ----
  QMenu* file = addMenu(tr("&File"), QStringLiteral("fileMenu"));
  importAction_ = file->addAction(tr("Import &Books…"));
  importAction_->setShortcut(QKeySequence::Open);
  importAction_->setStatusTip(tr("Copy ePub and PDF files into the library"));
  connect(importAction_, &QAction::triggered, this, &MainWindow::importDialog);
  importFolderAction_ = file->addAction(tr("Import &Folder…"));
  importFolderAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
  importFolderAction_->setStatusTip(tr("Import every ePub and PDF in a folder, including sub-folders"));
  connect(importFolderAction_, &QAction::triggered, this, &MainWindow::importFolderDialog);
  file->addSeparator();
  addWatchAction_ = file->addAction(tr("Add &Watch Folder…"));
  connect(addWatchAction_, &QAction::triggered, this, &MainWindow::addWatchFolder);
  watchFoldersAction_ = file->addAction(tr("&Open Watch Folders…"));
  connect(watchFoldersAction_, &QAction::triggered, this, &MainWindow::showWatchFolders);
  file->addSeparator();
  preferencesAction_ = file->addAction(tr("&Preferences…"));
  preferencesAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
  preferencesAction_->setMenuRole(QAction::PreferencesRole);
  connect(preferencesAction_, &QAction::triggered, this, [this] { showPreferences(0); });
  file->addSeparator();
  quitAction_ = file->addAction(tr("&Quit"));
  quitAction_->setShortcut(QKeySequence::Quit);
  quitAction_->setMenuRole(QAction::QuitRole);
  connect(quitAction_, &QAction::triggered, this, &QWidget::close);

  // ---- Library ----
  QMenu* lib = addMenu(tr("&Library"), QStringLiteral("libraryMenu"));
  editMetadataAction_ = lib->addAction(tr("Edit &Metadata…"));
  editMetadataAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
  editMetadataAction_->setStatusTip(tr("Edit the title, authors, series, tags and cover of the selected books"));
  connect(editMetadataAction_, &QAction::triggered, this, &MainWindow::editSelectedMetadata);
  resetMetadataAction_ = lib->addAction(tr("Reset to Book's &Own Metadata…"));
  resetMetadataAction_->setStatusTip(tr("Put back what the selected books themselves say, undoing your edits"));
  connect(resetMetadataAction_, &QAction::triggered, this, [this] {
    libraryWidget_->resetMetadata(libraryWidget_->selectedBookIds(), true);
  });
  connect(lib, &QMenu::aboutToShow, this, [this] {
    bool any = false;
    for (qint64 id : libraryWidget_->selectedBookIds()) {
      const auto b = library_.book(id);
      any = any || (b && b->edited);
    }
    resetMetadataAction_->setEnabled(any && stack_->currentWidget() == libraryWidget_);
  });
  annotationsAction_ = lib->addAction(tr("&Bookmarks and Notes…"));
  annotationsAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
  annotationsAction_->setStatusTip(tr("Every bookmark, highlight and note, across all books"));
  connect(annotationsAction_, &QAction::triggered, this, &MainWindow::showAnnotations);
  lib->addSeparator();
  rescanAction_ = lib->addAction(tr("&Rescan Watch Folders Now"));
  rescanAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
  connect(rescanAction_, &QAction::triggered, this, &MainWindow::rescanNow);
  rebuildIndexAction_ = lib->addAction(tr("Rebuild Search &Index"));
  rebuildIndexAction_->setStatusTip(tr("Re-read every book and rebuild the title, author and full-text search index"));
  connect(rebuildIndexAction_, &QAction::triggered, this, &MainWindow::rebuildIndex);
  removeMissingAction_ = lib->addAction(tr("Remove &Missing Books…"));
  removeMissingAction_->setStatusTip(tr("Remove library entries whose file has disappeared"));
  connect(removeMissingAction_, &QAction::triggered, this, [this] { removeMissingBooks(true); });
  lib->addSeparator();
  showFolderAction_ = lib->addAction(tr("Show Library &Folder"));
  showFolderAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
  connect(showFolderAction_, &QAction::triggered, this, &MainWindow::showLibraryFolder);
  statisticsAction_ = lib->addAction(tr("Library &Statistics…"));
  connect(statisticsAction_, &QAction::triggered, this, &MainWindow::showStatistics);

  // ---- View ----
  QMenu* view = addMenu(tr("&View"), QStringLiteral("viewMenu"));
  viewGroup_ = new QActionGroup(this);
  gridAction_ = view->addAction(tr("Cover &Grid"));
  gridAction_->setCheckable(true);
  gridAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
  listAction_ = view->addAction(tr("&List"));
  listAction_->setCheckable(true);
  listAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
  shelfAction_ = view->addAction(tr("&Shelf"));
  shelfAction_->setCheckable(true);
  shelfAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
  shelfAction_->setToolTip(tr("Shelf: books as spines on wooden shelves"));
  viewGroup_->addAction(gridAction_);
  viewGroup_->addAction(listAction_);
  viewGroup_->addAction(shelfAction_);
  gridAction_->setChecked(true);
  connect(gridAction_, &QAction::triggered, this, [this] { setViewMode(LibraryWidget::ViewMode::Grid); });
  connect(listAction_, &QAction::triggered, this, [this] { setViewMode(LibraryWidget::ViewMode::List); });
  connect(shelfAction_, &QAction::triggered, this, [this] { setViewMode(LibraryWidget::ViewMode::Shelf); });
  shelfPropsAction_ = view->addAction(tr("Shelf &Props"));
  shelfPropsAction_->setCheckable(true);
  shelfPropsAction_->setChecked(true);
  shelfPropsAction_->setToolTip(tr("Show the bronze Atlas statue on a wide Shelf, and on an empty one"));
  connect(shelfPropsAction_, &QAction::toggled, this, [this](bool on) {
    libraryWidget_->setShelfProps(on);
    if (settings_) {
      settings_->setValue(QStringLiteral("ui/shelfProps"), on);
    }
  });

  QMenu* sortMenu = view->addMenu(tr("&Sort By"));
  sortMenu->setObjectName(QStringLiteral("sortMenu"));
  sortGroup_ = new QActionGroup(this);
  const std::pair<SortField, QString> fields[] = {{SortField::Title, tr("&Title")},
                                                  {SortField::Author, tr("&Author")},
                                                  {SortField::Series, tr("&Series")},
                                                  {SortField::DateAdded, tr("Date A&dded")},
                                                  {SortField::LastOpened, tr("Last &Opened")}};
  for (const auto& f : fields) {
    QAction* a = sortMenu->addAction(f.second);
    a->setCheckable(true);
    sortGroup_->addAction(a);
    sortActions_.insert(int(f.first), a);
    const int field = int(f.first);
    connect(a, &QAction::triggered, this, [this, field] {
      sortCombo_->setCurrentIndex(std::max(0, sortCombo_->findData(field)));
    });
  }
  sortMenu->addSeparator();
  orderGroup_ = new QActionGroup(this);
  ascendingAction_ = sortMenu->addAction(tr("A&scending"));
  descendingAction_ = sortMenu->addAction(tr("D&escending"));
  for (QAction* a : {ascendingAction_, descendingAction_}) {
    a->setCheckable(true);
    orderGroup_->addAction(a);
  }
  connect(ascendingAction_, &QAction::triggered, this, [this] {
    if (sortOrder_ != Qt::AscendingOrder) {
      orderButton_->click();
    }
  });
  connect(descendingAction_, &QAction::triggered, this, [this] {
    if (sortOrder_ != Qt::DescendingOrder) {
      orderButton_->click();
    }
  });

  QMenu* modeMenu = view->addMenu(tr("&Reading Mode"));
  modeMenu->setObjectName(QStringLiteral("readingModeMenu"));
  continuousAction_ = modeMenu->addAction(tr("&Continuous Scrolling"));
  continuousAction_->setCheckable(true);
  pagedAction_ = modeMenu->addAction(tr("&Paged"));
  pagedAction_->setCheckable(true);
  pagedAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
  pagedAction_->setToolTip(tr("Turn pages instead of scrolling"));
  twoPageAction_ = modeMenu->addAction(tr("&Two Pages Side by Side"));
  twoPageAction_->setCheckable(true);
  modeMenu->addSeparator();
  nextPageAction_ = modeMenu->addAction(tr("&Next Page"));
  nextPageAction_->setToolTip(tr("Turn to the next page (also Right, Down, Page Down, Space, a click in the right margin)"));
  previousPageAction_ = modeMenu->addAction(tr("Pre&vious Page"));
  previousPageAction_->setToolTip(tr("Turn back a page (also Left, Up, Page Up, Shift+Space, a click in the left margin)"));
  connect(nextPageAction_, &QAction::triggered, this, [this] { reader_->turnPage(+1); });
  connect(previousPageAction_, &QAction::triggered, this, [this] { reader_->turnPage(-1); });
  QMenu* turnMenu = modeMenu->addMenu(tr("Page T&urn"));
  turnMenu->setObjectName(QStringLiteral("pageTurnMenu"));
  auto* turnGroup = new QActionGroup(this);
  const std::pair<const char*, QString> turnStyles[] = {{"curl", tr("&Curl")}, {"slide", tr("&Slide")},
                                                        {"fade", tr("&Fade")}, {"none", tr("&None")}};
  for (const auto& st : turnStyles) {
    QAction* a = turnMenu->addAction(st.second);
    a->setCheckable(true);
    a->setData(QString::fromLatin1(st.first));
    turnGroup->addAction(a);
    turnStyleActions_.insert(QString::fromLatin1(st.first), a);
    connect(a, &QAction::triggered, this, [this, a] {
      ReaderSettings s = readerSettings_;
      s.turnStyle = a->data().toString();
      applyReaderSettings(s);
    });
  }
  connect(continuousAction_, &QAction::triggered, this, [this] {
    ReaderSettings s = readerSettings_;
    s.paged = false;
    applyReaderSettings(s);
  });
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

  QMenu* themeMenu = view->addMenu(tr("&Theme"));
  themeMenu->setObjectName(QStringLiteral("themeMenu"));
  themeGroup_ = new QActionGroup(this);
  for (const ReaderTheme& t : readerThemes()) {
    QAction* a = themeMenu->addAction(t.name);
    a->setCheckable(true);
    a->setData(t.id);
    themeGroup_->addAction(a);
    const QString id = t.id;
    connect(a, &QAction::triggered, this, [this, id] { setThemeId(id); });
  }

  QMenu* zoomMenu = view->addMenu(tr("&Zoom"));
  zoomMenu->setObjectName(QStringLiteral("zoomMenu"));
  zoomMenu->addAction(reader_->biggerTextAction());
  zoomMenu->addAction(reader_->smallerTextAction());
  zoomMenu->addAction(reader_->resetTextSizeAction());
  view->addSeparator();
  view->addAction(reader_->appearanceAction());

  // ---- Reader ----
  QMenu* readerMenu = addMenu(tr("&Reader"), QStringLiteral("readerMenu"));
  // The reader's own actions (also on its toolbar).
  readerActions_ = {reader_->backAction(),     reader_->previousAction(),     reader_->nextAction(),
                    reader_->contentsAction(), reader_->bookmarkAction(),     reader_->searchAction(),
                    reader_->findNextAction(), reader_->findPreviousAction(), reader_->appearanceAction(),
                    reader_->biggerTextAction(), reader_->smallerTextAction(), reader_->resetTextSizeAction(),
                    reader_->highlightAction(), reader_->addNoteAction(), reader_->exportAnnotationsAction(),
                    reader_->bookmarksPanelAction(), reader_->highlightsPanelAction(),
                    // Stop, previous and next sentence are not here: they are enabled only while reading.
                    reader_->readAloudAction(), reader_->fasterAction(), reader_->slowerAction()};
  readerMenu->addAction(reader_->backAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->previousAction());
  readerMenu->addAction(reader_->nextAction());
  readerMenu->addAction(reader_->contentsAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->bookmarkAction());
  readerMenu->addAction(reader_->bookmarksPanelAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->highlightAction());
  readerMenu->addMenu(reader_->highlightMenu());
  readerMenu->addAction(reader_->addNoteAction());
  readerMenu->addAction(reader_->highlightsPanelAction());
  readerMenu->addAction(reader_->exportAnnotationsAction());
  readerMenu->addSeparator();
  readerMenu->addAction(reader_->searchAction());
  readerMenu->addAction(reader_->findNextAction());
  readerMenu->addAction(reader_->findPreviousAction());
  readerMenu->addSeparator();
  readerMenu->addMenu(reader_->readAloudMenu());
  readerMenu_ = readerMenu;  // showPageFor puts the PDF reader's Read aloud here while a PDF is open

  // ---- Help ----
  // Check for Updates asks the release server named in Preferences > Updates (and nothing else); no telemetry.
  QMenu* help = addMenu(tr("&Help"), QStringLiteral("helpMenu"));
  aboutAction_ = help->addAction(tr("&About zreader"));
  aboutAction_->setMenuRole(QAction::AboutRole);
  connect(aboutAction_, &QAction::triggered, this, &MainWindow::showAbout);
  checkUpdatesAction_ = help->addAction(tr("Check for &Updates…"));
  checkUpdatesAction_->setMenuRole(QAction::NoRole);
  connect(checkUpdatesAction_, &QAction::triggered, this, [this] { updates_->checkNow(); });
  shortcutsHelpAction_ = help->addAction(tr("&Keyboard Shortcuts…"));
  shortcutsHelpAction_->setMenuRole(QAction::NoRole);
  connect(shortcutsHelpAction_, &QAction::triggered, this, [this] { showPreferences(PreferencesDialog::Shortcuts); });
  QAction* aboutQt = help->addAction(tr("About &Qt"));
  aboutQt->setMenuRole(QAction::AboutQtRole);
  connect(aboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

void MainWindow::buildToolbars() {
  libraryToolbar_ = addToolBar(tr("Library"));
  libraryToolbar_->setObjectName(QStringLiteral("libraryToolbar"));
  libraryToolbar_->setMovable(false);
  libraryToolbar_->addAction(importAction_);
  libraryToolbar_->addSeparator();
  searchBox_ = new QLineEdit(libraryToolbar_);
  searchBox_->setPlaceholderText(tr("Search title, author or series…"));
  searchBox_->setClearButtonEnabled(true);
  searchBox_->setMinimumWidth(260);
  searchBox_->setMaximumWidth(420);
  libraryToolbar_->addWidget(searchBox_);
  // Next to the search box, not at the end, so a narrow window never hides it. Shown only when there is an update.
  updateAction_ = new QAction(this);
  updateAction_->setObjectName(QStringLiteral("updateAction"));
  updateAction_->setToolTip(tr("Install the new version of zreader"));
  QFont bold = font();
  bold.setBold(true);
  updateAction_->setFont(bold);
  connect(updateAction_, &QAction::triggered, this, [this] { updates_->showUpdate(); });
  const auto refresh = [this] {
    updateAction_->setText(updates_->buttonText());
    updateAction_->setVisible(!updateAction_->text().isEmpty());
  };
  connect(updates_, &UpdateManager::buttonChanged, this, refresh);
  refresh();
  libraryToolbar_->addAction(updateAction_);
  auto* spacer = new QWidget(libraryToolbar_);
  spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  libraryToolbar_->addWidget(spacer);
  libraryToolbar_->addWidget(new QLabel(tr("Sort: "), libraryToolbar_));
  sortCombo_ = new QComboBox(libraryToolbar_);
  sortCombo_->addItem(tr("Title"), int(SortField::Title));
  sortCombo_->addItem(tr("Author"), int(SortField::Author));
  sortCombo_->addItem(tr("Series"), int(SortField::Series));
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
  libraryToolbar_->addAction(shelfAction_);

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
  readerToolbar_->addAction(reader_->highlightAction());
  readerToolbar_->addAction(reader_->searchAction());
  readerToolbar_->addSeparator();
  readerToolbar_->addAction(reader_->readAloudAction());
  readerToolbar_->addAction(reader_->stopReadingAction());
  readerToolbar_->addSeparator();
  readerToolbar_->addAction(reader_->smallerTextAction());
  readerToolbar_->addAction(reader_->biggerTextAction());
  readerToolbar_->addAction(reader_->appearanceAction());
  readerToolbar_->addAction(updateAction_);
  for (QToolBar* bar : {libraryToolbar_, readerToolbar_}) {  // filled, so it reads as a button and not as a label
    if (QWidget* button = bar->widgetForAction(updateAction_)) {
      button->setCursor(Qt::PointingHandCursor);
      button->setStyleSheet(QStringLiteral(
          "QToolButton { background: palette(highlight); color: palette(highlighted-text); border: none; border-radius: 4px; "
          "margin-left: 8px; padding: 4px 12px; } QToolButton:pressed { padding-top: 5px; padding-bottom: 3px; }"));
    }
  }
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
    setWindowTitle(buildWindowTitle(reader_->bookTitle()));
  } else if (pdfReaderShown() && pdfReader_->hasBook()) {
    setWindowTitle(buildWindowTitle(pdfReader_->bookTitle()));
  } else {
    setWindowTitle(buildWindowTitle());
  }
}

void MainWindow::showPage(bool readerPage) { showPageFor(readerPage, false); }

void MainWindow::showPageFor(bool anyReader, bool pdf) {
  const bool readerPage = anyReader && !pdf;  // the ePub reader's actions and toolbar
  stack_->setCurrentWidget(pdf ? static_cast<QWidget*>(pdfReader_)
                               : readerPage ? static_cast<QWidget*>(reader_) : libraryWidget_);
  libraryToolbar_->setVisible(!anyReader);
  readerToolbar_->setVisible(readerPage);
  importAction_->setEnabled(true);
  gridAction_->setEnabled(!readerPage);
  listAction_->setEnabled(!readerPage);
  shelfAction_->setEnabled(!readerPage);
  shelfPropsAction_->setEnabled(!readerPage);
  findLibraryAction_->setEnabled(!readerPage);
  editMetadataAction_->setEnabled(!readerPage);
  sortGroup_->setEnabled(!readerPage);
  orderGroup_->setEnabled(!readerPage);
  for (QAction* a : std::as_const(readerActions_)) {
    a->setEnabled(readerPage);
  }
  // Each reader has its own Read aloud actions; the menu carries those of the one on screen.
  readerMenu_->removeAction(reader_->readAloudMenu()->menuAction());
  readerMenu_->removeAction(pdfReader_->readAloudMenu()->menuAction());
  readerMenu_->addMenu(pdf ? pdfReader_->readAloudMenu() : reader_->readAloudMenu());
  gridAction_->setEnabled(!anyReader);
  listAction_->setEnabled(!anyReader);
  shelfAction_->setEnabled(!anyReader);
  shelfPropsAction_->setEnabled(!anyReader);
  findLibraryAction_->setEnabled(!anyReader);
  editMetadataAction_->setEnabled(!anyReader);
  sortGroup_->setEnabled(!anyReader);
  orderGroup_->setEnabled(!anyReader);
  progressLabel_->setVisible(anyReader);
  if (!anyReader) {
    progressLabel_->clear();
  }
  updateWindowTitle();
  if (pdf) {
    pdfReader_->setFocus();
  } else if (readerPage) {
    reader_->setFocus();
  } else {
    libraryWidget_->setFocus();
  }
}

void MainWindow::openBook(qint64 bookId) {
  if (!libraryOpened_) {
    return;
  }
  const std::optional<BookRecord> rec = library_.book(bookId);
  if (!rec) {
    return;
  }
  QString format = rec->hasFormat(QStringLiteral("epub")) ? QStringLiteral("epub") : QStringLiteral("pdf");
  if (rec->hasFormat(QStringLiteral("epub")) && rec->hasFormat(QStringLiteral("pdf"))) {
    // One book, two files: ask. Without dialogs, the format read most recently (else the ePub).
    const std::optional<PdfState> pdfState = library_.pdfState(bookId);
    const std::optional<ReadingState> epubState = library_.readingState(bookId);
    const bool pdfLast = pdfState && (!epubState || pdfState->updatedAt > epubState->updatedAt);
    format = pdfLast ? QStringLiteral("pdf") : QStringLiteral("epub");
    if (dialogsEnabled()) {
      QMessageBox box(QMessageBox::Question, tr("Open %1").arg(rec->title),
                      tr("This book is in your library as an ePub and as a PDF. Which would you like to read?"),
                      QMessageBox::Cancel, this);
      QPushButton* epub = box.addButton(tr("ePub (reflowing text)"), QMessageBox::AcceptRole);
      QPushButton* pdf = box.addButton(tr("PDF (original pages)"), QMessageBox::AcceptRole);
      box.setDefaultButton(pdfLast ? pdf : epub);
      box.exec();
      if (box.clickedButton() == epub) {
        format = QStringLiteral("epub");
      } else if (box.clickedButton() == pdf) {
        format = QStringLiteral("pdf");
      } else {
        return;
      }
    }
  }
  openBookAs(bookId, format);
}

void MainWindow::openBookAs(qint64 bookId, const QString& format) {
  if (!libraryOpened_) {
    return;
  }
  if (format == QLatin1String("pdf")) {
    reader_->closeBook();
    QString error;
    pdfReader_->setThemeId(readerSettings_.themeId);
    if (!pdfReader_->openBook(bookId, &error)) {
      showMessage(error);
      if (dialogsEnabled()) {
        QMessageBox::warning(this, tr("Could not open the book"), error);
      }
      return;
    }
    showPageFor(true, true);
    progressLabel_->setText(pdfReader_->positionText());
    return;
  }
  pdfReader_->closeBook();
  showPage(true);
  connect(reader_, &ReaderWidget::bookOpened, this, [this](qint64, const QString&) { updateWindowTitle(); },
          Qt::SingleShotConnection);
  reader_->openBook(bookId);
}

void MainWindow::showLibrary() {
  reader_->closeBook();
  pdfReader_->closeBook();
  showPage(false);
  libraryWidget_->reload();  // progress and the Continue Reading shelf may have changed
  updateCountLabel();
}

QAction* MainWindow::actionForViewMode(LibraryWidget::ViewMode mode) const {
  switch (mode) {
    case LibraryWidget::ViewMode::List:
      return listAction_;
    case LibraryWidget::ViewMode::Shelf:
      return shelfAction_;
    case LibraryWidget::ViewMode::Grid:
      break;
  }
  return gridAction_;
}

QString MainWindow::viewModeKey(LibraryWidget::ViewMode mode) {
  switch (mode) {
    case LibraryWidget::ViewMode::List:
      return QStringLiteral("list");
    case LibraryWidget::ViewMode::Shelf:
      return QStringLiteral("shelf");
    case LibraryWidget::ViewMode::Grid:
      break;
  }
  return QStringLiteral("grid");
}

void MainWindow::measureBooksForShelf() {
  // Books imported before schema 4 have no word count: measure them once, in the background.
  if (!wordCountsRequested_ && service_ && library_.isOpen() && library_.booksWithoutWordCount() > 0) {
    wordCountsRequested_ = true;
    service_->backfillWordCounts();
  }
}

void MainWindow::setViewMode(LibraryWidget::ViewMode mode) {
  libraryWidget_->setViewMode(mode);
  if (mode == LibraryWidget::ViewMode::Shelf) {
    measureBooksForShelf();
  }
  actionForViewMode(mode)->setChecked(true);
  settings_->setValue(QStringLiteral("ui/viewMode"), viewModeKey(mode));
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
  libraryWidget_->setThemeId(theme.id);
  for (QAction* a : themeGroup_->actions()) {
    a->setChecked(a->data().toString() == theme.id);
  }
  reader_->setSettings(s);
  pdfReader_->setThemeId(theme.id);
  if (appearance_) {
    appearance_->setSettings(s);
  }
  if (preferences_) {
    preferences_->setReaderSettings(s);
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
  QSignalBlocker b3(continuousAction_);
  continuousAction_->setChecked(!readerSettings_.paged);
  pagedAction_->setChecked(readerSettings_.paged);
  twoPageAction_->setChecked(readerSettings_.columns == 2);
  twoPageAction_->setEnabled(readerSettings_.paged);
  nextPageAction_->setEnabled(readerSettings_.paged);
  previousPageAction_->setEnabled(readerSettings_.paged);
  for (auto it = turnStyleActions_.constBegin(); it != turnStyleActions_.constEnd(); ++it) {
    QSignalBlocker b(it.value());
    it.value()->setChecked(it.key() == readerSettings_.turnStyle);
    it.value()->setEnabled(readerSettings_.paged);
  }
  progressLabel_->setText(pdfReaderShown() ? pdfReader_->positionText() : reader_->positionText());
}

void MainWindow::applySort() {
  const auto field = static_cast<SortField>(sortCombo_->currentData().toInt());
  libraryWidget_->setSort(field, sortOrder_);
  settings_->setValue(QStringLiteral("ui/sortField"), sortCombo_->currentData().toInt());
  settings_->setValue(QStringLiteral("ui/sortOrder"), int(sortOrder_));
  syncSortActions();
}

void MainWindow::syncSortActions() {
  if (!ascendingAction_) {
    return;
  }
  const int field = sortCombo_->currentData().toInt();
  for (auto it = sortActions_.cbegin(); it != sortActions_.cend(); ++it) {
    QSignalBlocker b(it.value());
    it.value()->setChecked(it.key() == field);
  }
  QSignalBlocker b1(ascendingAction_);
  QSignalBlocker b2(descendingAction_);
  ascendingAction_->setChecked(sortOrder_ == Qt::AscendingOrder);
  descendingAction_->setChecked(sortOrder_ == Qt::DescendingOrder);
}

void MainWindow::loadSettings() {
  registerShortcuts();
  shortcuts_.load(*settings_);
  restoreGeometry(settings_->value(QStringLiteral("window/geometry")).toByteArray());
  restoreState(settings_->value(QStringLiteral("window/state")).toByteArray());
  const QString savedMode = settings_->value(QStringLiteral("ui/viewMode")).toString();
  const auto mode = savedMode == QLatin1String("list")    ? LibraryWidget::ViewMode::List
                    : savedMode == QLatin1String("shelf") ? LibraryWidget::ViewMode::Shelf
                                                          : LibraryWidget::ViewMode::Grid;
  libraryWidget_->setViewMode(mode);
  actionForViewMode(mode)->setChecked(true);
  shelfPropsAction_->setChecked(settings_->value(QStringLiteral("ui/shelfProps"), true).toBool());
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
  settings_->setValue(QStringLiteral("ui/viewMode"), viewModeKey(libraryWidget_->viewMode()));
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
  const QStringList files = QFileDialog::getOpenFileNames(this, tr("Import Books"), QString(),
                                                          tr("Books (*.epub *.pdf);;ePub books (*.epub);;PDF documents (*.pdf);;All files (*)"));
  importPaths(files);
}

void MainWindow::importPaths(const QStringList& paths) {
  importFiles(paths, false);
}

void MainWindow::importAndOpen(const QStringList& paths) {
  importFiles(paths, true);
}

void MainWindow::importFiles(const QStringList& paths, bool openFirst) {
  if (!libraryOpened_) {
    return;
  }
  QStringList files;
  for (const QString& p : paths) {
    const QFileInfo fi(p);
    if (fi.isDir()) {
      QDirIterator it(p, {QStringLiteral("*.epub"), QStringLiteral("*.EPUB"), QStringLiteral("*.pdf"), QStringLiteral("*.PDF")}, QDir::Files, QDirIterator::Subdirectories);
      while (it.hasNext()) {
        files.append(it.next());
      }
    } else if (fi.isFile() && (fi.suffix().compare(QLatin1String("epub"), Qt::CaseInsensitive) == 0 ||
                                fi.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0)) {
      files.append(fi.absoluteFilePath());
    }
  }
  files.removeDuplicates();
  if (files.isEmpty()) {
    if (!paths.isEmpty()) {
      showMessage(tr("No .epub or .pdf files to import."));
    }
    return;
  }
  openAfterImport_.append(openFirst);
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
  if (!openAfterImport_.isEmpty() && openAfterImport_.takeFirst() && !s.bookIds.isEmpty()) {
    openBook(s.bookIds.first());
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

// ---- Library menu ----

int MainWindow::scanIntervalMs() const {
  if (settings_->contains(QStringLiteral("library/scanMinutes"))) {
    return std::max(0, settings_->value(QStringLiteral("library/scanMinutes")).toInt()) * 60 * 1000;
  }
  return options_.scanIntervalMs;
}

int MainWindow::scanMinutes() const {
  if (settings_->contains(QStringLiteral("library/scanMinutes"))) {
    return std::max(0, settings_->value(QStringLiteral("library/scanMinutes")).toInt());
  }
  return std::max(1, int((options_.scanIntervalMs + 30000) / 60000));
}

void MainWindow::setScanMinutes(int minutes) {
  minutes = std::clamp(minutes, 0, 24 * 60);
  settings_->setValue(QStringLiteral("library/scanMinutes"), minutes);
  if (!options_.startScanner) {
    return;
  }
  service_->stopScanning();
  if (minutes > 0) {
    service_->startScanning(minutes * 60 * 1000);
  }
}

void MainWindow::rescanNow() {
  if (!libraryOpened_) {
    return;
  }
  showMessage(tr("Rescanning watch folders…"));
  service_->scanNow();
}

void MainWindow::rebuildIndex() {
  if (!libraryOpened_) {
    return;
  }
  service_->rebuildIndex();
}

int MainWindow::removeMissingBooks(bool askConfirmation) {
  if (!libraryOpened_) {
    return 0;
  }
  library_.refreshMissing();
  QList<BookRecord> missing;
  for (const BookRecord& b : library_.listBooks()) {
    if (b.missing) {
      missing.append(b);
    }
  }
  if (missing.isEmpty()) {
    showMessage(tr("No books are missing."));
    return 0;
  }
  if (askConfirmation && dialogsEnabled()) {
    QStringList names;
    for (int i = 0; i < missing.size() && i < 8; ++i) {
      names << QStringLiteral("• ") + missing.at(i).title;
    }
    if (missing.size() > 8) {
      names << tr("… and %n more", nullptr, int(missing.size() - 8));
    }
    const auto answer = QMessageBox::question(
        this, tr("Remove missing books"),
        tr("These %n book(s) are in the library but their file has disappeared:\n\n%1\n\nRemove them from the "
           "library? Their bookmarks and reading positions go with them.",
           nullptr, int(missing.size()))
            .arg(names.join(QLatin1Char('\n'))),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) {
      return 0;
    }
  }
  const int removed = library_.removeMissingBooks();
  libraryWidget_->reload();
  updateCountLabel();
  showMessage(tr("Removed %n missing book(s) from the library.", nullptr, removed));
  return removed;
}

QString MainWindow::libraryFolderPath() const { return QFileInfo(library_.dbPath()).absolutePath(); }

void MainWindow::editSelectedMetadata() {
  const QList<qint64> ids = libraryWidget_->selectedBookIds();
  if (ids.isEmpty()) {
    showMessage(tr("Select one or more books first."));
    return;
  }
  libraryWidget_->editMetadata(ids);
}

void MainWindow::showLibraryFolder() {
  const QString path = libraryFolderPath();
  if (!dialogsEnabled()) {
    showMessage(tr("Library folder: %1").arg(path));  // headless runs do not launch a file manager
    return;
  }
  if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
    showMessage(tr("Could not open %1.").arg(path));
  }
}

QDialog* MainWindow::buildStatisticsDialog() {
  const LibraryStats st = library_.statistics();
  auto* dlg = new QDialog(this);
  dlg->setObjectName(QStringLiteral("statisticsDialog"));
  dlg->setWindowTitle(tr("Library Statistics"));
  auto* form = new QFormLayout;
  auto row = [&](const QString& label, const QString& value, const QString& name) {
    auto* l = new QLabel(value, dlg);
    l->setObjectName(name);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(label, l);
  };
  const QLocale loc;
  row(tr("Books"), loc.toString(st.books), QStringLiteral("statBooks"));
  row(tr("Missing files"), loc.toString(st.missing), QStringLiteral("statMissing"));
  row(tr("In progress"), loc.toString(st.inProgress), QStringLiteral("statInProgress"));
  row(tr("Finished"), loc.toString(st.finished), QStringLiteral("statFinished"));
  row(tr("Authors"), loc.toString(st.authors), QStringLiteral("statAuthors"));
  row(tr("Tags"), loc.toString(st.tags), QStringLiteral("statTags"));
  row(tr("Shelves"), loc.toString(st.shelves), QStringLiteral("statShelves"));
  row(tr("Bookmarks"), loc.toString(st.bookmarks), QStringLiteral("statBookmarks"));
  row(tr("Watch folders"), loc.toString(st.watchFolders), QStringLiteral("statWatchFolders"));
  row(tr("Size of the book copies"), loc.formattedDataSize(st.booksBytes), QStringLiteral("statBooksSize"));
  row(tr("Text search index"), tr("%n paragraph block(s)", nullptr, int(st.indexedChunks)), QStringLiteral("statIndex"));
  row(tr("Database size"), loc.formattedDataSize(st.databaseBytes), QStringLiteral("statDbSize"));
  row(tr("Database version"), QString::number(st.schemaVersion), QStringLiteral("statSchema"));
  row(tr("Location"), libraryFolderPath(), QStringLiteral("statLocation"));
  auto* layout = new QVBoxLayout(dlg);
  layout->addLayout(form);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
  connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::accept);
  layout->addWidget(buttons);
  return dlg;
}

void MainWindow::showStatistics() {
  if (!libraryOpened_) {
    return;
  }
  QDialog* dlg = buildStatisticsDialog();
  if (dialogsEnabled()) {
    dlg->exec();
  }
  dlg->deleteLater();
}

void MainWindow::importFolderDialog() {
  const QString dir = QFileDialog::getExistingDirectory(this, tr("Import Folder"), QString(),
                                                        QFileDialog::ShowDirsOnly | QFileDialog::ReadOnly);
  if (!dir.isEmpty()) {
    importPaths({dir});
  }
}

void MainWindow::showPreferences(int tab) {
  if (!libraryOpened_) {
    return;
  }
  if (!preferences_) {
    PreferencesDialog::Init init;
    init.reader = readerSettings_;
    init.dataDir = libraryFolderPath();
    init.booksDir = library_.booksDir();
    init.settingsPath = settings_->fileName();
    init.scanMinutes = scanMinutes();
    init.settings = settings_.get();
    init.shortcuts = &shortcuts_;
    init.readAloud = reader_->speechEngine() != nullptr;
    preferences_ = new PreferencesDialog(init, this);
#ifdef ZREADER_HAVE_AUDIO
    connect(preferences_, &PreferencesDialog::piperChanged, this, [this] {
      reader_->stopReading();
      pdfReader_->stopReading();
      reader_->speechEngine()->setConfig(piperConfig(*settings_));
    });
    connect(preferences_, &PreferencesDialog::speechSpeedChanged, this,
            [this](double speed) { reader_->speechEngine()->setSpeed(speed); });
    const auto show = [this](double speed) { preferences_->speech()->setSpeed(speed); };
    connect(reader_, &ReaderWidget::speechSpeedChanged, preferences_, show);
    connect(pdfReader_, &PdfReaderWidget::speechSpeedChanged, preferences_, show);
#endif
    connect(preferences_, &PreferencesDialog::readerSettingsChanged, this, &MainWindow::applyReaderSettings);
    connect(preferences_, &PreferencesDialog::scanMinutesChanged, this, &MainWindow::setScanMinutes);
    connect(preferences_, &PreferencesDialog::watchFoldersRequested, this, &MainWindow::showWatchFolders);
    connect(preferences_, &PreferencesDialog::showLibraryFolderRequested, this, &MainWindow::showLibraryFolder);
    connect(preferences_, &PreferencesDialog::checkForUpdatesRequested, this, [this] { updates_->checkNow(); });
  } else {
    preferences_->setReaderSettings(readerSettings_);
  }
  preferences_->showTab(PreferencesDialog::Tab(tab));
  preferences_->show();
  preferences_->raise();
}

void MainWindow::registerShortcuts() {
  const ShortcutScope G = ShortcutScope::Global, L = ShortcutScope::Library, R = ShortcutScope::Reader;
  shortcuts_.add(importAction_, QStringLiteral("file.import"), G);
  shortcuts_.add(importFolderAction_, QStringLiteral("file.importFolder"), G);
  shortcuts_.add(addWatchAction_, QStringLiteral("file.addWatchFolder"), G);
  shortcuts_.add(watchFoldersAction_, QStringLiteral("file.watchFolders"), G);
  shortcuts_.add(preferencesAction_, QStringLiteral("file.preferences"), G);
  shortcuts_.add(quitAction_, QStringLiteral("file.quit"), G);
  shortcuts_.add(rescanAction_, QStringLiteral("library.rescan"), G);
  shortcuts_.add(rebuildIndexAction_, QStringLiteral("library.rebuildIndex"), G);
  shortcuts_.add(removeMissingAction_, QStringLiteral("library.removeMissing"), G);
  shortcuts_.add(showFolderAction_, QStringLiteral("library.showFolder"), G);
  shortcuts_.add(statisticsAction_, QStringLiteral("library.statistics"), G);
  shortcuts_.add(editMetadataAction_, QStringLiteral("library.editMetadata"), L);
  shortcuts_.add(findLibraryAction_, QStringLiteral("library.find"), L);
  shortcuts_.add(gridAction_, QStringLiteral("view.grid"), L);
  shortcuts_.add(listAction_, QStringLiteral("view.list"), L);
  shortcuts_.add(shelfAction_, QStringLiteral("view.shelf"), L);
  shortcuts_.add(continuousAction_, QStringLiteral("view.continuous"), G);
  shortcuts_.add(pagedAction_, QStringLiteral("view.paged"), G);
  shortcuts_.add(twoPageAction_, QStringLiteral("view.twoPages"), G);
  shortcuts_.add(nextPageAction_, QStringLiteral("reader.nextPage"), R);
  shortcuts_.add(previousPageAction_, QStringLiteral("reader.previousPage"), R);
  shortcuts_.add(reader_->backAction(), QStringLiteral("reader.back"), R);
  shortcuts_.add(reader_->previousAction(), QStringLiteral("reader.previousChapter"), R);
  shortcuts_.add(reader_->nextAction(), QStringLiteral("reader.nextChapter"), R);
  shortcuts_.add(reader_->contentsAction(), QStringLiteral("reader.contents"), R);
  shortcuts_.add(reader_->bookmarkAction(), QStringLiteral("reader.bookmark"), R);
  shortcuts_.add(reader_->highlightAction(), QStringLiteral("reader.highlight"), R);
  shortcuts_.add(reader_->addNoteAction(), QStringLiteral("reader.addNote"), R);
  shortcuts_.add(reader_->bookmarksPanelAction(), QStringLiteral("reader.bookmarksPanel"), R);
  shortcuts_.add(reader_->highlightsPanelAction(), QStringLiteral("reader.highlightsPanel"), R);
  shortcuts_.add(annotationsAction_, QStringLiteral("library.annotations"), G);
  shortcuts_.add(reader_->searchAction(), QStringLiteral("reader.search"), R);
  shortcuts_.add(reader_->findNextAction(), QStringLiteral("reader.findNext"), R);
  shortcuts_.add(reader_->findPreviousAction(), QStringLiteral("reader.findPrevious"), R);
  shortcuts_.add(reader_->appearanceAction(), QStringLiteral("reader.appearance"), R);
  shortcuts_.add(reader_->biggerTextAction(), QStringLiteral("reader.biggerText"), R);
  shortcuts_.add(reader_->smallerTextAction(), QStringLiteral("reader.smallerText"), R);
  shortcuts_.add(reader_->resetTextSizeAction(), QStringLiteral("reader.actualSize"), R);
  if (reader_->speechEngine()) {
    shortcuts_.add(reader_->readAloudAction(), QStringLiteral("reader.readAloud"), R);
    shortcuts_.add(reader_->stopReadingAction(), QStringLiteral("reader.stopReading"), R);
    shortcuts_.add(reader_->previousSentenceAction(), QStringLiteral("reader.previousSentence"), R);
    shortcuts_.add(reader_->nextSentenceAction(), QStringLiteral("reader.nextSentence"), R);
    shortcuts_.add(reader_->fasterAction(), QStringLiteral("reader.readFaster"), R);
    shortcuts_.add(reader_->slowerAction(), QStringLiteral("reader.readSlower"), R);
  }
}

void MainWindow::showAnnotations() {
  AnnotationsDialog dlg(&library_, readerThemeById(readerSettings_.themeId), this);
  connect(&dlg, &AnnotationsDialog::openRequested, this, [this, &dlg](qint64 bookId, const QString& href, qint64 offset) {
    dlg.accept();
    if (href.startsWith(QLatin1String("pdf:"))) {
      openBookAs(bookId, QStringLiteral("pdf"));
      if (pdfReaderShown()) {
        pdfReader_->view()->goToPage(pdfPageFromHref(href), double(offset) / 1000.0);
      }
      return;
    }
    pdfReader_->closeBook();
    showPage(true);
    connect(reader_, &ReaderWidget::bookOpened, this, [this](qint64, const QString&) { updateWindowTitle(); },
            Qt::SingleShotConnection);
    reader_->openBookAt(bookId, href, offset);
  });
  connect(&dlg, &AnnotationsDialog::openPdfHighlightRequested, this, [this, &dlg](qint64 bookId, qint64 id) {
    dlg.accept();
    openBookAs(bookId, QStringLiteral("pdf"));
    if (pdfReaderShown()) {
      pdfReader_->showAnnotation(id);
    }
  });
  if (qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS")) {
    return;
  }
  dlg.exec();
  if (pdfReaderShown()) {
    pdfReader_->refreshBookmarks();
    pdfReader_->refreshHighlights();
  }
  if (readerShown()) {
    reader_->refreshBookmarks();
    reader_->refreshHighlights();
  }
}

// ---- about ----

void MainWindow::showAbout() {
  AboutDialog dlg(readerThemeById(readerSettings_.themeId), library_.dbPath(), this);
  if (dialogsEnabled()) {
    dlg.exec();
  }
}

}  // namespace zreader
