#pragma once

// The read-aloud actions of a reader: the same texts, keys and enabled states for ePub and PDF.

#include <QList>
#include <QObject>

class QAction;
class QMenu;
class QWidget;

namespace zreader {

class SpeechActions : public QObject {
  Q_OBJECT
 public:
  // The actions' shortcuts work anywhere within `owner`.
  explicit SpeechActions(QWidget* owner);

  QAction* read = nullptr;  // read aloud, pause, resume
  QAction* stop = nullptr;  // shown only while reading, to leave room on the toolbar
  QAction* previous = nullptr;
  QAction* next = nullptr;
  QAction* faster = nullptr;
  QAction* slower = nullptr;
  QMenu* menu = nullptr;  // all of them

  QList<QAction*> all() const;
  // Without an engine (a build without sound) everything is hidden.
  void update(bool available, bool reading, bool paused);
};

}  // namespace zreader
