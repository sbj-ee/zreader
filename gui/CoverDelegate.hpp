#pragma once

#include <QStyledItemDelegate>

namespace zreader {

// Paints a book as a tile: the cover (or the generated tile), a thin progress
// bar over its bottom edge, then the title and author. Used by the cover grid
// and the "Continue reading" shelf (compact = smaller tiles).
class CoverDelegate : public QStyledItemDelegate {
  Q_OBJECT
 public:
  explicit CoverDelegate(bool compact = false, QObject* parent = nullptr);

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
  void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

  static QSize tileSize(bool compact);
  static int coverHeight(bool compact);

 private:
  bool compact_;
};

}  // namespace zreader
