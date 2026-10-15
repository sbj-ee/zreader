#pragma once

#include "EpubBook.hpp"
#include "Library.hpp"
#include "ReaderSettings.hpp"
#include "ReaderTheme.hpp"

#include <QFutureWatcher>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

class QAction;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QSplitter;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QWebEnginePage;
class QWebEngineProfile;
class QWebEngineView;

namespace zreader {

class EpubSchemeHandler;
class ReaderPage;

// The reading view: a QWebEngineView showing one chapter at a time (continuous
// scroll within the chapter), with a side panel for the table of contents,
// bookmarks and in-book search. Book files come from the zip through the epub://
// scheme handler; book scripts are off and the network is blocked; our own
// script runs in the isolated world to track the position.
class ReaderWidget : public QWidget {
  Q_OBJECT
 public:
  explicit ReaderWidget(Library* library, QWidget* parent = nullptr);
  ~ReaderWidget() override;

  // Opens a book (loading happens off the GUI thread). Without a target it
  // resumes at the saved position. `offset` is a UTF-16 character offset in the
  // chapter text (core's definition).
  void openBook(qint64 bookId);
  void openBookAt(qint64 bookId, const QString& spineHref, qint64 charOffset, const QString& findTerm = {});
  // Saves the position and closes the book.
  void closeBook();
  bool hasBook() const { return bookId_ > 0; }
  bool isLoading() const { return loading_; }
  qint64 bookId() const { return bookId_; }
  QString bookTitle() const { return title_; }

  void setSettings(const ReaderSettings& settings);
  const ReaderSettings& settings() const { return settings_; }
  void setTheme(const ReaderTheme& theme);

  // Navigation.
  void nextChapter();
  void previousChapter();
  bool goToHref(const QString& zipHref);  // "path#fragment"
  void jumpTo(const QString& spineHref, qint64 charOffset, const QString& findTerm = {});
  int spineIndex() const { return spineIndex_; }
  int spineCount() const { return book_ ? int(book_->spine().size()) : 0; }
  QString currentSpineHref() const;

  // Position as last seen from the page: chapter offset and overall progress 0..1.
  qint64 currentOffset() const { return lastOffset_; }
  double currentProgress() const;
  // Saves the reading position now (also done on a debounce and on close).
  void saveNow();

  // Bookmarks and search (the panel actions run these).
  void addBookmark();
  void runSearch(const QString& query);
  void showPanel(int tab);  // 0 contents, 1 bookmarks, 2 search; -1 toggles/hides
  bool panelVisible() const;

  QWebEngineView* webView() const { return view_; }
  QWebEnginePage* page() const;
  EpubSchemeHandler* schemeHandler() const { return handler_; }
  EpubBook* book() const { return book_.get(); }
  QTreeWidget* tocTree() const { return toc_; }
  QListWidget* bookmarkList() const { return bookmarks_; }
  QListWidget* searchResults() const { return results_; }
  QLineEdit* searchEdit() const { return searchEdit_; }
  QTabWidget* panelTabs() const { return tabs_; }

  // Actions for menus/toolbars (owned by this widget).
  QAction* backAction() const { return backAction_; }
  QAction* previousAction() const { return prevAction_; }
  QAction* nextAction() const { return nextAction_; }
  QAction* contentsAction() const { return contentsAction_; }
  QAction* bookmarkAction() const { return bookmarkAction_; }
  QAction* searchAction() const { return searchAction_; }
  QAction* appearanceAction() const { return appearanceAction_; }
  QAction* biggerTextAction() const { return biggerAction_; }
  QAction* smallerTextAction() const { return smallerAction_; }
  QAction* resetTextSizeAction() const { return resetSizeAction_; }
  QAction* findNextAction() const { return findNextAction_; }
  QAction* findPreviousAction() const { return findPrevAction_; }

  // Paged reading: turn the page (or spread) forward/back; at the end/start of the chapter this goes to the
  // next chapter (first page) or the previous chapter (last page). In continuous mode it pages by a screen.
  void turnPage(int direction);
  void goToPageEdge(bool end);  // first/last page of the chapter (Home/End)
  bool isPaged() const { return settings_.paged; }
  // "Page 3 of 12 · 42%" in paged mode, "42%" otherwise (for the status bar).
  QString positionText() const;
  int currentPage() const { return lastPage_; }
  int pageCount() const { return lastPages_; }
  // True when the script for this chapter was asked to typeset math through MathJax.
  QString mathState() const { return mathState_; }

