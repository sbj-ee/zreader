#pragma once

#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QString>

class QAction;
class QSettings;

namespace zreader {

// Where an action's shortcut is live. Two actions may share a key sequence when their scopes cannot be active
// together (Ctrl+F is "find in library" on the library page and "search in book" in the reader).
enum class ShortcutScope { Global, Library, Reader };

// The actions whose keyboard shortcut the user can change (Preferences > Shortcuts). Every action has a stable
// id; a changed shortcut is kept in the settings file as "shortcuts/<id>" (portable text, empty = no shortcut)
// and only when it differs from the built-in default.
class ShortcutRegistry {
 public:
  // Registers an action under `id` (also its objectName) and remembers its current shortcuts as the defaults.
  void add(QAction* action, const QString& id, ShortcutScope scope);

  const QList<QAction*>& actions() const { return actions_; }
  QAction* action(const QString& id) const;
  QString idOf(const QAction* action) const;
  QList<QKeySequence> defaults(const QString& id) const;
  bool isCustomised(const QString& id) const;

  // Applies every saved override.
  void load(const QSettings& settings);
  // Gives the action one shortcut (empty = none), applies and stores it. Fails, changing nothing, when another
  // action in an overlapping scope already uses the sequence: the returned id is that action's, else empty.
  bool setShortcut(QSettings& settings, const QString& id, const QKeySequence& sequence, QString* conflictId = nullptr);
  void reset(QSettings& settings, const QString& id);
  void resetAll(QSettings& settings);

  // The id of an action (other than `id`) that uses `sequence` in an overlapping scope, or empty.
  QString conflictFor(const QString& id, const QKeySequence& sequence) const;

 private:
  struct Entry {
    QList<QKeySequence> defaults;
    ShortcutScope scope = ShortcutScope::Global;
  };
  static bool overlaps(ShortcutScope a, ShortcutScope b) {
    return a == ShortcutScope::Global || b == ShortcutScope::Global || a == b;
  }
  QList<QAction*> actions_;
  QHash<QString, QAction*> byId_;
  QHash<QString, Entry> entries_;
};

}  // namespace zreader
