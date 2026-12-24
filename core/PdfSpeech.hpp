#pragma once

// What to read aloud on a PDF page. A PDF says where ink goes, not what it is, so two things are judged from the
// text and its place on the page: running headers and page numbers, which are left out, and displayed equations,
// each said as the word "equation". Both can be wrong.

#include "PdfBook.hpp"
#include "SpeechText.hpp"

namespace zreader {

struct PdfSpeechPage {
  QString text;  // PdfBook::anchorText(page).text
  QList<PdfLine> lines;
};

// Sentence positions are positions in page.text. `neighbours` are the pages around it: a line in the top or bottom
// margin that one of them repeats there (numbers aside) is a running header or footer.
QList<Sentence> splitPdfPage(const PdfSpeechPage& page, const QList<PdfSpeechPage>& neighbours);

}  // namespace zreader
