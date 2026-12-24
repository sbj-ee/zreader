// PdfReaderWidget's read-aloud part: gets each page's sentences (running headers and page numbers left out,
// equations said as a word), marks the one being spoken and carries on over the pages.

#include "PdfReaderWidget.hpp"

#include "PdfSpeech.hpp"
#include "SpeechActions.hpp"
#include "SpeechEngine.hpp"

#include <QAction>
#include <QHideEvent>
#include <QMenu>
#include <QToolButton>

#include <algorithm>

namespace zreader {
namespace {
constexpr double kSpeedStep = 0.25;
constexpr int kNeighbours = 2;  // pages on each side looked at for running headers
}  // namespace

void PdfReaderWidget::buildSpeechActions() {
  speechActions_ = new SpeechActions(this);
  connect(speechActions_->read, &QAction::triggered, this, &PdfReaderWidget::toggleReadAloud);
  connect(speechActions_->stop, &QAction::triggered, this, &PdfReaderWidget::stopReading);
  const auto skip = [this](int direction) {
    SpeechEngine* const engine = speech_;
    if (!speechActive_ || !engine) {
      return;
    }
    direction > 0 ? engine->next() : engine->previous();
    if (speechActive_ && engine->state() == SpeechEngine::State::Paused) {
      markSpoken(engine->current());
    }
  };
  connect(speechActions_->previous, &QAction::triggered, this, [skip] { skip(-1); });
  connect(speechActions_->next, &QAction::triggered, this, [skip] { skip(+1); });
  connect(speechActions_->faster, &QAction::triggered, this, [this] { changeSpeed(kSpeedStep); });
  connect(speechActions_->slower, &QAction::triggered, this, [this] { changeSpeed(-kSpeedStep); });
}

// The engine may be shared with the ePub reader: this widget answers only while it is the one reading.
void PdfReaderWidget::setSpeechEngine(SpeechEngine* engine) {
  speech_ = engine;
  if (!engine->parent()) {
    engine->setParent(this);
  }
  connect(engine, &SpeechEngine::sentenceStarted, this, [this](int index) {
    if (speechActive_) {
      markSpoken(index);
    }
  });
  connect(engine, &SpeechEngine::stateChanged, this, &PdfReaderWidget::updateSpeechActions);
  connect(engine, &SpeechEngine::finished, this, [this] {
    if (speechActive_) {
      readFrom(speechPage_ + 1, 0);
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

QAction* PdfReaderWidget::readAloudAction() const { return speechActions_->read; }
QAction* PdfReaderWidget::stopReadingAction() const { return speechActions_->stop; }
QMenu* PdfReaderWidget::readAloudMenu() const { return speechActions_->menu; }

void PdfReaderWidget::updateSpeechActions() {
  SpeechEngine* const engine = speech_;
  speechActions_->update(engine != nullptr, speechActive_,
                         speechActive_ && engine && engine->state() == SpeechEngine::State::Paused);
}

void PdfReaderWidget::toggleReadAloud() {
  SpeechEngine* const engine = speech_;
  if (!engine || !book_) {
    return;
  }
  if (speechActive_) {
    engine->state() == SpeechEngine::State::Paused ? engine->resume() : engine->pause();
    return;
  }
  // From the selection, else from the first line in view.
  int page = view_->selectionPage();
  qint64 from = 0;
  if (page >= 0 && !view_->selectedText().isEmpty()) {
    from = book_->anchorText(page).fromRaw(view_->selectionStart());
    view_->clearSelection();
  } else {
    page = view_->currentPage();
    const double top = view_->currentPageY();
    const PdfPageText text = book_->anchorText(page);
    from = text.text.size();
    for (const PdfLine& line : book_->lines(page, text)) {
      if (line.bottom > top) {
        from = std::min<qint64>(from, line.start);
      }
    }
  }
  speechActive_ = true;
  readFrom(page, from);
}

// Starts with the sentence holding position `from` of `page`, or the first after it, on this page or a later one.
void PdfReaderWidget::readFrom(int page, qint64 from) {
  SpeechEngine* const engine = speech_;
  const auto load = [this](int p) {
    const PdfPageText text = book_->anchorText(p);
    return PdfSpeechPage{text.text, book_->lines(p, text)};
  };
  for (; page < book_->pageCount(); ++page, from = 0) {
    QList<PdfSpeechPage> neighbours;
    for (int n = std::max(0, page - kNeighbours); n <= std::min(book_->pageCount() - 1, page + kNeighbours); ++n) {
      if (n != page) {
        neighbours << load(n);
      }
    }
    const QList<Sentence> sentences = splitPdfPage(load(page), neighbours);
    const auto first = std::find_if(sentences.cbegin(), sentences.cend(),
                                    [from](const Sentence& s) { return s.end > from; });
    if (first != sentences.cend()) {
      speechPage_ = page;
      engine->setSentences(sentences);
      engine->play(static_cast<int>(first - sentences.cbegin()));
      updateSpeechActions();
      return;
    }
  }
  stopReading();
  emit statusMessage(tr("Read to the end of the document."));
}

void PdfReaderWidget::markSpoken(int index) {
  SpeechEngine* const engine = speech_;
  if (!book_ || !engine || index < 0 || index >= engine->sentences().size()) {
    return;
  }
  const Sentence& sentence = engine->sentences().at(index);
  const PdfPageText text = book_->anchorText(speechPage_);
  view_->setSpoken(speechPage_, text.toRawStart(sentence.start), text.toRawEnd(sentence.end));
}

void PdfReaderWidget::stopReading() {
  SpeechEngine* const engine = speech_;
  if (!speechActive_) {
    return;
  }
  speechActive_ = false;
  if (engine) {
    engine->stop();
  }
  view_->setSpoken(-1, 0, 0);
  updateSpeechActions();
}

void PdfReaderWidget::changeSpeed(double step) {
  SpeechEngine* const engine = speech_;
  if (!engine) {
    return;
  }
  engine->setSpeed(engine->speed() + step);
  emit speechSpeedChanged(engine->speed());
  emit statusMessage(tr("Reading speed %1×").arg(engine->speed()));
}

void PdfReaderWidget::hideEvent(QHideEvent* event) {
  if (!event->spontaneous()) {  // minimising the window goes on reading
    stopReading();
  }
  QWidget::hideEvent(event);
}

}  // namespace zreader
