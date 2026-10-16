// Highlights, notes and bookmarks in the library (no WebEngine): text-quote anchors and re-anchoring, the
// annotation tables and their search index, bookmark notes, and the Markdown / HTML export.
#include "Anchor.hpp"
#include "AnnotationExport.hpp"
#include "EpubFixture.hpp"
#include "Library.hpp"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace zreader;
using namespace zreader::testing;

class TstAnnotations : public QObject {
  Q_OBJECT
  QTemporaryDir root_;
  int seq_ = 0;
  qint64 clock_ = 5'000'000;

  struct Env {
    QString dir;
    QString src;
    std::unique_ptr<Library> lib;
  };
  Env makeLibrary() {
    Env e;
    e.dir = root_.filePath(QStringLiteral("lib-%1").arg(++seq_));
    e.src = e.dir + QStringLiteral("/src");
    QDir().mkpath(e.src);
    Library::Options o;
    o.dbPath = e.dir + QStringLiteral("/library.db");
    o.booksDir = e.dir + QStringLiteral("/books");
    e.lib = std::make_unique<Library>(o);
    e.lib->setClock([this] { return clock_ += 1000; });
    if (!e.lib->open()) {
      qFatal("cannot open library");
    }
    return e;
  }
  qint64 addBook(Env& e, const QString& title) {
    const QString p = writeSimpleEpub(e.src, QStringLiteral("b%1.epub").arg(++seq_), title, QStringLiteral("Some Author"),
                                      {QStringLiteral("Body of %1.").arg(title)});
    return e.lib->importBook(p).bookId;
  }
  static Annotation noteOn(qint64 bookId, const QString& href, int spine, const QString& text, qint64 start,
                           const QString& chapterText, const QString& color = QStringLiteral("yellow"),
                           const QString& note = QString()) {
    const TextAnchor a = makeAnchor(chapterText, start, start + text.size());
    Annotation n;
    n.bookId = bookId;
    n.spineHref = href;
    n.spineIndex = spine;
    n.start = a.start;
    n.end = a.end;
    n.quote = a.quote;
    n.prefix = a.prefix;
    n.suffix = a.suffix;
    n.color = color;
    n.note = note;
    return n;
  }

 private slots:
  void initTestCase() { QVERIFY(root_.isValid()); }

  // ---------- anchors ----------
  void makeAnchorTakesQuoteAndContext() {
    const QString t = QStringLiteral("Call me Ishmael. Some years ago, never mind how long precisely, I thought I would sail about.");
    const qint64 s = t.indexOf(QStringLiteral("Some years"));
    const TextAnchor a = makeAnchor(t, s, s + 10);
    QCOMPARE(a.quote, QStringLiteral("Some years"));
    QCOMPARE(a.prefix, QStringLiteral("Call me Ishmael. "));  // less than the full context at the start of the text
    QVERIFY(a.suffix.startsWith(QStringLiteral(" ago, never mind")));
    QCOMPARE(a.suffix.size(), kAnchorContext);
    // Clamped: a range past the end is cut to the text.
    const TextAnchor tail = makeAnchor(t, t.size() - 5, t.size() + 50);
    QCOMPARE(tail.end, qint64(t.size()));
    QCOMPARE(tail.quote.size(), 5);
    QVERIFY(tail.suffix.isEmpty());
  }

  void reanchorKeepsExactOffsets() {
    const QString t = QStringLiteral("alpha beta gamma beta delta");
    const TextAnchor a = makeAnchor(t, 17, 21);  // the second "beta"
    const AnchorResult r = reanchor(t, a);
    QCOMPARE(r.fit, AnchorFit::Exact);
    QCOMPARE(r.start, qint64(17));
    QCOMPARE(r.end, qint64(21));
  }

  void reanchorFollowsTextThatMoved() {
    const QString before = QStringLiteral("alpha beta gamma beta delta");
    const TextAnchor a = makeAnchor(before, 17, 21);
    // Something was inserted at the start: both "beta"s move; the right one is chosen by its surroundings.
    const QString after = QStringLiteral("NEW INTRODUCTION. ") + before;
    const AnchorResult r = reanchor(after, a);
    QCOMPARE(r.fit, AnchorFit::Moved);
    QCOMPARE(r.start, qint64(17 + 18));
    QCOMPARE(after.mid(int(r.start), int(r.end - r.start)), QStringLiteral("beta"));
    QVERIFY(after.mid(int(r.start) - 6, 6) == QStringLiteral("gamma "));  // the "beta" after gamma, not the first
    // The other occurrence is picked when that is the one that was highlighted.
    const TextAnchor first = makeAnchor(before, 6, 10);
    const AnchorResult r2 = reanchor(after, first);
    QCOMPARE(r2.fit, AnchorFit::Moved);
    QCOMPARE(r2.start, qint64(6 + 18));
  }

