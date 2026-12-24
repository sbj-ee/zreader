#pragma once

#include "Library.hpp"
#include "LibraryService.hpp"
#include "LibraryWidget.hpp"
#include "ReaderSettings.hpp"
#include "Shortcuts.hpp"

#include <QHash>
#include <QMainWindow>
#include <QSet>
#include <QTimer>

#include <memory>

class QAction;
class QActionGroup;
class QComboBox;
class QDialog;
class QMenu;
class QLabel;
class QLineEdit;
class QSettings;
class QStackedWidget;
class QToolBar;
class QToolButton;

namespace zreader {

class AppearanceDialog;
class PreferencesDialog;
class UpdateManager;
class InfinitySpinner;
class ReaderWidget;
class PdfReaderWidget;

// The application window: the library page and the reader page in a stack, with
// the menus, toolbars, status bar and the busy-indicator spinner.
class MainWindow : public QMainWindow {
  Q_OBJECT
 public:
  struct Options {
    Library::Options library;
    bool startScanner = true;  // periodic watch-folder scan
    int scanIntervalMs = 5 * 60 * 1000;
  };

  explicit MainWindow(Options options, QWidget* parent = nullptr);
  ~MainWindow() override;

  // False when the library database could not be opened (the window still exists).
  bool libraryOpened() const { return libraryOpened_; }
  QString libraryError() const { return libraryError_; }

  Library* library() { return &library_; }
  LibraryService* service() { return service_.get(); }
  LibraryWidget* libraryWidget() { return libraryWidget_; }
  ReaderWidget* reader() { return reader_; }
  PdfReaderWidget* pdfReader() { return pdfReader_; }
  bool pdfReaderShown() const;
  InfinitySpinner* spinner() { return spinner_; }
  QLineEdit* searchBox() { return searchBox_; }
  QSettings* settings() { return settings_.get(); }
  QAction* pagedAction() { return pagedAction_; }
  QAction* twoPageAction() { return twoPageAction_; }
  QAction* nextPageAction() { return nextPageAction_; }
  QAction* previousPageAction() { return previousPageAction_; }
  // View > Reading Mode > Page Turn: Curl, Slide, Fade, None (by style id).
  QAction* turnStyleAction(const QString& styleId) const { return turnStyleActions_.value(styleId); }
  QAction* continuousAction() { return continuousAction_; }
  QAction* importAction() { return importAction_; }
  QAction* importFolderAction() { return importFolderAction_; }
  QAction* watchFoldersAction() { return watchFoldersAction_; }
  QAction* preferencesAction() { return preferencesAction_; }
  QAction* quitAction() { return quitAction_; }
  QAction* rescanAction() { return rescanAction_; }
  QAction* rebuildIndexAction() { return rebuildIndexAction_; }
  QAction* removeMissingAction() { return removeMissingAction_; }
  QAction* showFolderAction() { return showFolderAction_; }
  QAction* statisticsAction() { return statisticsAction_; }
  QAction* editMetadataAction() { return editMetadataAction_; }
  QAction* annotationsAction() { return annotationsAction_; }
  QAction* resetMetadataAction() { return resetMetadataAction_; }
  QAction* aboutAction() { return aboutAction_; }
  QAction* checkUpdatesAction() { return checkUpdatesAction_; }
  QAction* updateAction() { return updateAction_; }  // the "Update to ..." button
  // The in-app updater (Help > Check for Updates, the check at startup, Preferences > Updates).
  UpdateManager* updates() { return updates_; }
  QAction* gridAction() { return gridAction_; }
  QAction* listAction() { return listAction_; }
  QAction* shelfAction() { return shelfAction_; }
  QAction* shelfPropsAction() { return shelfPropsAction_; }
  QAction* sortAction(SortField field) const { return sortActions_.value(int(field), nullptr); }
  QAction* ascendingAction() { return ascendingAction_; }
  QAction* descendingAction() { return descendingAction_; }
  ShortcutRegistry* shortcuts() { return &shortcuts_; }
  PreferencesDialog* preferencesDialog() { return preferences_; }
  // The menus, in order (File, Library, View, Reader, Help), found by object name.
  QMenu* menu(const QString& objectName) const;
  QLabel* progressLabel() { return progressLabel_; }
  QLabel* busyLabel() { return busyLabel_; }
  bool readerShown() const;

  // Imports files (directories are searched for .epub and .pdf files); runs on the worker thread.
  void importPaths(const QStringList& paths);
  // Like importPaths(), then opens the first of the books in the reader (also when it was already in the library).
  void importAndOpen(const QStringList& paths);
  // A book with both formats asks which to open (without dialogs: the one read last, else the ePub).
  void openBook(qint64 bookId);
  void openBookAs(qint64 bookId, const QString& format);  // "epub" or "pdf"
  void showLibrary();
  void setThemeId(const QString& id);
  QString themeId() const { return readerSettings_.themeId; }
  void setViewMode(LibraryWidget::ViewMode mode);
  void measureBooksForShelf();
  QAction* actionForViewMode(LibraryWidget::ViewMode mode) const;
  static QString viewModeKey(LibraryWidget::ViewMode mode);
  const ReaderSettings& readerSettings() const { return readerSettings_; }
  void applyReaderSettings(const ReaderSettings& settings);

  bool isBusy() const { return !busy_.isEmpty(); }
  QString busyMessage() const;

