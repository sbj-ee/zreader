#pragma once

// The PDF reader (0.4.0): the file's own pages in a continuous vertical scroll, rendered by QtPdf (PDFium). A
// page is never recoloured; the theme sets only the surround (StyleTokens: PdfTokens). Zoom, fit width / fit
// page, the outline as contents, search (FTS hits, highlighted on the page), text selection and copy,
// bookmarks, and the reading position (pdf_state) saved per book.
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

class QLabel;
class QLineEdit;
class QListWidget;
class QSplitter;
class QTabWidget;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;
class QAction;
class QPdfSearchModel;

namespace zreader {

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
  void clearSelection();

  QRectF pageRect(int page) const;  // in content coordinates (not scrolled)
  int pageCount() const { return pageRects_.size(); }

 signals:
  void positionChanged();
  void zoomChanged(double zoom);
  void selectionChanged(bool hasSelection);

 protected:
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
  void goToPage(int page) { view_->goToPage(page); }
  PdfPageView* view() const { return view_; }

  void search(const QString& query);  // fills the Search tab, jumps to the first hit
  void toggleBookmark();
  bool currentPageBookmarked() const;
  void copySelection() const;
  void showContents(bool on);
  int tocEntryCount() const;
  QTreeWidget* tocTree() const { return toc_; }  // tests
  int searchHitCount() const;

 signals:
  void backRequested();
  void allAnnotationsRequested();
  void positionChanged();
  void statusMessage(const QString& text);

 protected:
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void buildUi();
  void fillContents();
  void syncContents();
  void goToOutlineItem(QTreeWidgetItem* it);
  void fillBookmarks();
  void saveState();
  void syncActions();

  Library* library_;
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
