#include "TocMatch.hpp"

#include <algorithm>
#include <cmath>

namespace zreader {
namespace {
QString pathOf(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.left(h) : href;
}
QString fragmentOf(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.mid(h + 1) : QString();
}
bool valid(int i, qsizetype n) { return i >= 0 && i < n; }
}  // namespace

int bestEpubTocIndex(const QList<TocEntry>& toc, const QString& path, const QString& fragment, int preferred) {
  const qsizetype n = toc.size();
  if (!fragment.isEmpty()) {
    int best = -1;
    for (int i = 0; i < n; ++i) {
      if (pathOf(toc[i].href) == path && fragmentOf(toc[i].href) == fragment) {
        if (i == preferred) {
          return i;
        }
        if (best < 0 || toc[i].level > toc[best].level) {
          best = i;
        }
      }
    }
    if (best >= 0) {
      return best;
    }
  }
  if (valid(preferred, n) && pathOf(toc[preferred].href) == path) {
    return preferred;
  }
  int bare = -1;
  int first = -1;
  for (int i = 0; i < n; ++i) {
    if (pathOf(toc[i].href) != path) {
      continue;
    }
    if (first < 0) {
      first = i;
    }
    if (fragmentOf(toc[i].href).isEmpty() && (bare < 0 || toc[i].level > toc[bare].level)) {
      bare = i;
    }
  }
  return bare >= 0 ? bare : first;
}

int bestPdfOutlineIndex(const QList<PdfOutlineEntry>& outline, int page, int preferred, double pageY) {
  // Position of an entry: (page, y); y unknown = top of the page. Reached = at or before what is shown (with a
  // small tolerance so an entry jumped to, which sits just under the top edge, counts as reached).
  constexpr double kTol = 0.06;
  auto pos = [](const PdfOutlineEntry& e) { return e.page + std::max(0.0, e.y); };
  const double here = page + std::clamp(pageY, 0.0, 1.0) + kTol;
  double start = -1;
  for (const PdfOutlineEntry& e : outline) {
    if (pos(e) <= here && pos(e) > start) {
      start = pos(e);
    }
  }
  if (start < 0) {
    return -1;
  }
  // Everything at that same position (a chapter and its first section, say) ties.
  auto same = [&](const PdfOutlineEntry& e) { return std::abs(pos(e) - start) < 1e-6; };
  if (valid(preferred, outline.size()) && pos(outline[preferred]) <= here) {
    // Keep the user's pick until the reader passes a later entry.
    bool passed = false;
    for (const PdfOutlineEntry& e : outline) {
      passed = passed || (pos(e) > pos(outline[preferred]) + 1e-6 && pos(e) <= here);
    }
    if (!passed) {
      return preferred;
    }
  }
  int best = -1;
  for (int i = 0; i < outline.size(); ++i) {
    if (same(outline[i]) && (best < 0 || outline[i].level >= outline[best].level)) {
      best = i;
    }
  }
  return best;
}

}  // namespace zreader