  void reanchorWithNoContextPrefersTheNearestOccurrence() {
    const QString t = QStringLiteral("x x x x x x x x");
    TextAnchor a;
    a.start = 8;
    a.end = 9;
    a.quote = QStringLiteral("x");
    const AnchorResult r = reanchor(t, a);  // offsets hold: exact
    QCOMPARE(r.fit, AnchorFit::Exact);
    // Offsets stale (text shorter) and no context: nearest occurrence of the quote.
    a.start = 40;
    a.end = 41;
    const AnchorResult r2 = reanchor(t, a);
    QCOMPARE(r2.fit, AnchorFit::Moved);
    QCOMPARE(r2.start, qint64(14));
  }

  void reanchorOrphansWhatIsGone() {
    const QString t = QStringLiteral("The quick brown fox jumps over the lazy dog.");
    const TextAnchor a = makeAnchor(t, 4, 9);
    const AnchorResult r = reanchor(QStringLiteral("An entirely different sentence."), a);
    QCOMPARE(r.fit, AnchorFit::Orphaned);
    TextAnchor empty;
    QCOMPARE(reanchor(t, empty).fit, AnchorFit::Orphaned);
  }

  void reanchorSurvivesACorrectedTypoInALongQuote() {
    const QString before = QStringLiteral("Intro text. It was the best of times, it was the wurst of times, it was the age of wisdom, it was the age of foolishness. Outro.");
    const qint64 s = before.indexOf(QStringLiteral("It was the best"));
    const qint64 e = before.indexOf(QStringLiteral("foolishness")) + 11;
    const TextAnchor a = makeAnchor(before, s, e);
    QString after = before;
    after.replace(QStringLiteral("wurst"), QStringLiteral("worst"));
    const AnchorResult r = reanchor(after, a);
    QCOMPARE(r.fit, AnchorFit::Moved);
    QVERIFY(after.mid(int(r.start), int(r.end - r.start)).startsWith(QStringLiteral("It was the best")));
    QVERIFY(after.mid(int(r.start), int(r.end - r.start)).endsWith(QStringLiteral("foolishness")));
  }

  void anchorsUseUtf16OffsetsLikeTheReadingPosition() {
    // An emoji is two UTF-16 units; offsets count units, and the round trip holds.
    const QString t = QStringLiteral("Before \U0001F600 smile and caf\u00e9 after.");
    const qint64 s = t.indexOf(QStringLiteral("caf"));
    const TextAnchor a = makeAnchor(t, s, s + 4);
    QCOMPARE(a.quote, QStringLiteral("caf\u00e9"));
    QCOMPARE(reanchor(t, a).fit, AnchorFit::Exact);
    QCOMPARE(reanchor(QStringLiteral("XX") + t, a).start, s + 2);
  }

  // ---------- library ----------
  void annotationsRoundTripInReadingOrder() {
    Env e = makeLibrary();
    const qint64 b = addBook(e, QStringLiteral("Annotated"));
    const QString ch = QStringLiteral("The first chapter has some words worth keeping and others not.");
    const qint64 c = e.lib->addAnnotation(noteOn(b, "OEBPS/ch2.xhtml", 1, QStringLiteral("worth keeping"), ch.indexOf(QStringLiteral("worth")), ch));
    const qint64 a = e.lib->addAnnotation(noteOn(b, "OEBPS/ch1.xhtml", 0, QStringLiteral("some words"), ch.indexOf(QStringLiteral("some")), ch, QStringLiteral("green"), QStringLiteral("  my note ")));
    const qint64 d = e.lib->addAnnotation(noteOn(b, "OEBPS/ch1.xhtml", 0, QStringLiteral("The first"), 0, ch, QStringLiteral("blue")));
    QVERIFY(a > 0 && c > 0 && d > 0);
    const QList<Annotation> all = e.lib->annotations(b);
    QCOMPARE(all.size(), 3);
    QCOMPARE(all.at(0).id, d);  // chapter 1, offset 0
    QCOMPARE(all.at(1).id, a);
    QCOMPARE(all.at(2).id, c);  // chapter 2 last
    QCOMPARE(all.at(1).note, QStringLiteral("my note"));  // trimmed
    QCOMPARE(all.at(1).color, QStringLiteral("green"));
    QCOMPARE(all.at(1).quote, QStringLiteral("some words"));
    QVERIFY(all.at(1).createdAt > 0 && all.at(1).updatedAt == all.at(1).createdAt);
    QCOMPARE(e.lib->annotations(b, QStringLiteral("OEBPS/ch1.xhtml")).size(), 2);
    QCOMPARE(e.lib->annotationCount(b), 3);
    QCOMPARE(e.lib->annotation(a)->start, qint64(ch.indexOf(QStringLiteral("some"))));
    // An empty range is refused.
    Annotation bad = noteOn(b, "OEBPS/ch1.xhtml", 0, QStringLiteral("x"), 0, ch);
    bad.quote.clear();
    QCOMPARE(e.lib->addAnnotation(bad), qint64(-1));
  }

