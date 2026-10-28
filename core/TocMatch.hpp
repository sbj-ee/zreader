#pragma once
// Which Contents entry matches the reading position (0.4.1). Pure functions so the rule is unit-tested
// (tests/tst_tocmatch.cpp) apart from the widgets that use it (ReaderWidget, PdfReaderWidget).
//
// The rule: the DEEPEST entry that matches wins, and the entry the user picked (the tree's current item) is kept
// whenever it still matches, so syncing after a click never moves the highlight to the parent chapter.

#include <QList>
#include <QString>

#include "EpubBook.hpp"
#include "PdfBook.hpp"

namespace zreader {

// ePub: `path` is the zip path of the document shown, `fragment` the URL fragment (may be empty).
//  1. With a fragment: the entries whose href is path#fragment; the preferred one if it is among them, else the
//     deepest (first in document order on a tie).
//  2. Else, if `preferred` (an index into `toc`) points into the same document, keep it.
//  3. Else the entry for the document itself (no fragment), deepest; else the first entry in that document.
// Returns -1 when nothing in the TOC points into `path`.
int bestEpubTocIndex(const QList<TocEntry>& toc, const QString& path, const QString& fragment, int preferred = -1);

// PDF: `page` is the 0-based page shown at the top of the view. The latest entry reached by position (page, then y on
// the page) wins; entries at the same position tie and the deepest wins. The preferred (clicked) entry is kept
// until the reader passes a later entry. -1 before the first entry.
// With `pageY` (fraction of the page from the top, as shown at the top of the view) entries are compared by
// (page, y): an entry whose y is below what is shown has not been reached yet.
int bestPdfOutlineIndex(const QList<PdfOutlineEntry>& outline, int page, int preferred = -1, double pageY = 0.0);

}  // namespace zreader
