#pragma once

#include <QHash>
#include <QImage>
#include <QPainter>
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

  // ---- bright covers on dark and sepia (Designer v2.1, change 5) ----
  // A cover whose average luminance is above 0.85 (the white NAS covers) glares on a dark or sepia page, so it gets
  // a dimming overlay rgba(20,12,6,.22) and a 1 px border rgba(0,0,0,.4). Other covers are never touched (a cover's own
  // artwork stays as the book made it).
  static constexpr double kBrightLuminance = 0.85;
  static QColor dimOverlay() { return QColor(20, 12, 6, 56); }     // .22
  static QColor dimBorder() { return QColor(0, 0, 0, 102); }       // .40
  // Mean relative luminance (0..1: Rec. 709 weights on the 8-bit channel values, transparent pixels skipped) of an image,
  // sampled from a small copy.
  static double averageLuminance(const QImage& image);
  static bool isBright(double luminance) { return luminance > kBrightLuminance; }
  // The themes whose pages the dimming applies to: "dark" and "sepia" (not light, not zterminal).
  static bool dimsOnTheme(const QString& themeId);
  // Paints the overlay over `cover` and the border just inside its edge.
  static void paintDim(QPainter* painter, const QRect& cover);
  // Dimming applies to bright covers only when switched on for the theme (LibraryWidget does it on every theme change).
  void setDimBrightCovers(bool on);
  bool dimBrightCovers() const { return dimBright_; }

 private:
  bool dimsCover(const QPixmap& pm) const;
  bool compact_;
  bool dimBright_ = false;
  mutable QHash<qint64, bool> brightCache_;  // by QPixmap::cacheKey()
};

}  // namespace zreader