  void updateColorNoteAndMove() {
    Env e = makeLibrary();
    const qint64 b = addBook(e, QStringLiteral("Edit Notes"));
    const QString ch = QStringLiteral("Alpha beta gamma delta epsilon.");
    const qint64 id = e.lib->addAnnotation(noteOn(b, "ch.xhtml", 0, QStringLiteral("beta gamma"), 6, ch));
    QVERIFY(e.lib->updateAnnotation(id, QStringLiteral("pink"), QStringLiteral("remember the quokka")));
    auto a = *e.lib->annotation(id);
    QCOMPARE(a.color, QStringLiteral("pink"));
    QCOMPARE(a.note, QStringLiteral("remember the quokka"));
    QVERIFY(a.updatedAt > a.createdAt);
    // An empty colour keeps the colour; the note can be cleared.
    QVERIFY(e.lib->updateAnnotation(id, QString(), QString()));
    QCOMPARE(e.lib->annotation(id)->color, QStringLiteral("pink"));
    QVERIFY(e.lib->annotation(id)->note.isEmpty());
    QVERIFY(e.lib->moveAnnotation(id, 20, 31, QStringLiteral("epsilon."), QStringLiteral("delta "), QString()));
    QCOMPARE(e.lib->annotation(id)->start, qint64(20));
    QCOMPARE(e.lib->annotation(id)->quote, QStringLiteral("epsilon."));
    QVERIFY(e.lib->removeAnnotation(id));
    QVERIFY(!e.lib->annotation(id));
    QCOMPARE(e.lib->annotationCount(b), 0);
  }

  void notesAndQuotesAreSearchable() {
    Env e = makeLibrary();
    const qint64 b1 = addBook(e, QStringLiteral("Book One"));
    const qint64 b2 = addBook(e, QStringLiteral("Book Two"));
    const QString ch = QStringLiteral("Marmots whistle at dawn while quokkas sleep in the shade.");
    const qint64 a = e.lib->addAnnotation(noteOn(b1, "c.xhtml", 0, QStringLiteral("Marmots whistle"), 0, ch));
    const qint64 c = e.lib->addAnnotation(noteOn(b2, "c.xhtml", 0, QStringLiteral("quokkas sleep"), ch.indexOf(QStringLiteral("quokkas")), ch,
                                                 QStringLiteral("blue"), QStringLiteral("compare with the Tasmanian devil chapter")));
    auto ids = [&](const QString& q) {
      QList<qint64> out;
      for (const Annotation& x : e.lib->allAnnotations(q)) {
        out << x.id;
      }
      return out;
    };
    QCOMPARE(ids(QString()), (QList<qint64>{a, c}));  // by book title
    QCOMPARE(ids(QStringLiteral("marmot")), (QList<qint64>{a}));            // quote, prefix match
    QCOMPARE(ids(QStringLiteral("tasmanian")), (QList<qint64>{c}));         // note
    QCOMPARE(ids(QStringLiteral("devil chapter")), (QList<qint64>{c}));     // all words
    QVERIFY(ids(QStringLiteral("zebra")).isEmpty());
    QVERIFY(ids(QStringLiteral("!!!")).isEmpty());
    QCOMPARE(e.lib->allAnnotations().first().bookTitle, QStringLiteral("Book One"));
    // Edits are reflected in the index.
    QVERIFY(e.lib->updateAnnotation(c, QString(), QStringLiteral("now about wombats")));
    QVERIFY(ids(QStringLiteral("tasmanian")).isEmpty());
    QCOMPARE(ids(QStringLiteral("wombats")), (QList<qint64>{c}));
    // A wiped index comes back with rebuildSearchIndex.
    QCOMPARE(e.lib->rebuildSearchIndex(), 2);
    QCOMPARE(ids(QStringLiteral("wombats")), (QList<qint64>{c}));
    QCOMPARE(ids(QStringLiteral("marmots")), (QList<qint64>{a}));
    // Removing the annotation removes it from the index.
    QVERIFY(e.lib->removeAnnotation(a));
    QVERIFY(ids(QStringLiteral("marmots")).isEmpty());
  }

