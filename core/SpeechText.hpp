#pragma once

// Book text cut into the sentences that are read aloud, one at a time.
//
// Each sentence keeps its place in the text it came from (UTF-16 offsets, the ones highlights use), so it can be
// marked on the page while it is spoken. What is handed to the voice (`spoken`) may differ from that stretch of text:
// whitespace is collapsed and abbreviations are written out, because a voice takes "Fig. 3.2" for two sentences.

#include <QList>
#include <QString>

namespace zreader {

enum class TextLayout {
  Chapter,  // ePub chapter text: every newline ends a sentence (paragraphs, forced breaks)
  Page,     // PDF page text: a newline is where a line wraps, unless the line is clearly the end of a block
};

struct Sentence {
  qsizetype start = 0;
  qsizetype end = 0;  // exclusive
  QString spoken;
  bool operator==(const Sentence&) const = default;
};

// Longer sentences are cut at a semicolon, colon, comma or space, so the voice starts without a long wait.
constexpr qsizetype kMaxSentenceLength = 500;

struct TextSpan {
  qsizetype start = 0;
  qsizetype end = 0;  // exclusive
};

// A stretch of text to be said as `spoken` instead; nothing is said for an empty one.
struct TextReplacement {
  TextSpan span;
  QString spoken;
};

// Splits `text` as it reads with the replacements made. Sentence positions stay those of `text`. The replacements
// are in order and do not overlap.
QList<Sentence> splitReplacing(const QString& text, const QList<TextReplacement>& replacements, TextLayout layout);

// The sentences of chapter text in which the given stretches are equations: each is read as the word "equation"
// instead of its symbols. Sentence positions stay those of `text`. `equations` are in order and do not overlap.
QList<Sentence> splitChapter(const QString& text, const QList<TextSpan>& equations);

// In reading order. Stretches with nothing to say (no letter and no digit) are left out.
QList<Sentence> splitSentences(const QString& text, TextLayout layout);

}  // namespace zreader
