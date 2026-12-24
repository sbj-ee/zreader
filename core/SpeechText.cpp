#include "SpeechText.hpp"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace zreader {
namespace {

// Written out, and never the end of a sentence: something always follows them.
const QHash<QString, QString>& expansions() {
  static const QHash<QString, QString> table = {
      {QStringLiteral("fig"), QStringLiteral("figure")},     {QStringLiteral("figs"), QStringLiteral("figures")},
      {QStringLiteral("eq"), QStringLiteral("equation")},    {QStringLiteral("eqs"), QStringLiteral("equations")},
      {QStringLiteral("sec"), QStringLiteral("section")},    {QStringLiteral("ch"), QStringLiteral("chapter")},
      {QStringLiteral("e.g"), QStringLiteral("for example")}, {QStringLiteral("i.e"), QStringLiteral("that is")},
      {QStringLiteral("vs"), QStringLiteral("versus")},      {QStringLiteral("cf"), QStringLiteral("compare")},
      {QStringLiteral("approx"), QStringLiteral("approximately")},
  };
  return table;
}

// Also never the end of a sentence; the voice knows how to say these.
const QSet<QString>& titles() {
  static const QSet<QString> set = {QStringLiteral("dr"), QStringLiteral("mr"),   QStringLiteral("mrs"),
                                    QStringLiteral("ms"), QStringLiteral("prof"), QStringLiteral("st")};
  return set;
}

// A capital and a full stop before one of these ends a sentence ("... at point A. The ..."); before another
// capitalised word it is someone's initial ("J. Smith").
const QSet<QString>& sentenceStarters() {
  static const QSet<QString> set = {
      QStringLiteral("A"),    QStringLiteral("An"),   QStringLiteral("The"),  QStringLiteral("This"),
      QStringLiteral("That"), QStringLiteral("It"),   QStringLiteral("In"),   QStringLiteral("If"),
      QStringLiteral("We"),   QStringLiteral("As"),   QStringLiteral("At"),   QStringLiteral("For"),
      QStringLiteral("Then"), QStringLiteral("Thus"), QStringLiteral("When"), QStringLiteral("However"),
  };
  return set;
}

bool isTerminator(QChar c) {
  return c == u'.' || c == u'?' || c == u'!' || c == QChar(0x2026);
}

bool isCloser(QChar c) {
  return c == u'"' || c == u'\'' || c == u')' || c == u']' || c == QChar(0x201D) || c == QChar(0x2019);
}

// The word (letters, and dots inside it, as in "e.g") that ends just before the full stop at `dot`.
QString wordBefore(const QString& text, qsizetype dot) {
  qsizetype i = dot;
  while (i > 0 && (text[i - 1].isLetter() || (text[i - 1] == u'.' && i > 1 && text[i - 2].isLetter()))) {
    --i;
  }
  return text.mid(i, dot - i);
}

// Whether the full stop at `dot`, followed by whitespace and then `next`, leaves the sentence open.
bool stopContinues(const QString& text, qsizetype blockStart, qsizetype dot, qsizetype next) {
  const QChar after = text[next];
  if (after.isLower()) {
    return true;
  }
  const QString word = wordBefore(text, dot);
  const QString lower = word.toLower();
  if (lower == QLatin1String("sec") || lower == QLatin1String("ch")) {
    return after.isDigit();  // "Sec. 3" is a section; "10 sec." is seconds and may end a sentence
  }
  if (expansions().contains(lower) || titles().contains(lower)) {
    return true;
  }
  if (lower == QLatin1String("no") || lower == QLatin1String("p") || lower == QLatin1String("pp")) {
    return after.isDigit();
  }
  if (word.isEmpty()) {
    // "1. Introduction": a number that opens its block numbers it.
    const QString head = text.mid(blockStart, dot - blockStart).trimmed();
    return !head.isEmpty() && std::all_of(head.begin(), head.end(), [](QChar c) { return c.isDigit(); });
  }
  if (word.size() == 1 && word[0].isUpper()) {
    qsizetype i = dot - 2;
    while (i >= blockStart && text[i].isSpace()) {
      --i;
    }
    if (i >= blockStart && text[i].isDigit()) {
      return false;  // a unit: "5 V."
    }
    qsizetype e = next;
    while (e < text.size() && text[e].isLetter()) {
      ++e;
    }
    return !sentenceStarters().contains(text.mid(next, e - next));
  }
  return false;
}

// The stretches of the text that no sentence may run across.
QList<std::pair<qsizetype, qsizetype>> blocks(const QString& text, TextLayout layout) {
  QList<std::pair<qsizetype, qsizetype>> lines;
  qsizetype longest = 0;
  for (qsizetype start = 0; start <= text.size();) {
    qsizetype end = text.indexOf(u'\n', start);
    if (end < 0) {
      end = text.size();
    }
    lines.append({start, end});
    longest = std::max(longest, end - start);
    start = end + 1;
  }
  if (layout == TextLayout::Chapter) {
    return lines;
  }
  QList<std::pair<qsizetype, qsizetype>> out;
  qsizetype open = -1;
  for (qsizetype i = 0; i < lines.size(); ++i) {
    const auto [start, end] = lines[i];
    const QStringView line = QStringView(text).mid(start, end - start).trimmed();
    if (line.isEmpty()) {
      open = -1;
      continue;
    }
    if (open < 0) {
      out.append({start, end});
      open = out.size() - 1;
    } else {
      out[open].second = end;
    }
    // A heading or the last line of a paragraph: much shorter than a full line, with a new start after it.
    if (i + 1 < lines.size() && line.size() * 5 < longest * 3 && !line.endsWith(u',')) {
      const QStringView next = QStringView(text).mid(lines[i + 1].first).trimmed();
      if (!next.isEmpty() && (next.front().isUpper() || next.front().isDigit())) {
        open = -1;
      }
    }
  }
  return out;
}

QString spokenForm(const QString& piece) {
  QString s = piece.simplified();
  s.remove(QChar(0x00AD));  // soft hyphen
  static const QRegularExpression abbreviation(
      QStringLiteral("(?<![\\p{L}.])(figs?|eqs?|(?:sec|ch)(?=\\.\\s*\\d)|e\\.g|i\\.e|vs|cf|approx)\\."),
      QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
  QString out;
  qsizetype done = 0;
  for (auto it = abbreviation.globalMatch(s); it.hasNext();) {
    const QRegularExpressionMatch m = it.next();
    const QString found = m.captured(1);
    QString full = expansions().value(found.toLower());
    if (found[0].isUpper()) {
      full[0] = full[0].toUpper();
    }
    out += QStringView(s).mid(done, m.capturedStart() - done);
    out += full;
    done = m.capturedEnd();
  }
  out += QStringView(s).mid(done);
  return out;
}

void add(QList<Sentence>& out, const QString& text, qsizetype start, qsizetype end) {
  while (start < end && text[start].isSpace()) {
    ++start;
  }
  while (end > start && text[end - 1].isSpace()) {
    --end;
  }
  while (end - start > kMaxSentenceLength) {
    qsizetype cut = -1;
    for (const QChar mark : {QChar(u';'), QChar(u':'), QChar(u','), QChar(u' ')}) {
      const qsizetype at = text.lastIndexOf(mark, start + kMaxSentenceLength - 1);
      if (at > start + kMaxSentenceLength / 4) {
        cut = at + 1;
        break;
      }
    }
    if (cut < 0) {
      cut = start + kMaxSentenceLength;
      if (text[cut - 1].isHighSurrogate()) {
        --cut;
      }
    }
    add(out, text, start, cut);
    start = cut;
    while (start < end && text[start].isSpace()) {
      ++start;
    }
  }
  const QString piece = text.mid(start, end - start);
  if (std::any_of(piece.begin(), piece.end(), [](QChar c) { return c.isLetterOrNumber(); })) {
    out.append({start, end, spokenForm(piece)});
  }
}

}  // namespace

QList<Sentence> splitSentences(const QString& text, TextLayout layout) {
  QList<Sentence> out;
  for (const auto& [blockStart, blockEnd] : blocks(text, layout)) {
    qsizetype start = blockStart;
    for (qsizetype i = blockStart; i < blockEnd; ++i) {
      if (!isTerminator(text[i])) {
        continue;
      }
      qsizetype end = i + 1;
      while (end < blockEnd && (isTerminator(text[end]) || isCloser(text[end]))) {
        ++end;
      }
      qsizetype next = end;
      while (next < blockEnd && text[next].isSpace()) {
        ++next;
      }
      // "3.2" has nothing after its stop but a digit: only whitespace or the end of the block can close a sentence.
      if (next < blockEnd && (next == end || (text[i] == u'.' && stopContinues(text, start, i, next)))) {
        continue;
      }
      add(out, text, start, end);
      start = end;
      i = end - 1;
    }
    add(out, text, start, blockEnd);
  }
  return out;
}

QList<Sentence> splitReplacing(const QString& text, const QList<TextReplacement>& replacements, TextLayout layout) {
  struct Replaced {
    qsizetype start, end;  // in the text to split
    TextSpan original;
  };
  QString said;
  QList<Replaced> replaced;
  qsizetype copied = 0;
  for (const auto& [span, spoken] : replacements) {
    if (span.start < copied || span.end > text.size() || span.end <= span.start) {
      continue;
    }
    said += text.mid(copied, span.start - copied);
    const qsizetype start = said.size();
    if (!spoken.isEmpty()) {
      if (!said.isEmpty() && said.back().isLetterOrNumber()) {
        said += u' ';
      }
      // On a page, a lower-case word after a full stop reads as more of the same sentence.
      const QString before = said.trimmed();
      const bool opens = layout == TextLayout::Page && !before.isEmpty() && QStringLiteral(".!?").contains(before.back());
      said += opens ? spoken.at(0).toUpper() + spoken.mid(1) : spoken;
      if (span.end < text.size() && text.at(span.end).isLetterOrNumber()) {
        said += u' ';
      }
    }
    replaced.append({start, said.size(), span});
    copied = span.end;
  }
  said += text.mid(copied);

  // A position in `said` as one in `text`; inside a replacement it is the replaced stretch's start or end.
  const auto original = [&replaced](qsizetype at, bool isEnd) {
    qsizetype shift = 0;
    for (const Replaced& r : replaced) {
      if (at < r.start || (isEnd && at == r.start)) {
        break;
      }
      if (at < r.end || (isEnd && at == r.end)) {
        return isEnd ? r.original.end : r.original.start;
      }
      shift = r.original.end - r.end;
    }
    return at + shift;
  };
  QList<Sentence> out = splitSentences(said, layout);
  for (Sentence& sentence : out) {
    sentence.start = original(sentence.start, false);
    sentence.end = original(sentence.end, true);
  }
  return out;
}

QList<Sentence> splitChapter(const QString& text, const QList<TextSpan>& equations) {
  QList<TextReplacement> replacements;
  for (const TextSpan& span : equations) {
    replacements.append({span, QStringLiteral("equation")});
  }
  return splitReplacing(text, replacements, TextLayout::Chapter);
}

}  // namespace zreader
