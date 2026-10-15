#include "Shortcuts.hpp"

#include <QAction>
#include <QSettings>

namespace zreader {

namespace {
QString key(const QString& id) { return QStringLiteral("shortcuts/") + id; }
}  // namespace

void ShortcutRegistry::add(QAction* action, const QString& id, ShortcutScope scope) {
  if (!action || id.isEmpty() || byId_.contains(id)) {
    return;
  }
  action->setObjectName(id);
  actions_.append(action);
  byId_.insert(id, action);
  entries_.insert(id, Entry{action->shortcuts(), scope});
}

QAction* ShortcutRegistry::action(const QString& id) const { return byId_.value(id, nullptr); }

QString ShortcutRegistry::idOf(const QAction* action) const {
  for (auto it = byId_.cbegin(); it != byId_.cend(); ++it) {
    if (it.value() == action) {
      return it.key();
    }
  }
  return {};
}

QList<QKeySequence> ShortcutRegistry::defaults(const QString& id) const { return entries_.value(id).defaults; }

bool ShortcutRegistry::isCustomised(const QString& id) const {
  const QAction* a = action(id);
  return a && a->shortcuts() != defaults(id);
}

void ShortcutRegistry::load(const QSettings& settings) {
  for (QAction* a : std::as_const(actions_)) {
    const QString k = key(a->objectName());
    if (!settings.contains(k)) {
      continue;
    }
    const QString text = settings.value(k).toString();
    const QKeySequence seq = QKeySequence::fromString(text, QKeySequence::PortableText);
    // A saved value that now collides with another action is ignored (the default stays).
    if (!seq.isEmpty() && !conflictFor(a->objectName(), seq).isEmpty()) {
      continue;
    }
    a->setShortcuts(seq.isEmpty() ? QList<QKeySequence>() : QList<QKeySequence>{seq});
  }
}

QString ShortcutRegistry::conflictFor(const QString& id, const QKeySequence& sequence) const {
  if (sequence.isEmpty()) {
    return {};
  }
  const ShortcutScope mine = entries_.value(id).scope;
  for (QAction* other : std::as_const(actions_)) {
    const QString oid = other->objectName();
    if (oid == id || !overlaps(mine, entries_.value(oid).scope)) {
      continue;
    }
    if (other->shortcuts().contains(sequence)) {
      return oid;
    }
  }
  return {};
}

bool ShortcutRegistry::setShortcut(QSettings& settings, const QString& id, const QKeySequence& sequence,
                                   QString* conflictId) {
  QAction* a = action(id);
  if (!a) {
    return false;
  }
  const QString conflict = conflictFor(id, sequence);
  if (conflictId) {
    *conflictId = conflict;
  }
  if (!conflict.isEmpty()) {
    return false;
  }
  const QList<QKeySequence> list = sequence.isEmpty() ? QList<QKeySequence>() : QList<QKeySequence>{sequence};
  a->setShortcuts(list);
  if (list == defaults(id)) {
    settings.remove(key(id));
  } else {
    settings.setValue(key(id), sequence.toString(QKeySequence::PortableText));
  }
  return true;
}

void ShortcutRegistry::reset(QSettings& settings, const QString& id) {
  if (QAction* a = action(id)) {
    a->setShortcuts(defaults(id));
    settings.remove(key(id));
  }
}

void ShortcutRegistry::resetAll(QSettings& settings) {
  for (QAction* a : std::as_const(actions_)) {
    a->setShortcuts(defaults(a->objectName()));
    settings.remove(key(a->objectName()));
  }
}

}  // namespace zreader
