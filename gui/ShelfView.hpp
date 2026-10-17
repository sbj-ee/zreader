#pragma once

#include "BookListModel.hpp"
#include "ShelfLayout.hpp"
#include "StyleTokens.hpp"

#include <QAbstractItemView>
#include <QCache>
#include <QPixmap>
#include <QVariantAnimation>

class QLabel;

namespace zreader {

// The Shelf view of the library, styled after the Long Room: a wall of mahogany bays, each with rows of shelves where
// every book is a leather spine, tightly packed. It is a real QAbstractItemView over the same BookListModel as the grid
// and the list, so selection, current item, keyboard navigation, activation (double-click / Enter), drag and the
// context menu behave as they do there. Nothing is created per book: only the visible shelves are painted, from a
// bounded cache of spine pixmaps, so thousands of books stay fast. The look (colours, sizes) comes from ShelfTokens
// (gui/StyleTokens.hpp).
class SpineShelfView : public QAbstractItemView {
  Q_OBJECT
 public:
  explicit SpineShelfView(QWidget* parent = nullptr);

  void setModel(QAbstractItemModel* model) override;
  BookListModel* bookModel() const { return books_; }

  void setThemeId(const QString& themeId);
  QString themeId() const { return tokens_->themeId; }
  const ShelfTokens& tokens() const { return *tokens_; }

  // The Atlas statue (Settings: library props). On by default; it only appears on a wall of three or more bays, or
  // when the library is empty, and never in the zterminal theme.
  void setPropsEnabled(bool on);
  bool propsEnabled() const { return props_; }
  // Where the statue stands, in viewport coordinates (null when there is none).
  QRect propRect() const;
  // Where the leaning ladder's bounding box is, in viewport coordinates (null when there is none).
  QRect ladderRect() const;
  QPixmap atlasPixmap() const;  // the statue alone, for tests and shots

  // ---- geometry (public for tests and screenshots) ----
  const shelf::Layout& layout() const { return layout_; }
  // Shelf position (left to right, top to bottom) of a model row, and back.
  int positionOfRow(int modelRow) const;
  int rowAtPosition(int position) const;
  // The spine of a model row in viewport coordinates, at rest (without the hover lift, and not tilted).
  QRect spineRect(int modelRow) const;
  int spineCount() const { return int(order_.size()); }
  int bayCount() const { return layout_.wall.bays; }
  // The colour (palette index) a position was given.
  int paletteIndexOfPosition(int position) const { return palette_.value(position, 0); }

  // ---- shelf marks (the row letters on the uprights) ----
  // The mark under a viewport point: the line (shelf row) it names, or -1.
  int letterAt(const QPoint& viewportPoint) const;
  QRect letterRect(int bay, int line) const;  // viewport coordinates
  // Scrolls so that this shelf row is at the top (as far as the wall allows) and makes its first book current.
  void jumpToLine(int line);

  // ---- hover ----
  int hoveredRow() const { return hoveredRow_; }
  void setHoveredRow(int modelRow);  // -1 = none; the pull-out eases in over tokens().hoverMs
  double hoverAmount() const { return hoverAmount_; }
  void finishHoverAnimation();
  QString toolTipFor(int modelRow) const;
  // The card with the title, author and percent read (a small window of its own, in the theme's colours).
  void showTipFor(int modelRow, const QPoint& globalPos);
  void hideTip();
  QWidget* tipCard() const;

  // The painted spine (with its contact shadow) of a model row, as cached; spineOrigin is where the spine's top-left
  // sits inside it.
  QPixmap spinePixmap(int modelRow) const;
  static QPoint spineOrigin() { return {kMarginLeft, kMarginTop}; }
  int cachedSpines() const { return int(spines_.count()); }

  // QAbstractItemView
  QModelIndex indexAt(const QPoint& point) const override;
  void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override;
  QRect visualRect(const QModelIndex& index) const override;

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  bool viewportEvent(QEvent* event) override;
  QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override;
  int horizontalOffset() const override { return 0; }
  int verticalOffset() const override;
  bool isIndexHidden(const QModelIndex&) const override { return false; }
  void setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags flags) override;
  QRegion visualRegionForSelection(const QItemSelection& selection) const override;
  void scrollContentsBy(int dx, int dy) override;
  void updateGeometries() override;
  void startDrag(Qt::DropActions supportedActions) override;
  void changeEvent(QEvent* event) override;

 protected slots:
  void reset() override;
  void dataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight, const QList<int>& roles = {}) override;
  void rowsInserted(const QModelIndex& parent, int start, int end) override;
  void rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) override;

 private:
  static constexpr int kMarginLeft = 2;
  static constexpr int kMarginTop = 2;
  static constexpr int kMarginRight = 2;

  void rebuild();
  void relayout();
  void dropCaches();
  int sectionHeight() const { return layout_.wall.sectionRows * layout_.rowHeight; }
  const QPixmap& wallPixmap() const;
  const QPixmap& lightPixmap() const;
  const QPixmap& vignettePixmap() const;
  QPixmap renderSpine(const BookRecord& book, double progress, int paletteIndex) const;
  void paintSpine(QPainter& p, int position, bool lifted);
  void paintLetters(QPainter& p, const QRect& dirty);
  void paintProp(QPainter& p);
  void paintLadder(QPainter& p);
  void paintEmpty(QPainter& p);
  int positionAt(const QPoint& viewportPoint) const;
  QRect contentRect(int position) const { return layout_.rects.value(position); }
  QRect viewportRect(int position) const;
  QRect hoverDirtyRect(int position) const;

  BookListModel* books_ = nullptr;
  const ShelfTokens* tokens_;
  QVector<int> order_;     // shelf position -> model row
  QVector<int> posOf_;     // model row -> shelf position
  QVector<int> palette_;   // shelf position -> palette index (never three of one colour in a row)
  shelf::Layout layout_;
  int layoutWidth_ = -1;
  int layoutHeight_ = -1;
  bool props_ = true;
  mutable QCache<qint64, QPixmap> spines_{900};
  mutable QPixmap wall_, light_, vignette_, atlas_;
  mutable QSize wallKey_, vignetteKey_;
  mutable qreal cacheDpr_ = 0;
  mutable QPixmap hoverBright_;
  mutable int hoverBrightRow_ = -1;
  int hoveredRow_ = -1;
  double hoverAmount_ = 0;
  QVariantAnimation* hoverAnim_;
  QLabel* tip_ = nullptr;
};

}  // namespace zreader
