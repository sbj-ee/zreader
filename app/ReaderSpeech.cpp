// ReaderWidget's read-aloud part: hands the chapter to the speech engine sentence by sentence, marks the sentence
// being spoken, follows it through the pages and carries on into the next chapter.

#include "ReaderWidget.hpp"

#include "SpeechActions.hpp"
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
  speechActions_ = new SpeechActions(this);
  connect(speechActions_->read, &QAction::triggered, this, &ReaderWidget::toggleReadAloud);
  connect(speechActions_->stop, &QAction::triggered, this, &ReaderWidget::stopReading);
  const auto skip = [this](int direction) {
    SpeechEngine* const engine = speech_;
    if (!speechActive_ || !engine) {
      return;
    }
    direction > 0 ? engine->next() : engine->previous();
    if (speechActive_ && engine->state() == SpeechEngine::State::Paused) {
      markSpoken(engine->current());  // the mark follows while paused too
    }
  };
  connect(speechActions_->previous, &QAction::triggered, this, [skip] { skip(-1); });
  connect(speechActions_->next, &QAction::triggered, this, [skip] { skip(+1); });
  connect(speechActions_->faster, &QAction::triggered, this, [this] { changeSpeed(kSpeedStep); });
  connect(speechActions_->slower, &QAction::triggered, this, [this] { changeSpeed(-kSpeedStep); });
}

SpeechEngine* ReaderWidget::speechEngine() const { return speech_; }
QAction* ReaderWidget::readAloudAction() const { return speechActions_->read; }
QAction* ReaderWidget::stopReadingAction() const { return speechActions_->stop; }
QAction* ReaderWidget::nextSentenceAction() const { return speechActions_->next; }
QAction* ReaderWidget::previousSentenceAction() const { return speechActions_->previous; }
QAction* ReaderWidget::fasterAction() const { return speechActions_->faster; }
QAction* ReaderWidget::slowerAction() const { return speechActions_->slower; }
QMenu* ReaderWidget::readAloudMenu() const { return speechActions_->menu; }

// The engine may be shared with the PDF reader: this widget answers only while it is the one reading.
void ReaderWidget::setSpeechEngine(SpeechEngine* engine) {
  speech_ = engine;
  if (!engine->parent()) {
    engine->setParent(this);
  }
  connect(engine, &SpeechEngine::sentenceStarted, this, [this](int index) {
    if (speechActive_) {
      markSpoken(index);
    }
  });
  connect(engine, &SpeechEngine::stateChanged, this, &ReaderWidget::updateSpeechActions);
  connect(engine, &SpeechEngine::finished, this, [this] {
    if (speechActive_) {
      readNextChapter();
    }
  });
  connect(engine, &SpeechEngine::failed, this, [this](const QString& message) {
    if (speechActive_) {
      stopReading();
      emit statusMessage(tr("Read aloud needs Piper (see Preferences > Read Aloud). %1").arg(message));
    }
  });
  updateSpeechActions();
}

void ReaderWidget::updateSpeechActions() {
  SpeechEngine* const engine = speech_;
  speechActions_->update(engine != nullptr, speechActive_,
                         speechActive_ && engine && engine->state() == SpeechEngine::State::Paused);
}

void ReaderWidget::toggleReadAloud() {
  SpeechEngine* const engine = speech_;
  if (!engine || !book_) {
    return;
  }
  if (speechPreparing_ || speechAdvancing_) {
    stopReading();
  } else if (!speechActive_) {
    startReading(false);
  } else if (engine->state() == SpeechEngine::State::Paused) {
    engine->resume();
  } else {
    engine->pause();
  }
}

void ReaderWidget::stopReading() {
  SpeechEngine* const engine = speech_;
  ++speechSerial_;
  speechPreparing_ = false;
  speechAdvancing_ = false;
  if (!speechActive_) {
    return;
  }
  speechActive_ = false;
  if (engine) {
    engine->stop();
  }
  if (page()) {
    page()->runJavaScript(QStringLiteral("window.__zr && window.__zr.unspeak();"), QWebEngineScript::ApplicationWorld);
  }
  updateSpeechActions();
}

void ReaderWidget::startReading(bool fromChapterStart) {
  speechActive_ = true;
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
  SpeechEngine* const engine = speech_;
  if (!book_ || !engine || index < 0 || index >= engine->sentences().size()) {
    return;
  }
  const Sentence& sentence = engine->sentences().at(index);
  page()->runJavaScript(
      QStringLiteral("window.__zr && window.__zr.speakMark(%1, %2);").arg(sentence.start).arg(sentence.end),
      QWebEngineScript::ApplicationWorld);
}

void ReaderWidget::readNextChapter() {
  const int next = nextLinear(spineIndex_, +1);
  if (next < 0) {
    stopReading();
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
  SpeechEngine* const engine = speech_;
  if (!engine) {
    return;
  }
  engine->setSpeed(engine->speed() + step);
  emit speechSpeedChanged(engine->speed());
  emit statusMessage(tr("Reading speed %1×").arg(engine->speed()));
}

void ReaderWidget::hideEvent(QHideEvent* event) {
  if (!event->spontaneous()) {  // minimising the window goes on reading
    stopReading();
  }
  QWidget::hideEvent(event);
}

}  // namespace zreader
