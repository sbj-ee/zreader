// ReaderWidget's read-aloud part: hands the chapter to the speech engine sentence by sentence, marks the sentence
// being spoken, follows it through the pages and carries on into the next chapter.

#include "ReaderWidget.hpp"

#include "SpeechEngine.hpp"

#include <QAction>
#include <QHideEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPointer>
#include <QWebEnginePage>
#include <QWebEngineScript>

#include <algorithm>

namespace zreader {
namespace {
constexpr double kSpeedStep = 0.25;
}

void ReaderWidget::buildSpeechActions() {
  readAloudMenu_ = new QMenu(tr("Read aloud"), this);
  readAloudMenu_->setObjectName(QStringLiteral("readAloudMenu"));
  const auto make = [this](const QString& text, const QKeySequence& key) {
    auto* action = new QAction(text, this);
    action->setShortcut(key);
    action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(action);
    readAloudMenu_->addAction(action);
    return action;
  };
  readAction_ = make(tr("Read aloud"), Qt::CTRL | Qt::SHIFT | Qt::Key_S);
  readAction_->setProperty("shortcutLabel", tr("Read aloud, pause or resume"));
  stopReadingAction_ = make(tr("Stop reading"), Qt::CTRL | Qt::SHIFT | Qt::Key_X);
  previousSentenceAction_ = make(tr("Previous sentence"), Qt::CTRL | Qt::SHIFT | Qt::Key_Left);
  nextSentenceAction_ = make(tr("Next sentence"), Qt::CTRL | Qt::SHIFT | Qt::Key_Right);
  fasterAction_ = make(tr("Read faster"), Qt::CTRL | Qt::SHIFT | Qt::Key_Up);
  slowerAction_ = make(tr("Read slower"), Qt::CTRL | Qt::SHIFT | Qt::Key_Down);
  connect(readAction_, &QAction::triggered, this, &ReaderWidget::toggleReadAloud);
  connect(stopReadingAction_, &QAction::triggered, this, &ReaderWidget::stopReading);
  connect(previousSentenceAction_, &QAction::triggered, this, [this] {
    if (speech_) {
      speech_->previous();
    }
  });
  connect(nextSentenceAction_, &QAction::triggered, this, [this] {
    if (speech_) {
      speech_->next();
    }
  });
  connect(fasterAction_, &QAction::triggered, this, [this] { changeSpeed(kSpeedStep); });
  connect(slowerAction_, &QAction::triggered, this, [this] { changeSpeed(-kSpeedStep); });
  updateSpeechActions();
}

void ReaderWidget::setSpeechEngine(SpeechEngine* engine) {
  speech_ = engine;
  speech_->setParent(this);
  // Skipping sentences while paused also moves the mark.
  const auto follow = [this] {
    if (speech_->state() == SpeechEngine::State::Paused) {
      markSpoken(speech_->current());
    }
  };
  connect(speech_, &SpeechEngine::sentenceStarted, this, &ReaderWidget::markSpoken);
  connect(speech_, &SpeechEngine::stateChanged, this, &ReaderWidget::updateSpeechActions);
  connect(nextSentenceAction_, &QAction::triggered, this, follow);
  connect(previousSentenceAction_, &QAction::triggered, this, follow);
  connect(speech_, &SpeechEngine::finished, this, &ReaderWidget::readNextChapter);
  connect(speech_, &SpeechEngine::failed, this, [this](const QString& message) {
    stopReading();
    emit statusMessage(tr("Read aloud needs Piper. %1").arg(message));
  });
  updateSpeechActions();
}

bool ReaderWidget::isReadingAloud() const {
  return speechPreparing_ || speechAdvancing_ || (speech_ && speech_->state() != SpeechEngine::State::Stopped);
}

void ReaderWidget::updateSpeechActions() {
  const bool reading = isReadingAloud();
  const bool paused = speech_ && speech_->state() == SpeechEngine::State::Paused;
  readAction_->setText(!reading ? tr("Read aloud") : paused ? tr("Resume reading") : tr("Pause reading"));
  for (QAction* a : readAloudMenu_->actions()) {
    a->setVisible(speech_ != nullptr);
  }
  for (QAction* a : {stopReadingAction_, previousSentenceAction_, nextSentenceAction_}) {
    a->setEnabled(reading);
  }
  stopReadingAction_->setVisible(speech_ != nullptr && reading);  // room on the toolbar
  readAloudMenu_->menuAction()->setVisible(speech_ != nullptr);
}

void ReaderWidget::toggleReadAloud() {
  if (!speech_ || !book_) {
    return;
  }
  if (speechPreparing_ || speechAdvancing_) {
    stopReading();
  } else if (speech_->state() == SpeechEngine::State::Stopped) {
    startReading(false);
  } else if (speech_->state() == SpeechEngine::State::Paused) {
    speech_->resume();
  } else {
    speech_->pause();
  }
}

void ReaderWidget::stopReading() {
  const bool was = isReadingAloud();
  ++speechSerial_;
  speechPreparing_ = false;
  speechAdvancing_ = false;
  if (!speech_ || !was) {
    return;
  }
  speech_->stop();
  if (page()) {
    page()->runJavaScript(QStringLiteral("window.__zr && window.__zr.unspeak();"), QWebEngineScript::ApplicationWorld);
  }
  updateSpeechActions();
}

void ReaderWidget::startReading(bool fromChapterStart) {
  speechAdvancing_ = false;
  speechPreparing_ = true;
  updateSpeechActions();
  const QPointer<ReaderWidget> self(this);
  const quint64 serial = ++speechSerial_;
  page()->runJavaScript(
      QStringLiteral("window.__zr ? JSON.stringify(window.__zr.speechSource()) : ''"), QWebEngineScript::ApplicationWorld,
      [self, serial, fromChapterStart](const QVariant& v) {
        ReaderWidget* w = self.data();
        if (!w || serial != w->speechSerial_ || !w->book_) {
          return;
        }
        w->speechPreparing_ = false;
        const QJsonObject o = QJsonDocument::fromJson(v.toString().toUtf8()).object();
        QList<TextSpan> equations;
        for (const QJsonValue& span : o.value(QStringLiteral("math")).toArray()) {
          equations.append({span.toArray().at(0).toInteger(), span.toArray().at(1).toInteger()});
        }
        const QList<Sentence> sentences = splitChapter(o.value(QStringLiteral("text")).toString(), equations);
        // The sentence holding the starting point, or the first after it.
        const qint64 from = fromChapterStart ? 0 : o.value(QStringLiteral("from")).toInteger();
        const auto first = std::find_if(sentences.cbegin(), sentences.cend(),
                                        [from](const Sentence& s) { return s.end > from; });
        w->speech_->setSentences(sentences);
        if (first == sentences.cend()) {
          w->readNextChapter();  // a picture or a title page: nothing to say here
          return;
        }
        w->speech_->play(static_cast<int>(first - sentences.cbegin()));
        w->updateSpeechActions();
      });
}

void ReaderWidget::markSpoken(int index) {
  if (!book_ || !speech_ || index < 0 || index >= speech_->sentences().size()) {
    return;
  }
  const Sentence& sentence = speech_->sentences().at(index);
  page()->runJavaScript(
      QStringLiteral("window.__zr && window.__zr.speakMark(%1, %2);").arg(sentence.start).arg(sentence.end),
      QWebEngineScript::ApplicationWorld);
}

void ReaderWidget::readNextChapter() {
  const int next = nextLinear(spineIndex_, +1);
  if (next < 0) {
    stopReading();
    page()->runJavaScript(QStringLiteral("window.__zr && window.__zr.unspeak();"), QWebEngineScript::ApplicationWorld);
    updateSpeechActions();
    emit statusMessage(tr("Read to the end of the book."));
    return;
  }
  speechAdvancing_ = true;
  updateSpeechActions();
  speechNavigating_ = true;
  navigateToSpine(next, 0, QString());
  speechNavigating_ = false;
}

void ReaderWidget::changeSpeed(double step) {
  if (!speech_) {
    return;
  }
  speech_->setSpeed(speech_->speed() + step);
  emit speechSpeedChanged(speech_->speed());
  emit statusMessage(tr("Reading speed %1×").arg(speech_->speed()));
}

void ReaderWidget::hideEvent(QHideEvent* event) {
  if (!event->spontaneous()) {  // minimising the window goes on reading
    stopReading();
  }
  QWidget::hideEvent(event);
}

}  // namespace zreader
