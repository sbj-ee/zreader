#include "PdfSpeech.hpp"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace zreader {
namespace {

// Where headers and footers live, as fractions of the page height. Only the two highest and two lowest lines of a
// page are considered.
constexpr double kHeaderZone = 0.15;
constexpr double kFooterZone = 0.83;

QList<qsizetype> marginLines(const PdfSpeechPage& page) {
  QList<qsizetype> order(page.lines.size());
  for (qsizetype i = 0; i < order.size(); ++i) {
    order[i] = i;
  }
  std::stable_sort(order.begin(), order.end(),
                   [&page](qsizetype a, qsizetype b) { return page.lines[a].top < page.lines[b].top; });
  QList<qsizetype> out;
  for (qsizetype k = 0; k < order.size(); ++k) {
    const PdfLine& line = page.lines[order[k]];
    if ((k < 2 && line.top < kHeaderZone) || (k >= order.size() - 2 && line.bottom > kFooterZone)) {
      out << order[k];
    }
  }
  return out;
}

QString textOf(const PdfSpeechPage& page, const PdfLine& line) {
  return page.text.mid(line.start, line.end - line.start).simplified();
}

bool isPageNumber(const QString& line) {
  static const QRegularExpression re(
      QStringLiteral("^[\\s\\-–—|]*(?:page\\s+)?(?:\\d{1,4}|[ivxl]{1,7})(?:\\s*(?:of|/)\\s*\\d{1,4})?[\\s\\-–—|]*$"),
      QRegularExpression::CaseInsensitiveOption);
  return re.match(line).hasMatch();
}

// A header as it repeats from page to page: the page or section number in it may differ.
QString shapeOf(const QString& line) {
  static const QRegularExpression digits(QStringLiteral("\\d+"));
  return line.toLower().replace(digits, QStringLiteral("#"));
}

enum class LineKind {
  Prose,
  Equation,  // has a relation or a large operator and no words
  Piece,     // could be part of an equation: a numerator, a limit, an equation number
};

LineKind kindOf(const QString& line) {
  static const QString kRelations = QStringLiteral("=≠≤≥≈≡∝∼≃∑∏∫∮√∂∇∈⊂⊆⇒⇔↦");
  static const QRegularExpression mathLetters(QStringLiteral("[\\x{1D400}-\\x{1D7FF}]"));
  static const QRegularExpression word(QStringLiteral("\\p{L}{3,}"));
  static const QRegularExpression shortWord(QStringLiteral("\\p{Ll}{2,}"));
  static const QSet<QString> kFunctions = {
      QStringLiteral("sin"), QStringLiteral("cos"), QStringLiteral("tan"), QStringLiteral("log"),
      QStringLiteral("exp"), QStringLiteral("max"), QStringLiteral("min"), QStringLiteral("lim"),
      QStringLiteral("sup"), QStringLiteral("inf"), QStringLiteral("det"), QStringLiteral("var"),
      QStringLiteral("cov"), QStringLiteral("arg"), QStringLiteral("mod"), QStringLiteral("sinh"),
      QStringLiteral("cosh"), QStringLiteral("tanh")};
  static const QSet<QString> kDifferentials = {QStringLiteral("dx"), QStringLiteral("dy"), QStringLiteral("dz"),
                                               QStringLiteral("dt")};
  const QString plain = QString(line).remove(mathLetters);
  for (auto it = word.globalMatch(plain); it.hasNext();) {
    if (!kFunctions.contains(it.next().captured().toLower())) {
      return LineKind::Prose;
    }
  }
  if (line.size() <= 120 && std::any_of(line.begin(), line.end(), [](QChar c) { return kRelations.contains(c); })) {
    return LineKind::Equation;
  }
  if (line.size() > 30) {
    return LineKind::Prose;
  }
  for (auto it = shortWord.globalMatch(plain); it.hasNext();) {
    const QString found = it.next().captured();
    if (!kFunctions.contains(found) && !kDifferentials.contains(found)) {
      return LineKind::Prose;  // "it.", the end of a paragraph
    }
  }
  return LineKind::Piece;
}

}  // namespace

QList<Sentence> splitPdfPage(const PdfSpeechPage& page, const QList<PdfSpeechPage>& neighbours) {
  QSet<QString> repeated;
  for (const PdfSpeechPage& other : neighbours) {
    for (const qsizetype i : marginLines(other)) {
      repeated << shapeOf(textOf(other, other.lines[i]));
    }
  }
  QSet<qsizetype> furniture;
  for (const qsizetype i : marginLines(page)) {
    const QString line = textOf(page, page.lines[i]);
    if (isPageNumber(line) || repeated.contains(shapeOf(line))) {
      furniture << i;
    }
  }

  QList<TextReplacement> replacements;
  for (qsizetype i = 0; i < page.lines.size();) {
    if (furniture.contains(i)) {
      replacements.append({{page.lines[i].start, page.lines[i].end}, QString()});
      ++i;
      continue;
    }
    // A run of equation lines and pieces is one equation, if a line in it is clearly one.
    qsizetype end = i;
    bool equation = false;
    for (; end < page.lines.size() && !furniture.contains(end); ++end) {
      const LineKind kind = kindOf(textOf(page, page.lines[end]));
      if (kind == LineKind::Prose) {
        break;
      }
      equation |= kind == LineKind::Equation;
    }
    if (equation) {
      replacements.append({{page.lines[i].start, page.lines[end - 1].end}, QStringLiteral("equation")});
    }
    i = std::max(end, i + 1);
  }
  return splitReplacing(page.text, replacements, TextLayout::Page);
}

}  // namespace zreader
