#pragma once

// The PDF reader (0.4.0): the file's own pages in a continuous vertical scroll, rendered by QtPdf (PDFium). A
// page is never recoloured; the theme sets only the surround (StyleTokens: PdfTokens). Zoom, fit width / fit
// page, the outline as contents, search (FTS hits, highlighted on the page), text selection and copy,
// bookmarks, highlights with notes (0.5.0; kept in the library, the file is never written), and the reading position (pdf_state) saved per book.
// Widgets only (no WebEngine), so it lives in zreader_gui and its tests run anywhere.

#include <QAbstractScrollArea>
#include <QCache>
#include <QImage>
#include <QPointer>
#include <QPolygonF>
#include <QTimer>
#include <QWidget>
#include <memory>

#include "Library.hpp"
#include "PdfBook.hpp"
#include "SpeechEngine.hpp"

class QLabel;
class QLineEdit;
class QMenu;
class QListWidget;
class QSplitter;
class QTabWidget;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;
class QAction;
class QPdfSearchModel;

namespace zreader {

class SpeechActions;

// A highlight as the view draws it: a range of PDFium's characters on one page.
struct PdfMark {
  qint64 id = 0;
  int page = 0;
  int rawStart = 0;
  int rawEnd = 0;  // exclusive
  QString color;
  QString note;
};

// The scrolling page view. Geometry is in "view pixels" = points * zoom * (96/72).
class PdfPageView : public QAbstractScrollArea {
  Q_OBJECT
 public:
  enum class Fit { Width, Page, Custom };

  explicit PdfPageView(QWidget* parent = nullptr);

  void setBook(const PdfBook* book);  // null clears
  void setThemeId(const QString& themeId);
  QString themeId() const { return themeId_; }

  void setFit(Fit fit);
  Fit fit() const { return fit_; }
  void setZoom(double zoom);  // switches to Custom
  double zoom() const { return zoom_; }
  void zoomBy(double factor);

  int currentPage() const;      // the page at the top of the view (0-based)
  double currentPageY() const;  // 0..1 into that page
  double progress() const;      // 0..1 through the book
  void goToPage(int page, double pageY = 0.0);

  // Search highlights: every match of `text` (case-insensitive) is marked; the current one stronger.
  void setSearchText(const QString& text);
  // Scrolls to the first match on `page` at or after its match number `nth`; false when the page has none.
  bool showMatch(int page, int nth = 0);

  QString selectedText() const { return selectedText_; }
  int selectionPage() const { return selPage_; }
  int selectionStart() const { return selStartIndex_; }  // PDFium's character indices, end exclusive
  int selectionEnd() const { return selEndIndex_; }

  // Highlights: drawn on their pages; one with a note is dotted underneath and shows it as a tooltip.
  void setMarks(const QList<PdfMark>& marks);
  qint64 markAt(const QPoint& viewportPos) const;      // 0 when none
  QList<QPolygonF> markPolygons(qint64 id) const;      // in page points; empty when unknown
  void goToMark(qint64 id);                            // a third of the way down the view
  void clearSelection();

  // The sentence being read aloud (PDFium's indices, end exclusive; page -1 clears). Scrolls to it if it is not
  // all in view.
  void setSpoken(int page, int rawStart, int rawEnd);
  int spokenPage() const { return spokenPage_; }
  QRectF spokenRect() const;  // in content coordinates; empty when nothing is marked

  QRectF pageRect(int page) const;  // in content coordinates (not scrolled)
  int pageCount() const { return pageRects_.size(); }

 signals:
  void positionChanged();
  void zoomChanged(double zoom);
  void selectionChanged(bool hasSelection);
  void contextMenuRequested(const QPoint& viewportPos);

 protected:
  bool viewportEvent(QEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void scrollContentsBy(int dx, int dy) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;

 private:
  double scale() const { return zoom_ * 96.0 / 72.0; }  // view px per point
  void relayout(bool keepPosition = true);
  double fitZoom() const;
  int pageAt(QPointF content) const;  // -1 between pages
  QPointF toPagePoint(int page, QPointF content) const;
  const QList<QPolygonF>& matchesOn(int page) const;
  const QList<QRectF>& lineBoxes(int page) const;  // in points, one per text line
  QPointF snapToText(int page, QPointF pt, bool isEnd) const;
  QImage pageImage(int page);
  void updateScrollBars();

  const PdfBook* book_ = nullptr;
  QString themeId_ = QStringLiteral("light");
  Fit fit_ = Fit::Width;
  double zoom_ = 1.0;
  QList<QRectF> pageRects_;
  QSizeF contentSize_;
  QCache<qint64, QImage> cache_{60 * 1024 * 1024};  // bytes-ish cost: in KiB below
  QString searchText_;
  mutable QHash<int, QList<QPolygonF>> matchCache_;
  QPdfSearchModel* searchModel_ = nullptr;  // PDFium's own find: rectangles that match the glyphs
  mutable QHash<int, QList<QRectF>> lineCache_;
  int currentMatchPage_ = -1;
  QPolygonF currentMatch_;
  int selPage_ = -1;
  QPointF selStart_, selEnd_;
  QList<QPolygonF> selBounds_;
  QString selectedText_;
  int selStartIndex_ = 0;
  int selEndIndex_ = 0;
  QList<PdfMark> marks_;
  int spokenPage_ = -1;
  QList<QPolygonF> spokenBounds_;  // in page points
  mutable QHash<qint64, QList<QPolygonF>> markCache_;
  bool selecting_ = false;
  int anchorPage_ = 0;      // the position kept across zoom and resize
  double anchorY_ = 0.0;
  bool restoring_ = false;
  void updateAnchor();
};

class PdfReaderWidget : public QWidget {
  Q_OBJECT
 public:
  explicit PdfReaderWidget(Library* library, QWidget* parent = nullptr);
  ~PdfReaderWidget() override;

