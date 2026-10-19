#include "ShelfLayout.hpp"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace zreader::shelf {

quint64 mix(quint64 value) {
  value += 0x9E3779B97F4A7C15ULL;
  value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
  value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
  return value ^ (value >> 31);
}

int paletteIndex(qint64 bookId, int count) {
  if (count <= 0) {
    return 0;
  }
  return int(mix(quint64(bookId)) % quint64(count));
}

QVector<int> paletteSequence(const QVector<qint64>& ids, int count) {
  QVector<int> out;
  out.reserve(ids.size());
  for (int i = 0; i < ids.size(); ++i) {
    int idx = paletteIndex(ids[i], count);
    if (count > 1 && i >= 2 && out[i - 1] == idx && out[i - 2] == idx) {
      idx = (idx + 1) % count;
    }
    out.append(idx);
  }
  return out;
}

int estimatedPages(const BookRecord& book, const ShelfTokens& t) {
  qint64 words = book.wordCount;
  if (words <= 0 && book.size > 0) {
    words = book.size / 6;  // not measured yet: a rough guess from the file size
  }
  return int(std::min<qint64>(words / std::max(t.wordsPerPage, 1), 100000));
}

static bool hasMeasure(const BookRecord& book) { return book.wordCount > 0 || book.size > 0; }

int spineWidth(const BookRecord& book, const ShelfTokens& t) {
  if (!hasMeasure(book)) {
    return t.widthMin + (t.widthMax - t.widthMin) / 3;
  }
  return std::clamp(t.widthMin + estimatedPages(book, t) / std::max(t.pagesPerWidthPx, 1), t.widthMin, t.widthMax);
}

int heightStep(const BookRecord& book, const ShelfTokens& t) {
  const int steps = int(t.heightSteps.size());
  if (!hasMeasure(book)) {
    return steps / 2;
  }
  return int(mix(quint64(book.id) ^ 0x4E16117ULL) % quint64(std::max(steps, 1)));
}

int spineMaxHeight(const ShelfTokens& t, int rowHeight) {
  const int rh = rowHeight > 0 ? rowHeight : t.rowHeight;
  return rh - t.boardTop - t.boardFront - t.headroom;
}

int spineHeight(const BookRecord& book, const ShelfTokens& t, int rowHeight) {
  const int step = heightStep(book, t);
  const double f = t.heightSteps.value(step, 1.0);
  return int(std::lround(spineMaxHeight(t, rowHeight) * f));
}

int gapAfter(qint64 bookId, const ShelfTokens& t) {
  if (t.gapMax <= 0) {
    return 0;
  }
  return int(mix(quint64(bookId) ^ 0x6A9ULL) % quint64(t.gapMax + 1));
}

bool Wear::operator==(const Wear& o) const {
  return ridges == o.ridges && ridgeAt == o.ridgeAt && patch == o.patch && patchX == o.patchX && patchY == o.patchY &&
         patchW == o.patchW && patchH == o.patchH && labelPanel == o.labelPanel && bandsTop == o.bandsTop &&
         bandsBottom == o.bandsBottom && bandThickness == o.bandThickness && grainSeed == o.grainSeed;
}

Wear wearFor(qint64 bookId, const ShelfTokens& t) {
  quint64 state = mix(quint64(bookId) ^ 0x3EA7ULL);
  auto next = [&state]() {
    state = mix(state);
    return state;
  };
  Wear w;
  w.ridges = 2 + int(next() % 3);  // 2..4
  QList<int> weights;
  int total = 0;
  for (int i = 0; i <= w.ridges; ++i) {
    const int v = 1 + int(next() % 5);  // irregular spacing
    weights << v;
    total += v;
  }
  int acc = 0;
  for (int i = 0; i < w.ridges; ++i) {
    acc += weights[i];
    w.ridgeAt << 0.20 + 0.60 * double(acc) / double(total);
  }
  w.patch = next() % 3 == 0;  // about one book in three
  w.patchX = 0.35 + double(next() % 31) / 100.0;
  w.patchY = 0.30 + double(next() % 41) / 100.0;
  w.patchW = 0.60 + double(next() % 31) / 100.0;
  w.patchH = 0.08 + double(next() % 7) / 100.0;
  w.labelPanel = t.labelPercent > 0 && int(next() % 100) < t.labelPercent;
  w.bandsTop = 1 + int(next() % 2);
  w.bandsBottom = 1 + int(next() % 2);
  if (w.bandsTop == 2 && w.bandsBottom == 2) {
    w.bandsBottom = 1;  // 1-3 bands in all
  }
  w.bandThickness = 1 + int(next() % 2);
  w.grainSeed = quint32(next());
  return w;
}

