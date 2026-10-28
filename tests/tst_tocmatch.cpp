// Contents highlight (0.4.1): which TOC / outline entry matches the reading position. Regression for "clicking
// section 10.5 highlights Chapter 10": the first path match used to win, ignoring the fragment and the user's pick.
#include <QtTest>

#include "TocMatch.hpp"

using namespace zreader;

class TstTocMatch : public QObject {
  Q_OBJECT
 private:
  static QList<TocEntry> toc() {
    return {
        {QStringLiteral("Chapter 9"), QStringLiteral("ch09.xhtml"), 0},
        {QStringLiteral("Chapter 10"), QStringLiteral("ch10.xhtml"), 0},
        {QStringLiteral("10.4"), QStringLiteral("ch10.xhtml#s10-4"), 1},
        {QStringLiteral("10.5"), QStringLiteral("ch10.xhtml#s10-5"), 1},
        {QStringLiteral("10.5.1"), QStringLiteral("ch10.xhtml#s10-5-1"), 2},
        {QStringLiteral("10.5 (dup, deeper)"), QStringLiteral("ch10.xhtml#s10-5"), 2},
        {QStringLiteral("Chapter 11"), QStringLiteral("ch11.xhtml#top"), 0},
        {QStringLiteral("11.1"), QStringLiteral("ch11.xhtml#s11-1"), 1},
    };
  }

 private slots:
  void epubFragmentPicksSection() {
    // The bug: navigating to ch10.xhtml#s10-5 must not select "Chapter 10".
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QStringLiteral("s10-4")), 2);
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QStringLiteral("s10-5-1")), 4);
  }
  void epubFragmentDeepestOnTie() { QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QStringLiteral("s10-5")), 5); }
  void epubClickedEntryKept() {
    // The user clicked 10.5 (index 3); a sync with the same target keeps it, even though a deeper duplicate exists.
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QStringLiteral("s10-5"), 3), 3);
    // ...and a sync without the fragment (URL reported bare) keeps it too: no fall-back to Chapter 10.
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QString(), 3), 3);
  }
  void epubPreferredInOtherDocIgnored() { QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch09.xhtml"), QString(), 3), 0); }
  void epubBareDocument() {
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QString()), 1);
    // Unknown fragment: the document's own entry.
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch10.xhtml"), QStringLiteral("fig3")), 1);
    // No bare entry for ch11: its first entry.
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("ch11.xhtml"), QString()), 6);
    QCOMPARE(bestEpubTocIndex(toc(), QStringLiteral("nope.xhtml"), QString()), -1);
    QCOMPARE(bestEpubTocIndex({}, QStringLiteral("ch10.xhtml"), QString(), 2), -1);
  }

  void pdfDeepestOnPage() {
    const QList<PdfOutlineEntry> o = {
        {QStringLiteral("Chapter 10"), 0, 300}, {QStringLiteral("10.1"), 1, 300}, {QStringLiteral("10.5"), 1, 320},
        {QStringLiteral("10.5.1"), 2, 322},     {QStringLiteral("Chapter 11"), 0, 340},
    };
    QCOMPARE(bestPdfOutlineIndex(o, 299), -1);
    QCOMPARE(bestPdfOutlineIndex(o, 300), 1);       // chapter and 10.1 on one page: the deepest
    QCOMPARE(bestPdfOutlineIndex(o, 300, 0), 0);    // ...unless the user picked the chapter
    QCOMPARE(bestPdfOutlineIndex(o, 320), 2);       // the bug: page of 10.5 selects 10.5, not Chapter 10
    QCOMPARE(bestPdfOutlineIndex(o, 321, 2), 2);
    QCOMPARE(bestPdfOutlineIndex(o, 325, 2), 3);    // scrolled into 10.5.1: follows
    QCOMPARE(bestPdfOutlineIndex(o, 400, 0), 4);    // stale pick ignored
    QCOMPARE(bestPdfOutlineIndex({}, 5), -1);
  }
  void pdfByPositionOnPage() {
    // A figure / section low on page 320: not reached at the top of the page, reached once scrolled to it.
    const QList<PdfOutlineEntry> o = {
        {QStringLiteral("Chapter 10"), 0, 300, -1}, {QStringLiteral("10.5"), 1, 320, 0.1},
        {QStringLiteral("Figure 10.7"), 2, 320, 0.6}, {QStringLiteral("10.6"), 1, 321, 0.0},
    };
    QCOMPARE(bestPdfOutlineIndex(o, 320, -1, 0.0), 0);   // 10.5 is lower on the page: not reached yet
    QCOMPARE(bestPdfOutlineIndex(o, 320, -1, 0.08), 1);  // where a click on 10.5 puts the view
    QCOMPARE(bestPdfOutlineIndex(o, 320, -1, 0.58), 2);
    QCOMPARE(bestPdfOutlineIndex(o, 320, 2, 0.58), 2);  // clicked figure: kept
    QCOMPARE(bestPdfOutlineIndex(o, 320, 1, 0.3), 1);   // clicked 10.5: kept, not the chapter
    QCOMPARE(bestPdfOutlineIndex(o, 321, 2, 0.0), 3);   // passed 10.6: follows
  }
};

QTEST_GUILESS_MAIN(TstTocMatch)
#include "tst_tocmatch.moc"
