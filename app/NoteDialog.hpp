#pragma once

#include <QDialog>

class QButtonGroup;
class QPlainTextEdit;
class QToolButton;

namespace zreader {

// Edits the note on a highlight (with its colour) or on a bookmark (no colour). Shows the quoted text above the
// note box. Ctrl+Enter accepts.
class NoteDialog : public QDialog {
  Q_OBJECT
 public:
  // `color` empty = no colour row (bookmarks).
  NoteDialog(const QString& title, const QString& quote, const QString& note, const QString& color,
             QWidget* parent = nullptr);
  QPlainTextEdit* editor() const { return edit_; }
  QString note() const;
  QString color() const;
  void setColor(const QString& color);
  QList<QToolButton*> colorButtons() const { return buttons_; }

 private:
  QPlainTextEdit* edit_ = nullptr;
  QButtonGroup* group_ = nullptr;
  QList<QToolButton*> buttons_;
};

}  // namespace zreader
