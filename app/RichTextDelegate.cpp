#include "RichTextDelegate.hpp"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QStyle>
#include <QWidget>
#include <QTextDocument>

namespace zreader {

namespace {
void prepare(QTextDocument& doc, const QStyleOptionViewItem& option, const QModelIndex& index, int width) {
  doc.setDefaultFont(option.font);
  doc.setHtml(index.data(Qt::DisplayRole).toString());
  doc.setTextWidth(width);
  doc.setDocumentMargin(4);
}
}  // namespace

QSize RichTextDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
  QTextDocument doc;
  const int w = option.rect.width() > 0 ? option.rect.width() : 260;
  prepare(doc, option, index, w);
  return QSize(w, int(doc.size().height()) + 4);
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
  painter->translate(option.rect.topLeft());
  painter->setClipRect(QRect(0, 0, option.rect.width(), option.rect.height()));
  QAbstractTextDocumentLayout::PaintContext ctx;
  const bool selected = option.state & QStyle::State_Selected;
  ctx.palette.setColor(QPalette::Text, selected ? option.palette.color(QPalette::HighlightedText)
                                                : option.palette.color(QPalette::Text));
  doc.documentLayout()->draw(painter, ctx);
  painter->restore();
}

}  // namespace zreader
