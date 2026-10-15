#pragma once

#include "Library.hpp"
#include "LibraryService.hpp"
#include "LibraryWidget.hpp"
#include "ReaderSettings.hpp"

#include <QMainWindow>
#include <QSet>
#include <QTimer>

#include <memory>

class QAction;
class QActionGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QSettings;
class QStackedWidget;
class QToolBar;
class QToolButton;

namespace zreader {

class AppearanceDialog;
class InfinitySpinner;
class ReaderWidget;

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
  InfinitySpinner* spinner() { return spinner_; }
  QLineEdit* searchBox() { return searchBox_; }
  QSettings* settings() { return settings_.get(); }
  QAction* pagedAction() { return pagedAction_; }
  QAction* twoPageAction() { return twoPageAction_; }
  QLabel* progressLabel() { return progressLabel_; }
  QLabel* busyLabel() { return busyLabel_; }
  bool readerShown() const;

  // Imports files (directories are searched for .epub files); runs on the worker thread.
  void importPaths(const QStringList& paths);
  void openBook(qint64 bookId);
  void showLibrary();
  void setThemeId(const QString& id);
  QString themeId() const { return readerSettings_.themeId; }
  void setViewMode(LibraryWidget::ViewMode mode);
  const ReaderSettings& readerSettings() const { return readerSettings_; }
  void applyReaderSettings(const ReaderSettings& settings);

  bool isBusy() const { return !busy_.isEmpty(); }
  QString busyMessage() const;

  void showAbout();
  void showWatchFolders();
  void addWatchFolder();
  void saveSettings();

  // Dialogs are skipped (messages go to the status bar) when ZREADER_NO_DIALOGS is set.
  static bool dialogsEnabled();

 protected:
  void closeEvent(QCloseEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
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
  void loadSettings();
  void updateWindowTitle();
  void showMessage(const QString& text, int ms = 8000);

  Library library_;
  bool libraryOpened_ = false;
  QString libraryError_;
  std::unique_ptr<QSettings> settings_;
  std::unique_ptr<LibraryService> service_;
  Options options_;

  QStackedWidget* stack_ = nullptr;
  LibraryWidget* libraryWidget_ = nullptr;
  ReaderWidget* reader_ = nullptr;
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
  QAction* addWatchAction_ = nullptr;
  QAction* watchFoldersAction_ = nullptr;
  QAction* findLibraryAction_ = nullptr;
  QAction* gridAction_ = nullptr;
  QAction* listAction_ = nullptr;
  QAction* pagedAction_ = nullptr;
  QAction* twoPageAction_ = nullptr;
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
