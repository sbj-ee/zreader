#include "ReturnActivates.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QKeyEvent>

namespace zreader {

#ifdef Q_OS_MACOS
namespace {

class ReturnFilter : public QObject {
 public:
  using QObject::QObject;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() != QEvent::KeyPress) {
      return false;
    }
    const auto* key = static_cast<QKeyEvent*>(event);
    if ((key->key() != Qt::Key_Return && key->key() != Qt::Key_Enter) ||
        (key->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) {
      return false;
    }
    auto* view = static_cast<QAbstractItemView*>(watched);
    // An inline editor passes the Return that ends the edit up to the view: that one must not open anything.
    const QWidget* focus = QApplication::focusWidget();
    const QModelIndex current = view->currentIndex();
    if (!current.isValid() || (focus && focus != view && view->isAncestorOf(focus))) {
      return false;
    }
    emit view->activated(current);
    return true;
  }
};

}  // namespace

void returnActivates(QAbstractItemView* view) { view->installEventFilter(new ReturnFilter(view)); }
#else
void returnActivates(QAbstractItemView*) {}
#endif

}  // namespace zreader
