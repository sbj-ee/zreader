#include "SpeechActions.hpp"

#include <QAction>
#include <QMenu>
#include <QWidget>

namespace zreader {

SpeechActions::SpeechActions(QWidget* owner) : QObject(owner) {
  menu = new QMenu(tr("Read aloud"), owner);
  menu->setObjectName(QStringLiteral("readAloudMenu"));
  const auto make = [this, owner](const QString& text, const QKeySequence& key) {
    auto* action = new QAction(text, owner);
    action->setShortcut(key);
    action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    owner->addAction(action);
    menu->addAction(action);
    return action;
  };
  read = make(tr("Read aloud"), Qt::CTRL | Qt::SHIFT | Qt::Key_S);
  read->setProperty("shortcutLabel", tr("Read aloud, pause or resume"));
  stop = make(tr("Stop reading"), Qt::CTRL | Qt::SHIFT | Qt::Key_X);
  previous = make(tr("Previous sentence"), Qt::CTRL | Qt::SHIFT | Qt::Key_Left);
  next = make(tr("Next sentence"), Qt::CTRL | Qt::SHIFT | Qt::Key_Right);
  faster = make(tr("Read faster"), Qt::CTRL | Qt::SHIFT | Qt::Key_Up);
  slower = make(tr("Read slower"), Qt::CTRL | Qt::SHIFT | Qt::Key_Down);
  update(false, false, false);
}

QList<QAction*> SpeechActions::all() const { return {read, stop, previous, next, faster, slower}; }

void SpeechActions::update(bool available, bool reading, bool paused) {
  read->setText(!reading ? tr("Read aloud") : paused ? tr("Resume reading") : tr("Pause reading"));
  for (QAction* action : all()) {
    action->setVisible(available);
  }
  stop->setVisible(available && reading);
  for (QAction* action : {stop, previous, next}) {
    action->setEnabled(reading);
  }
  menu->menuAction()->setVisible(available);
}

}  // namespace zreader
