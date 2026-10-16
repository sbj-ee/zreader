#pragma once

#include "BookListModel.hpp"
#include "ShelfLayout.hpp"
#include "StyleTokens.hpp"

#include <QAbstractItemView>
#include <QCache>
#include <QPixmap>
#include <QVariantAnimation>

namespace zreader {

// The Shelf view of the library: every book is a spine standing on a wooden shelf row. It is a real
// QAbstractItemView over the same BookListModel as the grid and the list, so selection, current item, keyboard
// navigation, activation (double-click / Enter), drag and the context menu behave as they do there. Nothing is
// created per book: only the visible rows are painted, from a bounded cache of spine pixmaps, so thousands of
// books stay fast. The look (colours, sizes) comes from ShelfTokens (gui/StyleTokens.hpp).
class SpineShelfView : public QAbstractItemView {
  Q_OBJECT
 public:
  explicit SpineShelfView(QWidget* parent = nullptr);

  void setModel(QAbstractItemModel* model) override;
  BookListModel* bookModel() const { return books_; }

  void setThemeId(const QString& themeId);
  QString themeId() const { return tokens_->themeId; }
  const ShelfTokens& tokens() const { return *tokens_; }

  // ---- geometry (public for tests and screenshots) ----
  const shelf::Layout& layout() const { return layout_; }
  // Shelf position (left to right, top to bottom) of a model row, and back.
  int positionOfRow(int modelRow) const;
  int rowAtPosition(int position) const;
  // The spine of a model row in viewport coordinates, at rest (without the hover lift).
  QRect spineRect(int modelRow) const;
  int spineCount() const { return int(order_.size()); }

  // ---- hover ----
  int hoveredRow() const { return hoveredRow_; }
  void setHoveredRow(int modelRow);  // -1 = none; the pull-out eases in over tokens().hoverMs
  double hoverAmount() const { return hoverAmount_; }
  void finishHoverAnimation();
  QString toolTipFor(int modelRow) const;

  // The painted spine (with its shadows) of a model row, as cached; spineOrigin is where the spine's top-left
  // sits inside it (the margin around the spine holds the shadows).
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
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;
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

  void rebuild();
  void relayout();
  QPixmap backdrop() const;
  QPixmap renderSpine(const BookRecord& book, double progress) const;
  void paintSpine(QPainter& p, int position, bool lifted);
  int positionAt(const QPoint& viewportPoint) const;
  QRect contentRect(int position) const { return layout_.rects.value(position); }
  QRect viewportRect(int position) const;

  BookListModel* books_ = nullptr;
  const ShelfTokens* tokens_;
  QVector<int> order_;   // shelf position -> model row
  QVector<int> posOf_;   // model row -> shelf position
  shelf::Layout layout_;
  int layoutWidth_ = -1;
  mutable QCache<qint64, QPixmap> spines_{900};
  mutable QPixmap backdrop_;
  mutable qreal backdropDpr_ = 0;
  mutable int backdropWidth_ = -1;
  int hoveredRow_ = -1;
  double hoverAmount_ = 0;
  QVariantAnimation* hoverAnim_;
};

}  // namespace zreader
