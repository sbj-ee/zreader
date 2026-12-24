#pragma once

#include "EpubBook.hpp"
#include "Library.hpp"
#include "PageTurn.hpp"
#include "ReaderSettings.hpp"
#include "ReaderTheme.hpp"

#include <QFutureWatcher>
#include <QSet>
#include <QVariantMap>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

class QAction;
class QKeyEvent;
class QMouseEvent;
class QLabel;
class QMenu;
class QPushButton;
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
class SpeechEngine;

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
  void addBookmark();     // always adds one at the current position
  void toggleBookmark();  // removes the bookmark at the current spot (same chapter, within a few hundred characters), else adds
  bool hasBookmarkHere() const;
  void runSearch(const QString& query);
  void showPanel(int tab);  // 0 contents, 1 bookmarks, 2 search, 3 highlights; -1 hides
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
  QListWidget* highlightList() const { return highlights_; }
  QLineEdit* bookmarkFilter() const { return bookmarkFilter_; }
  QLineEdit* highlightFilter() const { return highlightFilter_; }

  // ---- highlights and notes ----
  // The selection in the page, as chapter offsets plus the quote and its surroundings: {ok, start, end, quote,
  // prefix, suffix, touchesMath} or {ok:false, reason: "empty"|"math"}.
  void selectionInfo(std::function<void(const QVariantMap&)> callback);
  // Highlights the current selection (colour empty = the last one used) and optionally attaches a note. `done`
  // gets the annotation id, or 0 when nothing was highlighted (no selection, or it lies inside an equation).
  void highlightSelection(const QString& color = {}, const QString& note = {},
                          std::function<void(qint64)> done = {});
  void addNoteToSelection();  // asks for the note
  qint64 createAnnotation(const QVariantMap& selection, const QString& color, const QString& note);
  void editAnnotationNote(qint64 id);
  void setAnnotationColor(qint64 id, const QString& color);
  void removeAnnotation(qint64 id);
  // Reads this chapter's annotations from the library, re-anchors them against the chapter text and draws them.
  void refreshHighlights();
  void refreshBookmarks();
  QSet<qint64> orphanedAnnotations() const { return orphans_; }
  // Writes this book's highlights, notes and bookmarks (Markdown, or HTML for a .html suffix).
  bool exportAnnotationsTo(const QString& path, QString* error = nullptr);
  void exportAnnotations();  // asks for the file
  // The context menu for a selection / highlight, as shown on right click. `info` is what the page reported:
  // {sel: <selectionInfo>, mark: <annotation id under the pointer or 0>}. The caller owns the menu.
  QMenu* contextMenuFor(const QVariantMap& info);
  // Right click at `viewPos` (widget coordinates): asks the page what is there and pops the menu up at `global`.
  void requestContextMenu(const QPoint& viewPos, const QPoint& global, bool exec = true);
  QString lastHighlightColor() const { return lastColor_; }

  // ---- read aloud (ReaderSpeech.cpp) ----
  // Without an engine the read-aloud actions are hidden. The widget takes ownership.
  void setSpeechEngine(SpeechEngine* engine);
  SpeechEngine* speechEngine() const { return speech_; }
  bool isReadingAloud() const;  // also while paused, or while the next chapter loads
  void toggleReadAloud();       // starts at the selection or the top of the page; pauses; resumes
  void stopReading();
  QAction* readAloudAction() const { return readAction_; }
  QAction* stopReadingAction() const { return stopReadingAction_; }
  QAction* nextSentenceAction() const { return nextSentenceAction_; }
  QAction* previousSentenceAction() const { return previousSentenceAction_; }
  QAction* fasterAction() const { return fasterAction_; }
  QAction* slowerAction() const { return slowerAction_; }
  QMenu* readAloudMenu() const { return readAloudMenu_; }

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
  QAction* highlightAction() const { return highlightAction_; }
  QAction* addNoteAction() const { return addNoteAction_; }
  QAction* exportAnnotationsAction() const { return exportAction_; }
  QAction* bookmarksPanelAction() const { return bookmarksPanelAction_; }
  QAction* highlightsPanelAction() const { return highlightsPanelAction_; }
  QAction* allAnnotationsAction() const { return allAnnotationsAction_; }
  QMenu* highlightMenu() const { return highlightMenu_; }  // "Highlight As" > colours
  QAction* findNextAction() const { return findNextAction_; }
  QAction* findPreviousAction() const { return findPrevAction_; }

  // Paged reading: turn the page (or spread) forward/back; at the end/start of the chapter this goes to the
  // next chapter (first page) or the previous chapter (last page). In continuous mode it pages by a screen.
  void turnPage(int direction);
  void goToPageEdge(bool end);  // first/last page of the chapter (Home/End)
  bool isPaged() const { return settings_.paged; }
  // The page-turn animation: what the next turn would do (style, duration; reduced motion applied), and the
  // overlay that plays it (hidden when nothing is turning). Reduced motion is the setting or ZREADER_REDUCE_MOTION=1.
  TurnPlan turnPlan() const;
  PageTurnOverlay* turnOverlay() const { return overlay_; }
  bool reducedMotion() const;
  // Width of each outer margin strip that turns the page on a click or a drag (paged mode).
  int edgeZoneWidth() const;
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
  void highlightsApplied(int drawn, int notDrawn);  // after this chapter's highlights were drawn
  void annotationsChanged();                        // a highlight, note or bookmark was added, changed or removed
  void allAnnotationsRequested();                   // "All Books…" in the panels
  void speechSpeedChanged(double speed);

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
  void hideEvent(QHideEvent* event) override;
  void buildSpeechActions();
  void updateSpeechActions();
  void startReading(bool fromChapterStart);
  void markSpoken(int index);
  void readNextChapter();
  void changeSpeed(double step);
  bool handleReaderKey(QKeyEvent* e);
  bool handleEdgeMouse(QObject* watched, QMouseEvent* e);
  void placeOverlay();
  void endTurnAnimation();
  void captureTurnTarget(quint64 token, const QImage& before, int attempt);
  void runTurnScript(int direction, std::function<void(const QJsonObject&)> done);
  bool applyTurnResult(const QJsonObject& result, int direction);  // true when the page moved
  bool beginDragTurn(int direction);
  void onTurnSettled(bool committed);
  // A turn across a chapter edge: the outgoing page is pictured, the neighbouring chapter loads, and the picture of
  // its first (or, going back, last) page is taken once it has rendered; then the usual animation plays.
  void startChapterTurn(int direction, int spine, const QImage& before);
  void onChapterLoadedForTurn();
  void settleChapterTurn(quint64 token, int direction, const QImage& before, qint64 deadlineMs);
  void pumpQueuedTurns();
  int chapterTurnTimeoutMs() const;
  void startMathJax(const QString& zipPath);
  void poll();
  void handleState(const QVariantMap& state);
  void rebuildToc();
  void refreshHighlightList();
  void updateBookmarkAction();
  void bookmarkMenu(const QPoint& pos);
  void highlightMenuAt(const QPoint& pos);
  void editBookmark(qint64 id, bool rename);
  void scrollToFragment(const QString& fragment);
  void highlightTocFor(const QString& zipPath, const QString& fragment = {});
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
  QLineEdit* bookmarkFilter_ = nullptr;
  QListWidget* highlights_ = nullptr;
  QLineEdit* highlightFilter_ = nullptr;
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
  QAction* highlightAction_ = nullptr;
  QAction* addNoteAction_ = nullptr;
  QAction* exportAction_ = nullptr;
  QAction* bookmarksPanelAction_ = nullptr;
  QAction* highlightsPanelAction_ = nullptr;
  QAction* allAnnotationsAction_ = nullptr;
  QMenu* highlightMenu_ = nullptr;
  QString lastColor_ = QStringLiteral("yellow");
  QSet<qint64> orphans_;
  quint64 highlightGeneration_ = 0;
  QAction* findNextAction_ = nullptr;
  QAction* findPrevAction_ = nullptr;

  SpeechEngine* speech_ = nullptr;
  QAction* readAction_ = nullptr;
  QAction* stopReadingAction_ = nullptr;
  QAction* nextSentenceAction_ = nullptr;
  QAction* previousSentenceAction_ = nullptr;
  QAction* fasterAction_ = nullptr;
  QAction* slowerAction_ = nullptr;
  QMenu* readAloudMenu_ = nullptr;
  bool speechPreparing_ = false;   // waiting for the page to hand over the chapter
  bool speechAdvancing_ = false;   // waiting for the next chapter to load
  bool speechNavigating_ = false;  // the navigation under way is the voice's own
  quint64 speechSerial_ = 0;       // a stop makes earlier answers from the page stale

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
  PageTurnOverlay* overlay_ = nullptr;
  quint64 turnToken_ = 0;
  struct EdgePress {
    bool pressed = false;
    bool moved = false;      // moved past the click slop (a drag, or a drag the wrong way)
    bool dragging = false;   // the overlay follows the pointer
    bool canDrag = false;
    int side = 0;            // +1 right margin (forward), -1 left margin (back)
    QPoint start;
  };
  EdgePress edge_;
  struct ChapterTurn {
    bool pending = false;  // the neighbouring chapter is loading because of a turn
    bool animate = false;  // the overlay is still waiting for it (cleared by a newer turn or the timeout)
    int direction = 0;
    int spine = -1;
    quint64 token = 0;
    QImage before;
  };
  ChapterTurn chapterTurn_;
  quint64 navSerial_ = 0;  // counts navigations, so a turn answered after a jump elsewhere is ignored
  bool keepOverlayOnNavigate_ = false;
  QList<int> queuedTurns_;  // turns asked for while a chapter turn was loading: never lost, applied afterwards
  QTimer queuePump_;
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
