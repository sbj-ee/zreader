#include "CoverDelegate.hpp"

#include "BookListModel.hpp"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace zreader {

CoverDelegate::CoverDelegate(bool compact, QObject* parent) : QStyledItemDelegate(parent), compact_(compact) {}

QSize CoverDelegate::tileSize(bool compact) { return compact ? QSize(124, 214) : QSize(172, 300); }
int CoverDelegate::coverHeight(bool compact) { return compact ? 150 : 222; }

double CoverDelegate::averageLuminance(const QImage& image) {
  if (image.isNull()) {
    return 0.0;
  }
  const QImage small = image.scaled(24, 36, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
  double sum = 0.0;
  double weight = 0.0;
  for (int y = 0; y < small.height(); ++y) {
    for (int x = 0; x < small.width(); ++x) {
      const QRgb px = small.pixel(x, y);
      const double a = qAlpha(px) / 255.0;
      if (a <= 0.0) {
        continue;
      }
      sum += a * (0.2126 * qRed(px) + 0.7152 * qGreen(px) + 0.0722 * qBlue(px)) / 255.0;
      weight += a;
    }
  }
  return weight > 0.0 ? sum / weight : 0.0;
}

bool CoverDelegate::dimsOnTheme(const QString& themeId) {
  return themeId == QLatin1String("dark") || themeId == QLatin1String("sepia");
}

void CoverDelegate::paintDim(QPainter* painter, const QRect& cover) {
  painter->save();
  painter->setPen(Qt::NoPen);
  painter->setBrush(dimOverlay());
  painter->drawRect(cover);
  painter->setBrush(Qt::NoBrush);
  painter->setPen(QPen(dimBorder(), 1));
  painter->drawRect(cover.adjusted(0, 0, -1, -1));
  painter->restore();
}

void CoverDelegate::setDimBrightCovers(bool on) { dimBright_ = on; }

bool CoverDelegate::dimsCover(const QPixmap& pm) const {
  if (!dimBright_ || pm.isNull()) {
    return false;
  }
  const qint64 key = pm.cacheKey();
  auto it = brightCache_.constFind(key);
  if (it == brightCache_.constEnd()) {
    if (brightCache_.size() > 4096) {
      brightCache_.clear();
    }
    it = brightCache_.insert(key, isBright(averageLuminance(pm.toImage())));
  }
  return it.value();
}

QSize CoverDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const { return tileSize(compact_); }

void CoverDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
  const QPalette& pal = option.palette;
  const QRect cell = option.rect.adjusted(4, 4, -4, -4);

  const bool selected = option.state & QStyle::State_Selected;
  if (selected) {
    painter->setPen(Qt::NoPen);
    painter->setBrush(pal.color(QPalette::Highlight));
    painter->drawRoundedRect(cell, 6, 6);
  } else if (option.state & QStyle::State_MouseOver) {
    QColor hover = pal.color(QPalette::Highlight);
    hover.setAlpha(60);
    painter->setPen(Qt::NoPen);
    painter->setBrush(hover);
    painter->drawRoundedRect(cell, 6, 6);
  }

  const int pad = 6;
  const QRect coverArea(cell.left() + pad, cell.top() + pad, cell.width() - 2 * pad, coverHeight(compact_));
  const QPixmap pm = index.data(BookListModel::CoverRole).value<QPixmap>();
  QRect coverRect = coverArea;
  if (!pm.isNull()) {
    QSize s = pm.size();
    s.scale(coverArea.size(), Qt::KeepAspectRatio);
    coverRect = QRect(coverArea.left() + (coverArea.width() - s.width()) / 2,
                      coverArea.bottom() - s.height() + 1, s.width(), s.height());
    painter->drawPixmap(coverRect, pm);
  } else {
    painter->setPen(pal.color(QPalette::Mid));
    painter->setBrush(pal.color(QPalette::AlternateBase));
    painter->drawRect(coverRect);
  }
  if (dimsCover(pm)) {
    paintDim(painter, coverRect);
  } else {
    painter->setPen(QPen(pal.color(QPalette::Mid), 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(coverRect.adjusted(0, 0, -1, -1));
  }

  const double progress = index.data(BookListModel::ProgressRole).toDouble();
  if (progress > 0.0) {
    const int barH = 4;
    QRect track(coverRect.left(), coverRect.bottom() - barH + 1, coverRect.width(), barH);
    painter->setPen(Qt::NoPen);
    QColor trackColor(0, 0, 0, 110);
    painter->setBrush(trackColor);
    painter->drawRect(track);
    painter->setBrush(QColor(0x00, 0xCD, 0x00));
    painter->drawRect(QRect(track.left(), track.top(), int(track.width() * std::min(1.0, progress)), barH));
  }

  // Format pill (0.4.0): "PDF", or "ePub + PDF" on a linked book, top-left on the cover.
  const QStringList formats = index.data(BookListModel::FormatsRole).toStringList();
  if (formats.contains(QStringLiteral("pdf"))) {
    const QString label = formats.contains(QStringLiteral("epub")) ? tr("ePub + PDF") : tr("PDF");
    QFont f = option.font;
    f.setPixelSize(10);
    f.setBold(true);
    const QFontMetrics fm(f);
    const QRect pill(coverRect.left() + 4, coverRect.top() + 4, fm.horizontalAdvance(label) + 10, fm.height() + 2);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(pal.color(QPalette::Highlight));
    painter->drawRoundedRect(pill, 3, 3);
    painter->setFont(f);
    painter->setPen(pal.color(QPalette::HighlightedText));
    painter->drawText(pill, Qt::AlignCenter, label);
    painter->restore();
  }

  if (index.data(BookListModel::MissingRole).toBool()) {
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(0, 0, 0, 150));
    painter->drawRect(coverRect);
    painter->setPen(Qt::white);
    painter->drawText(coverRect, Qt::AlignCenter, tr("file missing"));
  }

  const QColor textColor = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Text);
  const QColor mutedColor = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::PlaceholderText);
  QFont titleFont = option.font;
  titleFont.setBold(true);
  if (compact_) {
    titleFont.setPointSizeF(std::max(7.5, titleFont.pointSizeF() * 0.9));
  }
  const int textTop = coverArea.bottom() + 6;
  const QFontMetrics tfm(titleFont);
  const QRect titleRect(cell.left() + pad, textTop, cell.width() - 2 * pad, tfm.lineSpacing() * 2);
  painter->setFont(titleFont);
  painter->setPen(textColor);
  painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                    index.data(BookListModel::TitleRole).toString());

  QFont authorFont = option.font;
  if (compact_) {
    authorFont.setPointSizeF(std::max(7.0, authorFont.pointSizeF() * 0.85));
  }
  const QFontMetrics afm(authorFont);
  painter->setFont(authorFont);
  painter->setPen(mutedColor);
  const QRect authorRect(cell.left() + pad, titleRect.bottom() + 2, cell.width() - 2 * pad, afm.lineSpacing());
  painter->drawText(authorRect, Qt::AlignLeft | Qt::AlignTop,
                    afm.elidedText(index.data(BookListModel::AuthorRole).toString(), Qt::ElideRight,
                                   authorRect.width()));
  painter->restore();
}

}  // namespace zreader