  void showAbout();
  void showWatchFolders();
  void addWatchFolder();
  void saveSettings();

  // Library menu operations (public so tests can drive them).
  void rescanNow();
  void editSelectedMetadata();
  // The library-wide window of bookmarks, highlights and notes (jumps into the book on Open).
  void showAnnotations();
  void rebuildIndex();
  // Drops the books whose file has disappeared. With askConfirmation a question is shown first (skipped when
  // dialogs are disabled). Returns how many were removed.
  int removeMissingBooks(bool askConfirmation = true);
  QString libraryFolderPath() const;
  void showLibraryFolder();
  // The "Library Statistics" window (not shown; the caller owns it via the parent).
  QDialog* buildStatisticsDialog();
  void showStatistics();
  void importFolderDialog();
  void showPreferences(int tab = 0);
  // Watch-folder scan interval in minutes (0 = never), from the settings file, else the construction option.
  int scanMinutes() const;
  void setScanMinutes(int minutes);

  // Dialogs are skipped (messages go to the status bar) when ZREADER_NO_DIALOGS is set.
  static bool dialogsEnabled();

 protected:
  void closeEvent(QCloseEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void importFiles(const QStringList& paths, bool openFirst);
  void buildMenus();
  void buildToolbars();
  void buildStatusBar();
  void setBusy(const QString& key, bool on, const QString& message = {});
  void showPage(bool reader);
  void importDialog();
  void onImportFinished(const ImportSummary& summary);
  void onScanFinished(const ScanReport& report);
  void updateCountLabel();
  void applySort();
  void syncPagedActions();
  void syncSortActions();
  int scanIntervalMs() const;
  void registerShortcuts();
  void loadSettings();
  void updateWindowTitle();
  void showMessage(const QString& text, int ms = 8000);

  Library library_;
  bool libraryOpened_ = false;
  // One entry per import handed to the service (they finish in order): open the first book when it is done?
  QList<bool> openAfterImport_;
  bool wordCountsRequested_ = false;  // the background word-count backfill (shelf view) was started
  QString libraryError_;
  std::unique_ptr<QSettings> settings_;
  std::unique_ptr<LibraryService> service_;
  Options options_;

  QStackedWidget* stack_ = nullptr;
  LibraryWidget* libraryWidget_ = nullptr;
  void showPageFor(bool anyReader, bool pdf);
  ReaderWidget* reader_ = nullptr;
  PdfReaderWidget* pdfReader_ = nullptr;
  InfinitySpinner* spinner_ = nullptr;
  QLabel* busyLabel_ = nullptr;
  QLabel* countLabel_ = nullptr;
  QLabel* progressLabel_ = nullptr;

  QToolBar* libraryToolbar_ = nullptr;
  QToolBar* readerToolbar_ = nullptr;
  QLineEdit* searchBox_ = nullptr;
  QComboBox* sortCombo_ = nullptr;
  QToolButton* orderButton_ = nullptr;
  QTimer searchTimer_;

  QAction* importAction_ = nullptr;
  QAction* importFolderAction_ = nullptr;
  QAction* preferencesAction_ = nullptr;
  QMenu* readerMenu_ = nullptr;
  QAction* quitAction_ = nullptr;
  QAction* rescanAction_ = nullptr;
  QAction* rebuildIndexAction_ = nullptr;
  QAction* removeMissingAction_ = nullptr;
  QAction* showFolderAction_ = nullptr;
  QAction* statisticsAction_ = nullptr;
  QAction* editMetadataAction_ = nullptr;
  QAction* annotationsAction_ = nullptr;
  QAction* resetMetadataAction_ = nullptr;
  QAction* aboutAction_ = nullptr;
  QAction* checkUpdatesAction_ = nullptr;
  QAction* updateAction_ = nullptr;
  QAction* shortcutsHelpAction_ = nullptr;
  QAction* continuousAction_ = nullptr;
  QAction* ascendingAction_ = nullptr;
  QAction* descendingAction_ = nullptr;
  QHash<int, QAction*> sortActions_;
  QActionGroup* sortGroup_ = nullptr;
  QActionGroup* orderGroup_ = nullptr;
  ShortcutRegistry shortcuts_;
  PreferencesDialog* preferences_ = nullptr;
  UpdateManager* updates_ = nullptr;  // owned by this window (a QObject child)
  QAction* addWatchAction_ = nullptr;
  QAction* watchFoldersAction_ = nullptr;
  QAction* findLibraryAction_ = nullptr;
  QAction* gridAction_ = nullptr;
  QAction* listAction_ = nullptr;
  QAction* shelfAction_ = nullptr;
  QAction* shelfPropsAction_ = nullptr;
  QAction* pagedAction_ = nullptr;
  QAction* twoPageAction_ = nullptr;
  QAction* nextPageAction_ = nullptr;
  QAction* previousPageAction_ = nullptr;
  QHash<QString, QAction*> turnStyleActions_;
  QActionGroup* viewGroup_ = nullptr;
  QActionGroup* themeGroup_ = nullptr;
  QList<QAction*> readerActions_;

  ReaderSettings readerSettings_;
  AppearanceDialog* appearance_ = nullptr;
  QSet<QString> busy_;
  QString busyText_;
  Qt::SortOrder sortOrder_ = Qt::AscendingOrder;
};

}  // namespace zreader
