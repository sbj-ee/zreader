#pragma once

#include <QString>
#include <QtGlobal>

namespace zreader {

// Text-quote anchors for highlights. A passage of a chapter is identified by
//   - its UTF-16 character range in the chapter text (the same offsets the reading position uses), and
//   - the quoted text with a little text before (prefix) and after (suffix) it.
// Pixel positions are never used, so a highlight survives font, theme, margin and paged/continuous changes.
// When the offsets no longer fit the text (the chapter text changed, e.g. a different ePub revision or a parser
// change) the passage is searched again by its quote, preferring the occurrence whose surroundings match the
// stored prefix/suffix and which lies closest to where it was.
struct TextAnchor {
  qint64 start = 0;  // end exclusive
  qint64 end = 0;
  QString quote;
  QString prefix;
  QString suffix;
};

constexpr int kAnchorContext = 40;  // characters of prefix and suffix kept

// Builds the anchor for [start, end) of `text` (clamped to the text).
TextAnchor makeAnchor(const QString& text, qint64 start, qint64 end);

enum class AnchorFit {
  Exact,     // the stored offsets still hold the quote
  Moved,     // found again by its quote (or its beginning and end) elsewhere
  Orphaned,  // not found: the passage is gone from the text
};

struct AnchorResult {
  AnchorFit fit = AnchorFit::Orphaned;
  qint64 start = 0;
  qint64 end = 0;
};

AnchorResult reanchor(const QString& text, const TextAnchor& anchor);

}  // namespace zreader
