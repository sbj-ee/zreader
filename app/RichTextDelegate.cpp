#include "RichTextDelegate.hpp"

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QStyle>
#include <QWidget>

#include <cmath>
#include <QTextDocument>

namespace zreader {

namespace {
constexpr int kRowPadding = 3;  // above and below the text
void prepare(QTextDocument& doc, const QStyleOptionViewItem& option, const QModelIndex& index, int width) {
  doc.setDefaultFont(option.font);
  doc.setHtml(index.data(Qt::DisplayRole).toString());
  doc.setTextWidth(width);
  doc.setDocumentMargin(4);
}
}  // namespace

QSize RichTextDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
  // Rows size to their wrapped text. The width is the view's (option.rect is not set yet when the
  // view asks for a size hint), so long snippets wrap at the real width and the row grows to fit.
  const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
  int w = 260;
  if (view && view->viewport()) {
    w = std::max(80, view->viewport()->width());
  } else if (option.rect.width() > 0) {
    w = option.rect.width();
  }
  QTextDocument doc;
  prepare(doc, option, index, w);
  return QSize(w, int(std::ceil(doc.size().height())) + 2 * kRowPadding);
}

void RichTextDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
  QStyleOptionViewItem opt = option;
  initStyleOption(&opt, index);
  const QString html = opt.text;
  opt.text.clear();
  opt.widget->style()->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);
  QTextDocument doc;
  doc.setDefaultFont(option.font);
  doc.setHtml(html);
  doc.setTextWidth(option.rect.width());
  doc.setDocumentMargin(4);
  painter->save();
  painter->translate(option.rect.topLeft() + QPoint(0, kRowPadding));
  painter->setClipRect(QRect(0, 0, option.rect.width(), option.rect.height()));
  QAbstractTextDocumentLayout::PaintContext ctx;
  const bool selected = option.state & QStyle::State_Selected;
  ctx.palette.setColor(QPalette::Text, selected ? option.palette.color(QPalette::HighlightedText)
                                                : option.palette.color(QPalette::Text));
  doc.documentLayout()->draw(painter, ctx);
  painter->restore();
}

}  // namespace zreader