  void removingABookRemovesItsAnnotations() {
    Env e = makeLibrary();
    const qint64 b = addBook(e, QStringLiteral("Doomed"));
    const QString ch = QStringLiteral("Some doomed words here.");
    QVERIFY(e.lib->addAnnotation(noteOn(b, "c.xhtml", 0, QStringLiteral("doomed words"), 5, ch)) > 0);
    QCOMPARE(e.lib->allAnnotations(QStringLiteral("doomed")).size(), 1);
    QVERIFY(e.lib->removeBook(b));
    QCOMPARE(e.lib->annotationCount(b), 0);
    QVERIFY(e.lib->allAnnotations(QStringLiteral("doomed")).isEmpty());
    QVERIFY(e.lib->allAnnotations().isEmpty());
  }

  void bookmarkNotesRenameAndNearLookup() {
    Env e = makeLibrary();
    const qint64 b = addBook(e, QStringLiteral("Marked"));
    const qint64 other = addBook(e, QStringLiteral("Other"));
    Bookmark m;
    m.bookId = b;
    m.spineHref = QStringLiteral("ch1.xhtml");
    m.charOffset = 1000;
    m.snippet = QStringLiteral("a passage");
    m.label = QStringLiteral("Chapter 1 · 10%");
    m.note = QStringLiteral("first note");
    const qint64 id = e.lib->addBookmark(m);
    m.charOffset = 5000;
    m.note.clear();
    const qint64 id2 = e.lib->addBookmark(m);
    m.bookId = other;
    m.snippet = QStringLiteral("elsewhere");
    const qint64 id3 = e.lib->addBookmark(m);
    QVERIFY(id > 0 && id2 > 0 && id3 > 0);
    QCOMPARE(e.lib->bookmarks(b).first().note, QStringLiteral("first note"));
    QVERIFY(e.lib->updateBookmark(id, QStringLiteral("  The   opening "), QStringLiteral(" updated ")));
    QCOMPARE(e.lib->bookmarks(b).first().label, QStringLiteral("The opening"));
    QCOMPARE(e.lib->bookmarks(b).first().note, QStringLiteral("updated"));
    // Near lookup: same chapter, within the radius, nearest wins.
    QCOMPARE(e.lib->bookmarkNear(b, QStringLiteral("ch1.xhtml"), 1200, 400)->id, id);
    QCOMPARE(e.lib->bookmarkNear(b, QStringLiteral("ch1.xhtml"), 4700, 400)->id, id2);
    QVERIFY(!e.lib->bookmarkNear(b, QStringLiteral("ch1.xhtml"), 3000, 400));
    QVERIFY(!e.lib->bookmarkNear(b, QStringLiteral("ch2.xhtml"), 1000, 400));
    // Library-wide, newest first, with book titles, filterable (including a literal % and the title).
    const QList<Bookmark> all = e.lib->allBookmarks();
    QCOMPARE(all.size(), 3);
    QCOMPARE(all.first().id, id3);
    QCOMPARE(all.first().bookTitle, QStringLiteral("Other"));
    QCOMPARE(e.lib->allBookmarks(QStringLiteral("updated")).size(), 1);
    QCOMPARE(e.lib->allBookmarks(QStringLiteral("Marked")).size(), 2);
    QCOMPARE(e.lib->allBookmarks(QStringLiteral("elsewhere")).size(), 1);
    QCOMPARE(e.lib->allBookmarks(QStringLiteral("10%")).size(), 2);
    QVERIFY(e.lib->allBookmarks(QStringLiteral("zzz")).isEmpty());
  }