QString seriesLabel(const BookRecord& book) {
  if (book.series.isEmpty() || !book.seriesIndex || *book.seriesIndex <= 0) {
    return {};
  }
  const double v = *book.seriesIndex;
  if (std::abs(v - std::round(v)) < 0.005) {
    return QString::number(qlonglong(std::llround(v)));
  }
  return QString::number(v, 'f', 1).remove(QRegularExpression(QStringLiteral("\\.?0+$")));
}

QString stampTitle(const QString& title) {
  const QString simple = title.simplified();
  static const QRegularExpression article(QStringLiteral("^(?:the|an|a)\\s+(?=\\S)"),
                                          QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch m = article.match(simple);
  if (!m.hasMatch()) {
    return simple;
  }
  return simple.mid(m.capturedLength());
}

bool showsAuthor(int spineWidth, const ShelfTokens& t) { return spineWidth > t.wideSpine; }

namespace {

QString elideTo(const QString& text, double maxLen, int px, double spacingEm, const TitleMeasure& measure) {
  if (measure(text, px, spacingEm) <= maxLen) {
    return text;
  }
  const QString dots = QStringLiteral("\u2026");
  QString cut = text;
  while (!cut.isEmpty() && measure(cut.trimmed() + dots, px, spacingEm) > maxLen) {
    cut.chop(1);
  }
  return cut.trimmed() + dots;
}

// The best break of `words` into two lines, both within maxLen; empty when there is none.
QStringList breakInTwo(const QStringList& words, double maxLen, int px, double spacingEm, const TitleMeasure& measure) {
  QStringList best;
  double bestLen = 0.0;
  for (int i = 1; i < words.size(); ++i) {
    const QString a = words.mid(0, i).join(QLatin1Char(' '));
    const QString b = words.mid(i).join(QLatin1Char(' '));
    const double la = measure(a, px, spacingEm);
    const double lb = measure(b, px, spacingEm);
    const double longest = std::max(la, lb);
    if (longest <= maxLen && (best.isEmpty() || longest < bestLen)) {
      best = {a, b};
      bestLen = longest;
    }
  }
  return best;
}

}  // namespace

TitleFit fitTitle(const QString& stamp, double maxLen, int spineWidth, int maxPx, const ShelfTokens& t,
                  const TitleMeasure& measure) {
  TitleFit fit;
  const QString text = stamp.simplified();
  if (text.isEmpty() || maxLen <= 0.0) {
    return fit;
  }
  const int top = std::clamp(maxPx, t.titleMinPx, t.titlePx);
  // the candidates, largest first: the type shrinks a pixel at a time, then the spacing tightens at the smallest size
  QList<QPair<int, double>> tries;
  for (int px = top; px >= t.titleMinPx; --px) {
    const double f = top > t.titleMinPx ? double(px - t.titleMinPx) / double(top - t.titleMinPx) : 1.0;
    tries.append({px, t.titleMinSpacingEm + (t.titleSpacingEm - t.titleMinSpacingEm) * f});
  }
  tries.append({t.titleMinPx, t.titleMinSpacingEm});
  auto done = [&](const QStringList& lines, int px, double sp, bool elided) {
    fit.lines = lines;
    fit.px = px;
    fit.spacingEm = sp;
    fit.elided = elided;
    for (const QString& l : lines) {
      fit.length = std::max(fit.length, measure(l, px, sp));
    }
    return fit;
  };
  for (const auto& [px, sp] : tries) {
    if (measure(text, px, sp) <= maxLen) {
      return done({text}, px, sp, false);
    }
  }
  const bool twoLines = spineWidth > t.wideSpine && t.titleMaxLines >= 2;
  const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (twoLines && words.size() >= 2) {
    for (const auto& [px, sp] : tries) {
      const QStringList two = breakInTwo(words, maxLen, px, sp, measure);
      if (!two.isEmpty()) {
        return done(two, px, sp, false);
      }
    }
  }
  // last resort: the smallest type, cut with an ellipsis
  const int px = t.titleMinPx;
  const double sp = t.titleMinSpacingEm;
  if (twoLines && words.size() >= 2) {
    // fill the first line with whole words, the rest (cut) on the second
    QString first = words.first();
    int used = 1;
    while (used < words.size() - 1 &&
           measure(first + QLatin1Char(' ') + words[used], px, sp) <= maxLen) {
      first += QLatin1Char(' ') + words[used++];
    }
    if (measure(first, px, sp) <= maxLen) {
      return done({first, elideTo(words.mid(used).join(QLatin1Char(' ')), maxLen, px, sp, measure)}, px, sp, true);
    }
  }
  return done({elideTo(text, maxLen, px, sp, measure)}, px, sp, true);
}

ReadState readState(double progress) {
  if (progress >= 0.995) {
    return ReadState::Finished;
  }
  if (progress >= 0.005) {
    return ReadState::Reading;
  }
  return ReadState::Unread;
}

QVector<int> shelfOrder(const QList<BookRecord>& books) {
  const int n = int(books.size());
  QVector<int> order;
  order.reserve(n);
  QHash<QString, QVector<int>> members;
  for (int i = 0; i < n; ++i) {
    if (!books[i].series.isEmpty()) {
      members[books[i].series.toLower()].append(i);
    }
  }
  for (auto it = members.begin(); it != members.end(); ++it) {
    std::stable_sort(it->begin(), it->end(), [&](int a, int b) {
      const auto& x = books[a].seriesIndex;
      const auto& y = books[b].seriesIndex;
      if (x.has_value() != y.has_value()) {
        return x.has_value();
      }
      return x.has_value() && *x < *y;
    });
  }
  QHash<QString, bool> emitted;
  for (int i = 0; i < n; ++i) {
    if (books[i].series.isEmpty()) {
      order.append(i);
      continue;
    }
    const QString key = books[i].series.toLower();
    if (emitted.value(key)) {
      continue;
    }
    emitted[key] = true;
    order += members.value(key);
  }
  return order;
}

QString rowLetter(int index) {
  index = std::max(index, 0);
  const int base = index % 14;  // a..n
  int round = index / 14;       // the wraps: a, b, ... z, aa, ab, ... (bijective base 26, so no mark is ever used twice)
  QString prefix;
  while (round > 0) {
    --round;
    prefix.prepend(QChar('a' + round % 26));
    round /= 26;
  }
  return prefix + QChar('a' + base);
}

WallGeometry wallGeometry(int viewportWidth, int viewportHeight, const ShelfTokens& t) {
  WallGeometry g;
  g.uprightWidth = t.uprightWidth;
  // As many bays (up to four) as fit with each at least bayMin wide; the bays then share what is left, up to bayMax
  // each, and the wall is centred.
  const int maxBays = std::max(t.maxBays, 1);
  int bestN = 1;
  for (int n = 2; n <= maxBays; ++n) {
    if (n * t.bayMin + (n + 1) * t.uprightWidth <= viewportWidth) {
      bestN = n;
    }
  }
  g.bays = bestN;
  int bay = (viewportWidth - t.uprightWidth * (bestN + 1)) / bestN;
  bay = std::clamp(bay, 80, t.bayMax);
  g.bayWidth = bay;
  g.wallWidth = bestN * bay + (bestN + 1) * t.uprightWidth;
  g.x0 = std::max(0, (viewportWidth - g.wallWidth) / 2);
  // Rows are 240-280 px: half the view's height, in steps of 20 so that dragging a window edge does not redraw every
  // spine. A window under 560 px tall gets shorter rows (never under 240), so a shelf is never taller than the window
  // for no reason; a taller one gets the full 280. Books are 2x the 0.2.0 height at every size (tested).
  const int maxRh = std::max(t.rowHeight, 1);
  const int minRh = std::min(t.rowHeightMin, maxRh);
  const int step = std::max(t.rowHeightStep, 1);
  g.rowHeight = std::clamp(viewportHeight / 2 / step * step, minRh, maxRh);
  // 4-6 rows to a bay (a stack of shelves; the wall scrolls past the window's height)
  g.sectionRows = std::clamp((viewportHeight + g.rowHeight - 1) / g.rowHeight, t.minSectionRows, t.maxSectionRows);
  return g;
}

QPair<int, int> Layout::rowsIn(int y0, int y1) const {
  if (rowCount == 0 || rowHeight <= 0) {
    return {0, -1};
  }
  const int first = std::clamp(y0 / rowHeight, 0, rowCount - 1);
  const int last = std::clamp((y1 - 1) / rowHeight, 0, rowCount - 1);
  return {first, last};
}

int Layout::letterIndexOfLine(int line) const {
  // Books fill the wall top-down in sort order, so the marks run the same way: a at the top, ascending downward
  // (a..n, then aa...), carrying on through every later stack of shelves.
  return std::max(line, 0);
}

QRect Layout::letterRect(int bay, int line) const {
  return QRect(wall.uprightLeft(bay), rowTop(line), wall.uprightWidth, clearHeight);
}

int rowHeight(const ShelfTokens& t) { return t.rowHeight; }

int ladderRoom(const ShelfTokens& t, int bodyHeight) {
  const double a = t.ladderLeanDeg * M_PI / 180.0;
  return int(std::ceil(t.ladderWidth * std::cos(a) + bodyHeight * std::sin(a))) + 2;
}

namespace {

struct Slot {
  int first = 0;
  int last = -1;
  int bay = 0;
  int line = 0;
  int right = 0;  // right limit of the books on this shelf
};

}  // namespace

static Layout runLayout(const QList<SpineSpec>& specs, const WallGeometry& wall, const ShelfTokens& t, int propLine,
                        int ladderReserve = 0) {
  Layout l;
  l.wall = wall;
  l.rowHeight = wall.rowHeight;
  l.clearHeight = wall.rowHeight - t.boardTop - t.boardFront;
  l.baseLine = l.clearHeight + t.boardTop - t.baseInset;
  const int n = int(specs.size());
  l.rects.reserve(n);
  l.rowOf.reserve(n);
  l.bayOf.reserve(n);
  QList<Slot> shelves;
  int line = 0;
  int bay = 0;
  int x = 0;
  int count = 0;
  auto startSlot = [&](int firstPos) {
    x = wall.bayLeft(bay) + t.slotPad;
    if (line == propLine && bay == 0) {
      x += t.propWidth;
    }
    count = 0;
    Slot s;
    s.first = firstPos;
    s.bay = bay;
    s.line = line;
    s.right = wall.bayLeft(bay) + wall.bayWidth - t.slotPad;
    if (line == propLine && bay == wall.bays - 1) {
      s.right -= ladderReserve;  // room for the ladder at the far right of the bottom shelf
    }
    shelves.append(s);
  };
  startSlot(0);
  for (int i = 0; i < n; ++i) {
    const QSize sz = specs[i].size;
    while (count > 0 && x + sz.width() > shelves.last().right) {
      if (++bay >= wall.bays) {
        bay = 0;
        ++line;
      }
      startSlot(i);
    }
    l.rects.append(QRect(x, line * l.rowHeight + l.baseLine - sz.height(), sz.width(), sz.height()));
    l.rowOf.append(line);
    l.bayOf.append(bay);
    shelves.last().last = i;
    x += sz.width() + specs[i].gap;
    ++count;
  }
  l.lean.fill(0.0, n);
  // At most one leaning book per shelf: the last one, only where the shelf has room at its end for it to lean back
  // against the book before it.
  if (t.leanOneIn > 0) {
    for (const Slot& s : std::as_const(shelves)) {
      if (s.last < s.first + 1) {
        continue;
      }
      const SpineSpec& spec = specs[s.last];
      if (mix(spec.key ^ 0x1EA9ULL) % quint64(t.leanOneIn) != 0) {
        continue;
      }
      const double span = std::max(t.leanMaxDeg - t.leanMinDeg, 0.0);
      const double deg = t.leanMinDeg + span * double(mix(spec.key ^ 0x7117ULL) % 1001) / 1000.0;
      QRect& r = l.rects[s.last];
      const int d = int(std::ceil(r.height() * std::sin(deg * M_PI / 180.0)));
      if (r.left() + d + r.width() <= s.right) {
        r.translate(d, 0);
        l.lean[s.last] = deg;
      }
    }
  }
  int lines = 0;
  if (n > 0) {
    lines = l.rowOf.last() + 1;
  }
  l.rowCount = lines;
  l.rowStart.reserve(lines);
  for (int i = 0; i < n; ++i) {
    if (i == 0 || l.rowOf[i] != l.rowOf[i - 1]) {
      l.rowStart.append(i);
    }
  }
  const int rows = wall.sectionRows;
  l.sections = std::max(1, (lines + rows - 1) / rows);
  l.lineCount = l.sections * rows;
  l.contentHeight = l.lineCount * l.rowHeight;
  return l;
}

Layout layoutSpines(const QList<SpineSpec>& specs, int viewportWidth, int viewportHeight, const ShelfTokens& t, bool props) {
  const WallGeometry wall = wallGeometry(viewportWidth, viewportHeight, t);
  Layout l = runLayout(specs, wall, t, -1);
  const bool propOn = props && t.props && (wall.bays >= 3 || specs.isEmpty());
  if (propOn) {
    const int rows = wall.sectionRows;
    // the ladder is as tall as the opening above the board (less a little), the Atlas as in the tokens
    const int clear = wall.rowHeight - t.boardTop - t.boardFront;
    const int ladderH = std::max(40, clear - 4);
    const int reserve = ladderRoom(t, ladderH);
    int sections = l.sections;
    l = runLayout(specs, wall, t, sections * rows - 1, reserve);
    if (l.sections != sections) {  // the room kept for the props pushed books into one more section
      sections = l.sections;
      l = runLayout(specs, wall, t, sections * rows - 1, reserve);
      if (l.sections < sections) {
        // The books fit again once the room moved to the new bottom shelf: keep that section (empty but for the
        // props) rather than leave the room reserved on a shelf the props do not stand on.
        l.sections = sections;
        l.lineCount = sections * rows;
        l.contentHeight = l.lineCount * l.rowHeight;
      }
    }
    int propLine = l.sections * rows - 1;
    if (specs.isEmpty()) {
      // An empty wall is taller than the window now (rows are 240-280 px), so the Atlas stands on the lowest shelf
      // that is wholly in view (the first one when only one is, unless the wall is a single bay, where "No books yet" is
      // drawn on the first shelf and the Atlas keeps out of its way on the second).
      int line = std::max(1, viewportHeight / std::max(l.rowHeight, 1)) - 1;
      if (line == 0 && wall.bays < 2) {
        line = 1;
      }
      propLine = std::min(line, l.lineCount - 1);
    }
    // They stand on the bottom shelf and must fit under the board above: a shorter row gets a smaller statue, same
    // shape. The base is lifted just enough that at least propClearance px of wall remain below it.
    const int lift = std::max(0, t.propClearance - (l.rowHeight - l.baseLine));
    const int base = l.rowTop(propLine) + l.baseLine - lift;
    const int h = std::min(t.propHeight, l.clearHeight);
    const int w = std::max(1, int(std::lround((t.propWidth - 8) * double(h) / t.propHeight)));
    l.propRect = QRect(wall.bayLeft(0) + t.slotPad, base - h, w, h);
    // the ladder: its right rail stands where the bounding box ends less the lean, at the far right of the last bay
    const int room = reserve;
    const int right = wall.bayLeft(wall.bays - 1) + wall.bayWidth - t.slotPad;  // bounding box right edge (exclusive)
    const double lean = t.ladderLeanDeg * M_PI / 180.0;
    const int top = base - int(std::ceil(ladderH * std::cos(lean) + t.ladderWidth * std::sin(lean)));
    l.ladderRect = QRect(right - room, top, room, base - top);
    l.ladderBodyHeight = ladderH;
    l.ladderFoot = QPoint(right - int(std::ceil(ladderH * std::sin(t.ladderLeanDeg * M_PI / 180.0))) - 1, base);
  }
  return l;
}

int moveCursor(const Layout& layout, int from, Move move, int pageRows) {
  const int n = int(layout.rects.size());
  if (n == 0) {
    return -1;
  }
  if (from < 0 || from >= n) {
    return move == Move::End || move == Move::PageDown ? n - 1 : 0;
  }
  auto rowRange = [&](int row) {
    const int a = layout.rowStart.at(row);
    const int b = row + 1 < layout.rowCount ? layout.rowStart.at(row + 1) - 1 : n - 1;
    return QPair<int, int>(a, b);
  };
  auto closestInRow = [&](int row, int centerX) {
    const auto [a, b] = rowRange(row);
    int best = a;
    int bestDist = std::abs(layout.rects[a].center().x() - centerX);
    for (int i = a + 1; i <= b; ++i) {
      const int d = std::abs(layout.rects[i].center().x() - centerX);
      if (d < bestDist) {
        best = i;
        bestDist = d;
      }
    }
    return best;
  };
  const int row = layout.rowOf[from];
  const int cx = layout.rects[from].center().x();
  switch (move) {
    case Move::Left:
      return std::max(from - 1, 0);
    case Move::Right:
      return std::min(from + 1, n - 1);
    case Move::Up:
      return row > 0 ? closestInRow(row - 1, cx) : from;
    case Move::Down:
      return row + 1 < layout.rowCount ? closestInRow(row + 1, cx) : from;
    case Move::Home:
      return 0;
    case Move::End:
      return n - 1;
    case Move::PageUp:
      return closestInRow(std::max(row - std::max(pageRows, 1), 0), cx);
    case Move::PageDown:
      return closestInRow(std::min(row + std::max(pageRows, 1), layout.rowCount - 1), cx);
  }
  return from;
}

}  // namespace zreader::shelf