  bool openBook(qint64 bookId, QString* error = nullptr);
  void closeBook();  // saves the position
  bool hasBook() const { return book_ != nullptr; }
  qint64 bookId() const { return bookId_; }
  QString bookTitle() const { return title_; }
  QString positionText() const;  // "Page 12 of 340 · 3%"

  void setThemeId(const QString& themeId);
  void goToPage(int page) {
    stopReading();
    view_->goToPage(page);
  }
  PdfPageView* view() const { return view_; }

  void search(const QString& query);  // fills the Search tab, jumps to the first hit
  void toggleBookmark();
  bool currentPageBookmarked() const;
  void copySelection() const;
  void showContents(bool on);
  int tocEntryCount() const;
  QTreeWidget* tocTree() const { return toc_; }  // tests
  int searchHitCount() const;

  // ---- read aloud (PdfReaderSpeech.cpp) ----
  // Without an engine the actions are hidden. An engine without a parent becomes this widget's.
  void setSpeechEngine(SpeechEngine* engine);
  bool isReadingAloud() const { return speechActive_; }
  void toggleReadAloud();  // starts at the selection or the first line in view; pauses; resumes
  void stopReading();
  QAction* readAloudAction() const;
  QMenu* readAloudMenu() const;
  QAction* stopReadingAction() const;
  SpeechActions* speechActions() const { return speechActions_; }

  // ---- highlights and notes ----
  // Highlights the selection (colour empty = the last one used). The same passage again changes its colour (and
  // note) rather than stacking. Returns the annotation id, or 0 when nothing is selected.
  qint64 highlightSelection(const QString& color = {}, const QString& note = {});
  void addNoteToSelection();  // asks for the note and colour
  void editAnnotationNote(qint64 id);
  void setAnnotationColor(qint64 id, const QString& color);
  void removeAnnotation(qint64 id);
  void showAnnotation(qint64 id);
  void refreshHighlights();  // reads them again, finds each passage and draws them
  void refreshBookmarks();
  void exportAnnotations();  // asks for the file
  // The context menu at a place in the view: for the highlight there, else for the selection. Caller owns it.
  QMenu* buildContextMenu(const QPoint& viewportPos);
  QListWidget* highlightList() const { return highlights_; }
  QString lastHighlightColor() const { return lastColor_; }
  QAction* highlightAction() const { return highlightAction_; }
  QAction* addNoteAction() const { return noteAction_; }

 signals:
  void backRequested();
  void allAnnotationsRequested();
  void positionChanged();
  void statusMessage(const QString& text);
  void speechSpeedChanged(double speed);

 protected:
  void keyPressEvent(QKeyEvent* event) override;
  void hideEvent(QHideEvent* event) override;

 private:
  void buildUi();
  void buildSpeechActions();
  void updateSpeechActions();
  void readFrom(int page, qint64 from);
  void markSpoken(int index);
  void changeSpeed(double step);
  void fillContents();
  void syncContents();
  void goToOutlineItem(QTreeWidgetItem* it);
  void fillBookmarks();
  void saveState();
  void syncActions();
  void filterHighlights();
  void highlightListMenu(const QPoint& pos);
  void addMarkActions(QMenu* menu, qint64 id);

  Library* library_;
  QPointer<SpeechEngine> speech_;
  SpeechActions* speechActions_ = nullptr;
  bool speechActive_ = false;  // this widget's sentences are being read
  int speechPage_ = 0;
  std::unique_ptr<PdfBook> book_;
  qint64 bookId_ = 0;
  QString title_;
  QToolBar* toolbar_ = nullptr;
  QSplitter* splitter_ = nullptr;
  QTabWidget* side_ = nullptr;
  QTreeWidget* toc_ = nullptr;
  QList<PdfOutlineEntry> outline_;
  QListWidget* bookmarks_ = nullptr;
  QListWidget* hits_ = nullptr;
  QWidget* highlightsPage_ = nullptr;
  QLineEdit* highlightFilter_ = nullptr;
  QListWidget* highlights_ = nullptr;
  QString lastColor_ = QStringLiteral("yellow");
  QAction* highlightAction_ = nullptr;
  QAction* noteAction_ = nullptr;
  QAction* highlightsAction_ = nullptr;
  QLineEdit* searchBox_ = nullptr;
  QLabel* zoomLabel_ = nullptr;
  PdfPageView* view_ = nullptr;
  QAction* libraryAction_ = nullptr;
  QAction* contentsAction_ = nullptr;
  QAction* bookmarkAction_ = nullptr;
  QAction* fitWidthAction_ = nullptr;
  QAction* fitPageAction_ = nullptr;
  QTimer saveTimer_;
};

}  // namespace zreader
