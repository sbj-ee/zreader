#include "Anchor.hpp"

#include <algorithm>
#include <cstdlib>

namespace zreader {

TextAnchor makeAnchor(const QString& text, qint64 start, qint64 end) {
  const qint64 n = text.size();
  start = std::clamp<qint64>(start, 0, n);
  end = std::clamp<qint64>(end, start, n);
  TextAnchor a;
  a.start = start;
  a.end = end;
  a.quote = text.mid(int(start), int(end - start));
  const qint64 ps = std::max<qint64>(0, start - kAnchorContext);
  a.prefix = text.mid(int(ps), int(start - ps));
  a.suffix = text.mid(int(end), kAnchorContext);
  return a;
}

namespace {
// Number of equal characters going backwards from the end of `text` / `ref`.
int commonSuffix(const QString& text, qint64 textEnd, const QString& ref) {
  int n = 0;
  while (n < ref.size() && textEnd - 1 - n >= 0 && text.at(int(textEnd - 1 - n)) == ref.at(int(ref.size() - 1 - n))) {
    ++n;
  }
  return n;
}
// Number of equal characters going forwards from `textStart` / the start of `ref`.
int commonPrefix(const QString& text, qint64 textStart, const QString& ref) {
  int n = 0;
  while (n < ref.size() && textStart + n < text.size() && text.at(int(textStart + n)) == ref.at(n)) {
    ++n;
  }
  return n;
}
}  // namespace

AnchorResult reanchor(const QString& text, const TextAnchor& a) {
  AnchorResult r;
  if (a.quote.isEmpty()) {
    return r;
  }
  const qint64 len = a.quote.size();
  if (a.start >= 0 && a.end == a.start + len && a.end <= text.size() &&
      text.mid(int(a.start), int(len)) == a.quote) {
    r.fit = AnchorFit::Exact;
    r.start = a.start;
    r.end = a.end;
    return r;
  }
  // Every occurrence of the quote, scored by how well its surroundings match and how close it is.
  qint64 best = -1;
  qint64 bestScore = -1;
  qint64 bestDist = 0;
  int seen = 0;
  for (qsizetype i = text.indexOf(a.quote); i >= 0 && seen < 5000; i = text.indexOf(a.quote, i + 1), ++seen) {
    const qint64 score = commonSuffix(text, i, a.prefix) + commonPrefix(text, i + len, a.suffix);
    const qint64 dist = std::llabs(i - a.start);
    if (score > bestScore || (score == bestScore && dist < bestDist)) {
      best = i;
      bestScore = score;
      bestDist = dist;
    }
  }
  if (best >= 0) {
    r.fit = AnchorFit::Moved;
    r.start = best;
    r.end = best + len;
    return r;
  }
  // A long quote whose middle changed (a corrected typo): find its beginning and its end.
  if (len >= 60) {
    const QString head = a.quote.left(24);
    const QString tail = a.quote.right(24);
    qint64 hBest = -1;
    qint64 hDist = 0;
    for (qsizetype i = text.indexOf(head); i >= 0; i = text.indexOf(head, i + 1)) {
      const qint64 d = std::llabs(i - a.start);
      if (hBest < 0 || d < hDist) {
        hBest = i;
        hDist = d;
      }
    }
    if (hBest >= 0) {
      const qsizetype t = text.indexOf(tail, hBest + head.size());
      if (t >= 0 && t + tail.size() - hBest <= len * 2 + 200) {
        r.fit = AnchorFit::Moved;
        r.start = hBest;
        r.end = t + tail.size();
        return r;
      }
    }
  }
  return r;  // orphaned
}

}  // namespace zreader
