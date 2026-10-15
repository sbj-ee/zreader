#pragma once

#include <QStyledItemDelegate>

namespace zreader {

// Draws an item's Qt::DisplayRole as rich text (HTML), wrapped to the view's
// width. Used for the in-book search hits (snippet with the matches in bold).
class RichTextDelegate : public QStyledItemDelegate {
  Q_OBJECT
 public:
  using QStyledItemDelegate::QStyledItemDelegate;
  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
  void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

}  // namespace zreader