  // ---------- export ----------
  void markdownExportGroupsByChapterWithNotes() {
    Env e = makeLibrary();
    const QString path = writeLongBook(e.src, QStringLiteral("long.epub"), 3, 14, QStringLiteral("The Long Book"), QStringLiteral("Ada Writer"));
    const qint64 b = e.lib->importBook(path).bookId;
    QVERIFY(b > 0);
    const QString ch = QStringLiteral("alpha beta gamma delta epsilon zeta eta theta iota kappa");
    // Added out of order: the export is in reading order.
    QVERIFY(e.lib->addAnnotation(noteOn(b, "OEBPS/ch3.xhtml", 2, QStringLiteral("zeta eta"), ch.indexOf(QStringLiteral("zeta")), ch,
                                        QStringLiteral("green"), QStringLiteral("Third chapter thought"))) > 0);
    QVERIFY(e.lib->addAnnotation(noteOn(b, "OEBPS/ch1.xhtml", 0, QStringLiteral("beta gamma"), 6, ch, QStringLiteral("yellow"))) > 0);
    QVERIFY(e.lib->addAnnotation(noteOn(b, "OEBPS/ch1.xhtml", 0, QStringLiteral("iota kappa"), ch.indexOf(QStringLiteral("iota")), ch,
                                        QStringLiteral("pink"), QStringLiteral("Line one\nline two"))) > 0);
    Bookmark m;
    m.bookId = b;
    m.spineHref = QStringLiteral("OEBPS/ch2.xhtml");
    m.charOffset = 10;
    m.snippet = QStringLiteral("a bookmarked passage");
    m.label = QStringLiteral("Chapter 2: On Matters of Signal 2 · 33%");
    m.note = QStringLiteral("check this");
    QVERIFY(e.lib->addBookmark(m) > 0);

    QString err;
    const QString md = exportBookAnnotations(*e.lib, b, ExportFormat::Markdown, &err);
    QVERIFY2(!md.isEmpty(), qPrintable(err));
    QVERIFY(md.startsWith(QStringLiteral("# The Long Book\n\n*Ada Writer*\n")));
    QVERIFY(md.contains(QStringLiteral("3 highlights · 2 notes · 1 bookmark")));
    const int c1 = md.indexOf(QStringLiteral("## Chapter 1: On Matters of Signal 1"));
    const int c3 = md.indexOf(QStringLiteral("## Chapter 3: On Matters of Signal 3"));
    const int bm = md.indexOf(QStringLiteral("## Bookmarks"));
    QVERIFY(c1 > 0 && c3 > c1 && bm > c3);
    QVERIFY(!md.contains(QStringLiteral("## Chapter 2")));  // a chapter with only a bookmark is not a highlights section
    QVERIFY(md.contains(QStringLiteral("> beta gamma\n")));
    QVERIFY(md.indexOf(QStringLiteral("> beta gamma")) < md.indexOf(QStringLiteral("> iota kappa")));  // reading order inside the chapter
    QVERIFY(md.contains(QStringLiteral("**Note:** Line one\nline two")));
    QVERIFY(md.contains(QStringLiteral("**Note:** Third chapter thought")));
    QVERIFY(md.contains(QStringLiteral("Green highlight")));
    QVERIFY(md.contains(QStringLiteral("- **Chapter 2: On Matters of Signal 2**")));
    QVERIFY(md.contains(QStringLiteral("a bookmarked passage")));
    QVERIFY(md.contains(QStringLiteral("Note: check this")));

    const QString html = exportBookAnnotations(*e.lib, b, ExportFormat::Html, &err);
    QVERIFY(html.contains(QStringLiteral("<h1>The Long Book</h1>")));
    QVERIFY(html.contains(QStringLiteral("<blockquote class=\"green\">zeta eta</blockquote>")));
    QVERIFY(html.contains(QStringLiteral("<h2>Chapter 3: On Matters of Signal 3</h2>")));
    QVERIFY(html.contains(QStringLiteral("Line one\nline two")) || html.contains(QStringLiteral("Line one")));
  }

  void exportEscapesHtmlAndHandlesEmptyBooks() {
    Env e = makeLibrary();
    const qint64 b = addBook(e, QStringLiteral("Tags <b> & more"));
    QString err;
    const QString empty = exportBookAnnotations(*e.lib, b, ExportFormat::Markdown, &err);
    QVERIFY(empty.contains(QStringLiteral("No highlights, notes or bookmarks")));
    const QString ch = QStringLiteral("Use <script>alert(1)</script> carefully.");
    QVERIFY(e.lib->addAnnotation(noteOn(b, "c.xhtml", 0, QStringLiteral("<script>alert(1)</script>"), 4, ch)) > 0);
    const QString html = exportBookAnnotations(*e.lib, b, ExportFormat::Html, &err);
    QVERIFY(!html.contains(QStringLiteral("<script>alert")));
    QVERIFY(html.contains(QStringLiteral("&lt;script&gt;alert(1)&lt;/script&gt;")));
    QVERIFY(html.contains(QStringLiteral("Tags &lt;b&gt; &amp; more")));
    QVERIFY(exportBookAnnotations(*e.lib, 99999, ExportFormat::Markdown, &err).isEmpty());
    QVERIFY(!err.isEmpty());
  }

  void colorNamesAreStable() {
    QCOMPARE(annotationColors(), (QStringList{"yellow", "green", "blue", "pink", "orange"}));
  }
};

QTEST_GUILESS_MAIN(TstAnnotations)
#include "tst_annotations.moc"
