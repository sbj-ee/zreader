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

bool hasBrass(qint64 bookId, const ShelfTokens& t) {
  if (t.brassOneIn <= 0) {
    return false;
  }
  return mix(quint64(bookId) ^ 0xB4A55ULL) % quint64(t.brassOneIn) == 0;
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

int spineHeight(const BookRecord& book, const ShelfTokens& t) {
  if (!hasMeasure(book)) {
    return t.heightNoData;
  }
  const int span = t.heightMax - t.heightMin + 1;
  return t.heightMin + int(mix(quint64(book.id) ^ 0x4E16117ULL) % quint64(span));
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

QPair<int, int> Layout::rowsIn(int y0, int y1) const {
  if (rowCount == 0 || rowHeight <= 0) {
    return {0, -1};
  }
  const int first = std::clamp(y0 / rowHeight, 0, rowCount - 1);
  const int last = std::clamp((y1 - 1) / rowHeight, 0, rowCount - 1);
  return {first, last};
}

int rowHeight(const ShelfTokens& t) {
  // gap above the tallest book + the book + what is left of the top surface in front of it + the lip
  return t.minGapAbove + t.heightMax + (t.topSurface - t.surfaceInset) + t.lipHeight;
}

Layout layoutSpines(const QList<QSize>& sizes, int viewportWidth, const ShelfTokens& t) {
  Layout l;
  l.rowHeight = rowHeight(t);
  l.baseLine = t.minGapAbove + t.heightMax;
  l.surfaceTop = l.baseLine - t.surfaceInset;
  const int left = t.marginLeft;
  const int right = std::max(viewportWidth - t.marginRight, left + 1);
  int x = left;
  int row = 0;
  bool rowEmpty = true;
  l.rects.reserve(sizes.size());
  for (int i = 0; i < sizes.size(); ++i) {
    const QSize s = sizes[i];
    if (!rowEmpty && x + s.width() > right) {
      ++row;
      x = left;
      rowEmpty = true;
    }
    if (rowEmpty) {
      l.rowStart.append(i);
    }
    l.rects.append(QRect(x, row * l.rowHeight + l.baseLine - s.height(), s.width(), s.height()));
    l.rowOf.append(row);
    x += s.width() + t.spineGap;
    rowEmpty = false;
  }
  l.rowCount = sizes.isEmpty() ? 0 : row + 1;
  l.contentHeight = l.rowCount * l.rowHeight;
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