  // Testing hooks: runs a script in the isolated world and returns its result.
  void evaluate(const QString& script, std::function<void(const QVariant&)> callback);

 signals:
  void loadingChanged(bool busy, const QString& message);  // drives the spinner
  void bookOpened(qint64 bookId, const QString& title);
  void bookClosed();
  void openFailed(const QString& message);
  void statusMessage(const QString& message);
  void backRequested();
  void appearanceRequested();
  void settingsChanged(const zreader::ReaderSettings& settings);
  void positionChanged(double progress);
  void chapterLoaded(int spineIndex);  // after each chapter finished loading
  void pageInfoChanged();              // page/pages/progress changed (paged mode)

 private:
  struct LoadResult {
    std::shared_ptr<EpubBook> book;
    QString error;
  };
  struct Pending {
    qint64 offset = -1;
    QString findTerm;
    bool toEnd = false;  // arrive on the last page (going back a chapter)
  };

  void buildUi();
  void buildActions();
  void installScripts();
  void applyThemeToPage();
  void onLoadFinished(bool ok);
  void onBookLoaded();
  void onUrlChanged(const QUrl& url);
  void navigateToSpine(int index, qint64 offset, const QString& findTerm, const QString& fragment = {},
                       bool toEnd = false);
  bool eventFilter(QObject* watched, QEvent* event) override;
  bool handleReaderKey(QKeyEvent* e);
  void startMathJax(const QString& zipPath);
  void poll();
  void handleState(const QVariantMap& state);
  void rebuildToc();
  void refreshBookmarks();
  void highlightTocFor(const QString& zipPath);
  QString chapterTitle(int spineIndex) const;
  void jumpInPage(qint64 offset, const QString& findTerm);
  void setLoading(bool loading, const QString& message = {});
  int nextLinear(int from, int step) const;
  void activateHit(QListWidgetItem* item);
  void stepHit(int step);

  Library* library_;
  QWebEngineProfile* profile_ = nullptr;
  EpubSchemeHandler* handler_ = nullptr;
  ReaderPage* page_ = nullptr;
  QWebEngineView* view_ = nullptr;
  QSplitter* split_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  QTreeWidget* toc_ = nullptr;
  QListWidget* bookmarks_ = nullptr;
  QLineEdit* searchEdit_ = nullptr;
  QLabel* searchStatus_ = nullptr;
  QListWidget* results_ = nullptr;

  QAction* backAction_ = nullptr;
  QAction* prevAction_ = nullptr;
  QAction* nextAction_ = nullptr;
  QAction* contentsAction_ = nullptr;
  QAction* bookmarkAction_ = nullptr;
  QAction* searchAction_ = nullptr;
  QAction* appearanceAction_ = nullptr;
  QAction* biggerAction_ = nullptr;
  QAction* smallerAction_ = nullptr;
  QAction* resetSizeAction_ = nullptr;
  QAction* findNextAction_ = nullptr;
  QAction* findPrevAction_ = nullptr;

  ReaderSettings settings_;
  ReaderTheme theme_;

  qint64 bookId_ = -1;
  QString title_;
  std::shared_ptr<EpubBook> book_;
  int spineIndex_ = 0;
  Pending pending_;
  bool restoring_ = false;
  bool loading_ = false;
  bool pollInFlight_ = false;
  bool dirty_ = false;
  bool savedOnce_ = false;
  qint64 lastOffset_ = 0;
  double lastFrac_ = 0.0;
  int lastPage_ = 0;
  int lastPages_ = 1;
  bool turnInFlight_ = false;
  qint64 lastWheelMs_ = 0;
  QString mathState_ = QStringLiteral("none");
  bool lastAtBottom_ = false;
  quint64 loadGeneration_ = 0;
  QFutureWatcher<LoadResult> loadWatcher_;
  QTimer pollTimer_;
  QTimer saveTimer_;
  struct Request {
    qint64 bookId = -1;
    QString href;
    qint64 offset = 0;
    QString term;
    bool hasTarget = false;
  };
  Request request_;
  QString searchTerm_;
  QString lastTocPath_;
};

}  // namespace zreader
