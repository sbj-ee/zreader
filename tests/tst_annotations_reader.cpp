// Highlights, notes and bookmarks in the reader view: they load real chapters into QtWebEngine (run under xvfb).
// The anchor maths itself is in tst_annotations; this checks the page side: drawing, selection, offsets that
// wrapping must not change, survival of restyling, sub/sup and MathML chapters, the panels, the context menu and
// the export from the reader.
#include "AnnotationExport.hpp"
#include "AnnotationsDialog.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "Library.hpp"
#include "NoteDialog.hpp"
#include "ReaderSettings.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

class TstAnnotationsReader : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  std::unique_ptr<ReaderWidget> reader_;
  qint64 longId_ = -1;
  qint64 subsupId_ = -1;

  Library::Options options() const {
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("data/library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("data/books"));
    return o;
  }
  QVariant eval(const QString& js, int timeoutMs = 10000) {
    QVariant result;
    bool done = false;
    reader_->evaluate(js, [&](const QVariant& v) {
      result = v;
      done = true;
    });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < timeoutMs) {
      QTest::qWait(10);
    }
    return result;
  }
  QJsonObject evalJson(const QString& js) {
    return QJsonDocument::fromJson(eval(QStringLiteral("JSON.stringify(") + js + QStringLiteral(")")).toString().toUtf8())
        .object();
  }
  void openAndWait(qint64 id) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->openBook(id);
    QVERIFY(loaded.wait(30000));
    QTest::qWait(700);
  }
  void gotoAndWait(int spineIndex, qint64 offset = 0) {
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    reader_->jumpTo(reader_->book()->spine().at(spineIndex).href, offset);
    if (spineIndex != reader_->spineIndex() || loaded.isEmpty()) {
      loaded.wait(20000);
    }
    QTest::qWait(900);
  }
  qint64 importBook(const QString& path) {
    const ImportResult r = lib_->importBook(path);
    return r.ok() ? r.bookId : -1;
  }
  QString pageText() { return eval(QStringLiteral("window.__zr.text()")).toString(); }
  QJsonObject marks() { return evalJson(QStringLiteral("window.__zr.marks()")); }

  // Waits until the page has drawn this chapter's highlights.
  bool waitApplied(QSignalSpy& spy, int ms = 15000) { return spy.count() > 0 || spy.wait(ms); }

  // Selects [s, e) of the chapter text in the page and highlights it. Returns the annotation id (0 = none).
  qint64 highlight(qint64 s, qint64 e, const QString& color = QStringLiteral("yellow"), const QString& note = {}) {
    if (!eval(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(s).arg(e)).toBool()) {
      return 0;
    }
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    qint64 id = -1;
    reader_->highlightSelection(color, note, [&](qint64 i) { id = i; });
    QElapsedTimer t;
    t.start();
    while (id < 0 && t.elapsed() < 10000) {
      QTest::qWait(10);
    }
    if (id > 0) {
      waitApplied(applied);
    }
    return id;
  }
  // [start, end) of the first occurrence of `needle` in the chapter text.
  QPair<qint64, qint64> find(const QString& needle, qint64 from = 0) {
    const qsizetype i = pageText().indexOf(needle, from);
    return {i, i + needle.size()};
  }
  // The page's DOM text has no space where the chapter text puts one between blocks, so compare without any.
  static QString norm(const QString& s) { return s.simplified().remove(QLatin1Char(' ')); }

 private slots:
  void initTestCase() {
    qputenv("ZREADER_NO_DIALOGS", "1");
    QVERIFY(dir_.isValid());
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("src"))));
    lib_ = std::make_unique<Library>(options());
    QVERIFY(lib_->open());
    longId_ = importBook(writeLongBook(dir_.filePath(QStringLiteral("src")), QStringLiteral("long.epub"), 4, 30));
    subsupId_ = importBook(writeSubSupBook(dir_.filePath(QStringLiteral("src"))));
    QVERIFY(longId_ > 0);
    QVERIFY(subsupId_ > 0);
    reader_ = std::make_unique<ReaderWidget>(lib_.get());
    reader_->resize(1000, 720);
    reader_->show();
    QVERIFY(QTest::qWaitForWindowExposed(reader_.get()));
  }
  void cleanupTestCase() {
    reader_.reset();
    lib_.reset();
  }

  // ---- drawing, selection, offsets ----

  void highlightDrawsTheSelectionAndLeavesOffsetsAlone() {
    openAndWait(longId_);
    gotoAndWait(1, 0);
    const QString before = pageText();
    QVERIFY(before.size() > 1000);
    // A passage of ~220 characters that starts and ends on a letter (it crosses inline markup and entities).
    qint64 s = 400, e = 620;
    while (before.at(s).isSpace()) ++s;
    while (before.at(e - 1).isSpace()) --e;
    const qint64 id = highlight(s, e, QStringLiteral("green"));
    QVERIFY(id > 0);
    const auto a = lib_->annotation(id);
    QVERIFY(a);
    QCOMPARE(a->start, s);
    QCOMPARE(a->end, e);
    QCOMPARE(a->quote, before.mid(s, e - s));
    QCOMPARE(a->prefix, before.mid(s - 40, 40));
    QCOMPARE(a->suffix, before.mid(e, 40));
    QCOMPARE(a->spineHref, reader_->currentSpineHref());
    // Drawn: the pieces add up to the passage, in the highlight colour, and the chapter text is unchanged.
    const QJsonObject m = marks();
    QVERIFY(m.contains(QString::number(id)));
    const QJsonObject mark = m.value(QString::number(id)).toObject();
    QCOMPARE(norm(mark.value(QStringLiteral("text")).toString()), norm(a->quote));
    QCOMPARE(mark.value(QStringLiteral("color")).toString(), QStringLiteral("green"));
    QCOMPARE(pageText(), before);
    // Selecting the same range again (now across the wrappers) gives the same offsets.
    QVERIFY(eval(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(s).arg(e)).toBool());
    const QJsonObject sel = evalJson(QStringLiteral("window.__zr.selectionInfo()"));
    QVERIFY(sel.value(QStringLiteral("ok")).toBool());
    QCOMPARE(qint64(sel.value(QStringLiteral("start")).toDouble()), s);
    QCOMPARE(qint64(sel.value(QStringLiteral("end")).toDouble()), e);
    // Reading position maths (the same offsets) still works with the wrappers in place.
    eval(QStringLiteral("window.__zr.scrollToOffset(%1); 1").arg(s));
    QTest::qWait(300);
    const QJsonObject st = evalJson(QStringLiteral("window.__zr.state()"));
    QVERIFY(qAbs(qint64(st.value(QStringLiteral("offset")).toDouble()) - s) < 700);
  }

  void colourComesFromTheTheme() {
    const QList<ReaderTheme>& themes = readerThemes();
    QVERIFY(themes.size() >= 4);
    const QJsonObject m = marks();
    QVERIFY(!m.isEmpty());
    const QString firstId = m.keys().first();
    for (const ReaderTheme& t : themes) {
      ReaderSettings st = reader_->settings();
      st.themeId = t.id;
      reader_->setSettings(st);
      QTest::qWait(500);
      const QString css = eval(QStringLiteral("(function(){var m=document.querySelector('mark.zr-hl[data-id=\"%1\"]');"
                                              "return m?getComputedStyle(m).backgroundColor:'';})()")
                                   .arg(firstId))
                              .toString();
      const QColor want = t.highlight(QStringLiteral("green"));
      QVERIFY2(css.startsWith(QStringLiteral("rgba(%1, %2, %3").arg(want.red()).arg(want.green()).arg(want.blue())), qPrintable(t.id + QStringLiteral(": ") + css));
      // Dark pages get a weaker tint.
      QVERIFY(t.highlight(QStringLiteral("green")).alphaF() < 0.5);
    }
    QVERIFY(readerThemeById(QStringLiteral("dark")).highlight(QStringLiteral("green")).alphaF() <
            readerThemeById(QStringLiteral("light")).highlight(QStringLiteral("green")).alphaF());
    ReaderSettings st = reader_->settings();
    st.themeId = QStringLiteral("light");
    reader_->setSettings(st);
    QTest::qWait(400);
  }

  void survivesFontThemeAndModeChangesAndReload() {
    const QString before = pageText();
    const QJsonObject m0 = marks();
    QVERIFY(!m0.isEmpty());
    const QString id = m0.keys().first();
    const QString quote = norm(m0.value(id).toObject().value(QStringLiteral("text")).toString());
    ReaderSettings base = reader_->settings();
    const auto stillThere = [&](const char* what) {
      const QJsonObject m = marks();
      QVERIFY2(m.contains(id), what);
      QCOMPARE(norm(m.value(id).toObject().value(QStringLiteral("text")).toString()), quote);
      QCOMPARE(pageText(), before);
    };
    ReaderSettings st = base;
    st.fontSize = 30;
    st.fontFamily = QStringLiteral("Sans Serif");
    st.lineHeight = 2.0;
    reader_->setSettings(st);
    QTest::qWait(600);
    stillThere("bigger sans text");
    st.themeId = QStringLiteral("zterminal");
    reader_->setSettings(st);
    QTest::qWait(600);
    stillThere("zterminal theme");
    st.paged = true;
    reader_->setSettings(st);
    QTest::qWait(900);
    stillThere("paged");
    st.columns = 2;
    reader_->setSettings(st);
    QTest::qWait(900);
    stillThere("two-page spread");
    st.paged = false;
    st.columns = 1;
    st.themeId = QStringLiteral("sepia");
    reader_->setSettings(st);
    QTest::qWait(900);
    stillThere("back to continuous");
    // A fresh load of the chapter draws the stored highlight again from the database.
    gotoAndWait(0, 0);
    QVERIFY(!marks().contains(id));
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    gotoAndWait(1, 0);
    QTest::qWait(500);
    waitApplied(applied);
    const QJsonObject again = marks();
    QVERIFY(again.contains(id));
    QCOMPARE(norm(again.value(id).toObject().value(QStringLiteral("text")).toString()), quote);
    reader_->setSettings(base);
    QTest::qWait(500);
  }

  void changingTheColourAndNoteRedraws() {
    const QJsonObject m0 = marks();
    const qint64 id = m0.keys().first().toLongLong();
    reader_->setAnnotationColor(id, QStringLiteral("pink"));
    QTRY_COMPARE_WITH_TIMEOUT(marks().value(QString::number(id)).toObject().value(QStringLiteral("color")).toString(),
                              QStringLiteral("pink"), 8000);
    QVERIFY(lib_->updateAnnotation(id, QStringLiteral("pink"), QStringLiteral("remember this")));
    reader_->refreshHighlights();
    QTRY_COMPARE_WITH_TIMEOUT(marks().value(QString::number(id)).toObject().value(QStringLiteral("note")).toString(),
                              QStringLiteral("remember this"), 8000);
    // Same passage highlighted again: the colour changes, no duplicate row.
    const auto a = lib_->annotation(id);
    QVERIFY(a);
    const int before = lib_->annotations(longId_).size();
    QCOMPARE(highlight(a->start, a->end, QStringLiteral("blue")), id);
    QCOMPARE(lib_->annotations(longId_).size(), before);
    QCOMPARE(lib_->annotation(id)->color, QStringLiteral("blue"));
    QCOMPARE(lib_->annotation(id)->note, QStringLiteral("remember this"));
  }

  void overlappingHighlightsBothDraw() {
    const auto a = lib_->annotations(longId_).first();
    const qint64 mid = (a.start + a.end) / 2;
    qint64 s = mid;
    const QString t = pageText();
    while (t.at(s).isSpace()) ++s;
    qint64 e = a.end + 60;
    while (t.at(e - 1).isSpace()) --e;
    const qint64 id2 = highlight(s, e, QStringLiteral("orange"));
    QVERIFY(id2 > 0);
    const QJsonObject m = marks();
    QVERIFY(m.contains(QString::number(a.id)));
    QVERIFY(m.contains(QString::number(id2)));
    QCOMPARE(norm(m.value(QString::number(a.id)).toObject().value(QStringLiteral("text")).toString()), norm(a.quote));
    QCOMPARE(norm(m.value(QString::number(id2)).toObject().value(QStringLiteral("text")).toString()),
             norm(t.mid(s, e - s)));
    QCOMPARE(pageText(), t);
    reader_->removeAnnotation(id2);
    QTRY_VERIFY_WITH_TIMEOUT(!marks().contains(QString::number(id2)), 8000);
    QVERIFY(marks().contains(QString::number(a.id)));
  }

  // ---- empty / refused selections ----

  void noSelectionHighlightsNothing() {
    eval(QStringLiteral("window.__zr.clearSelection(); 1"));
    qint64 id = -1;
    reader_->highlightSelection(QStringLiteral("yellow"), {}, [&](qint64 i) { id = i; });
    QTRY_COMPARE_WITH_TIMEOUT(id, qint64(0), 5000);
    const QJsonObject sel = evalJson(QStringLiteral("window.__zr.selectionInfo()"));
    QVERIFY(!sel.value(QStringLiteral("ok")).toBool());
    QCOMPARE(sel.value(QStringLiteral("reason")).toString(), QStringLiteral("empty"));
  }

  // ---- sub/sup and math ----

  void subSupSelectionsAreAnchoredAndRedrawn() {
    openAndWait(subsupId_);
    gotoAndWait(0, 0);
    const QString text = pageText();
    const auto chem = find(QStringLiteral("Water is H"));
    QVERIFY(chem.first >= 0);
    // "Water is H2O and carbon dioxide is CO2" runs across <sub> elements.
    const QString passage = QStringLiteral("Water is H2O and carbon dioxide is CO2");
    const qint64 s = chem.first;
    QVERIFY2(text.mid(s, passage.size()) == passage, qPrintable(text.mid(s, 60)));
    const qint64 id = highlight(s, s + passage.size(), QStringLiteral("blue"));
    QVERIFY(id > 0);
    QCOMPARE(lib_->annotation(id)->quote, passage);
    QCOMPARE(norm(marks().value(QString::number(id)).toObject().value(QStringLiteral("text")).toString()), norm(passage));
    QVERIFY(marks().value(QString::number(id)).toObject().value(QStringLiteral("pieces")).toInt() >= 3);
    QCOMPARE(pageText(), text);
    // Nested scripts and the stacked pair too.
    const qint64 ns = text.indexOf(QStringLiteral("The variable"));
    const qint64 ne = text.indexOf(QStringLiteral("and 2"), ns) + 5;
    const qint64 id2 = highlight(ns, ne, QStringLiteral("yellow"));
    QVERIFY(id2 > 0);
    QCOMPARE(norm(marks().value(QString::number(id2)).toObject().value(QStringLiteral("text")).toString()),
             norm(text.mid(ns, ne - ns)));
    QCOMPARE(pageText(), text);
    // Reload: both come back.
    gotoAndWait(2, 0);
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    gotoAndWait(0, 0);
    waitApplied(applied);
    QVERIFY(marks().contains(QString::number(id)));
    QVERIFY(marks().contains(QString::number(id2)));
  }

  void mathSelections() {
    openAndWait(subsupId_);
    gotoAndWait(1, 0);
    // MathJax typesets the equations as SVG; the book's own <math> stays (hidden) and counts in the offsets.
    QTRY_VERIFY_WITH_TIMEOUT(eval(QStringLiteral("window.__zr.mathState()")).toString().startsWith(QStringLiteral("ok")), 40000);
    const QString text = pageText();
    const qint64 a = text.indexOf(QStringLiteral("Inline:"));
    const qint64 b = text.indexOf(QStringLiteral("in a sentence."));
    QVERIFY(a >= 0 && b > a);
    const qint64 e = b + QStringLiteral("in a sentence.").size();

    // A selection inside the equation only: refused, with the reason.
    QVERIFY(eval(QStringLiteral("(function(){var m=document.querySelector('#inlinemath math');var r=document.createRange();"
                                "r.selectNodeContents(m);var s=getSelection();s.removeAllRanges();s.addRange(r);return true;})()"))
                .toBool());
    const QJsonObject inside = evalJson(QStringLiteral("window.__zr.selectionInfo()"));
    QVERIFY(!inside.value(QStringLiteral("ok")).toBool());
    QCOMPARE(inside.value(QStringLiteral("reason")).toString(), QStringLiteral("math"));
    qint64 none = -1;
    reader_->highlightSelection(QStringLiteral("yellow"), {}, [&](qint64 i) { none = i; });
    QTRY_COMPARE_WITH_TIMEOUT(none, qint64(0), 5000);

    // Across the equation: the sentence around it is highlighted, the equation is not wrapped.
    const qint64 id = highlight(a, e, QStringLiteral("green"));
    QVERIFY(id > 0);
    const auto an = lib_->annotation(id);
    QVERIFY(an);
    QCOMPARE(an->quote, text.mid(a, e - a));  // the quote keeps the equation's text, so offsets stay exact
    const QJsonObject mk = marks().value(QString::number(id)).toObject();
    const QString drawn = norm(mk.value(QStringLiteral("text")).toString());
    // Only the text around the equation is tinted (the equation's own text is not).
    QCOMPARE(drawn, norm(QStringLiteral("Inline: in a sentence.")));
    QVERIFY(eval(QStringLiteral("document.querySelectorAll('math mark.zr-hl, mjx-container mark.zr-hl').length")).toInt() == 0);
    QCOMPARE(pageText(), text);
    // After a reload the same thing is drawn.
    gotoAndWait(0, 0);
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    gotoAndWait(1, 0);
    waitApplied(applied);
    QVERIFY(marks().contains(QString::number(id)));
    QCOMPARE(pageText(), text);
    // A highlight made only of an equation has nothing to draw: stored, reported as not drawn.
    Annotation onlyMath;
    onlyMath.bookId = subsupId_;
    onlyMath.spineHref = reader_->currentSpineHref();
    onlyMath.spineIndex = 1;
    const qint64 ps = text.indexOf(QStringLiteral("Inline: ")) + 8;
    onlyMath.start = ps;
    onlyMath.end = ps + 1;
    onlyMath.quote = text.mid(ps, 1);
    onlyMath.prefix = text.mid(ps - 8, 8);
    onlyMath.suffix = text.mid(ps + 1, 40);
    const qint64 oid = lib_->addAnnotation(onlyMath);
    QVERIFY(oid > 0);
    QSignalSpy applied2(reader_.get(), &ReaderWidget::highlightsApplied);
    reader_->refreshHighlights();
    QVERIFY(applied2.wait(10000));
    QCOMPARE(applied2.last().at(1).toInt(), 1);
    QVERIFY(!marks().contains(QString::number(oid)));
    lib_->removeAnnotation(oid);
  }

  // ---- re-anchoring ----

  void staleOffsetsAreFoundAgainByQuote() {
    openAndWait(longId_);
    gotoAndWait(2, 0);
    const QString text = pageText();
    const qint64 s = text.indexOf(QStringLiteral("zeitgeist3"));
    QVERIFY(s > 40);
    Annotation a;
    a.bookId = longId_;
    a.spineHref = reader_->currentSpineHref();
    a.spineIndex = 2;
    a.start = s + 33;  // wrong: as if text had been inserted before it
    a.end = s + 33 + 10;
    a.quote = QStringLiteral("zeitgeist3");
    a.prefix = text.mid(s - 40, 40);
    a.suffix = text.mid(s + 10, 40);
    const qint64 id = lib_->addAnnotation(a);
    Annotation gone = a;
    gone.quote = QStringLiteral("this passage was removed from the book");
    gone.prefix = gone.suffix = QStringLiteral("nothing like it");
    const qint64 goneId = lib_->addAnnotation(gone);
    QVERIFY(id > 0 && goneId > 0);
    QSignalSpy applied(reader_.get(), &ReaderWidget::highlightsApplied);
    reader_->refreshHighlights();
    QVERIFY(applied.wait(10000));
    QCOMPARE(applied.last().at(0).toInt(), 1);
    QCOMPARE(lib_->annotation(id)->start, s);  // the corrected range was saved
    QCOMPARE(lib_->annotation(id)->end, s + 10);
    QVERIFY(marks().contains(QString::number(id)));
    QVERIFY(reader_->orphanedAnnotations().contains(goneId));
    QVERIFY(!reader_->orphanedAnnotations().contains(id));
    QVERIFY(!marks().contains(QString::number(goneId)));
    // The orphan stays in the list, marked.
    bool flagged = false;
    for (int i = 0; i < reader_->highlightList()->count(); ++i) {
      if (reader_->highlightList()->item(i)->text().contains(QStringLiteral("no longer in the text"))) {
        flagged = true;
      }
    }
    QVERIFY(flagged);
    lib_->removeAnnotation(goneId);
    lib_->removeAnnotation(id);
    reader_->refreshHighlights();
    QTest::qWait(300);
  }

  // ---- panels, bookmarks ----

  void highlightsPanelListsAndJumps() {
    openAndWait(longId_);
    gotoAndWait(1, 0);
    QListWidget* list = reader_->highlightList();
    const int n = int(lib_->annotations(longId_).size());
    QVERIFY(n >= 1);
    QCOMPARE(list->count(), n);
    QCOMPARE(reader_->panelTabs()->tabText(3), QStringLiteral("Highlights"));
    reader_->showPanel(3);
    QCOMPARE(reader_->panelTabs()->currentIndex(), 3);
    QVERIFY(reader_->panelVisible());
    QVERIFY(list->item(0)->text().contains(QStringLiteral("remember this")));
    // The filter hides what does not match.
    reader_->highlightFilter()->setText(QStringLiteral("no such words anywhere"));
    QVERIFY(list->item(0)->isHidden());
    reader_->highlightFilter()->setText(QStringLiteral("remember"));
    QVERIFY(!list->item(0)->isHidden());
    reader_->highlightFilter()->clear();
    // Clicking jumps to the chapter and the passage.
    const auto a = lib_->annotations(longId_).first();
    gotoAndWait(0, 0);
    QSignalSpy loaded(reader_.get(), &ReaderWidget::chapterLoaded);
    emit list->itemClicked(list->item(0));
    QVERIFY(loaded.wait(20000));
    QTest::qWait(900);
    QCOMPARE(reader_->currentSpineHref(), a.spineHref);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(reader_->currentOffset() - a.start) < 900, 8000);
    reader_->showPanel(-1);
  }

  void bookmarkToggleAndPanel() {
    openAndWait(longId_);
    gotoAndWait(2, 0);
    QTest::qWait(600);
    QCOMPARE(lib_->bookmarks(longId_).size(), 0);
    QVERIFY(!reader_->hasBookmarkHere());
    QCOMPARE(reader_->bookmarkAction()->text(), QStringLiteral("Add bookmark"));
    reader_->bookmarkAction()->trigger();  // the menu item / Ctrl+D
    QTRY_COMPARE_WITH_TIMEOUT(lib_->bookmarks(longId_).size(), 1, 5000);
    QVERIFY(reader_->hasBookmarkHere());
    QCOMPARE(reader_->bookmarkAction()->text(), QStringLiteral("Remove bookmark"));
    QCOMPARE(reader_->bookmarkList()->count(), 1);
    const QString row = reader_->bookmarkList()->item(0)->text();
    QVERIFY2(row.contains(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"))), qPrintable(row));
    // A note on it shows in the list and is searchable.
    const Bookmark b = lib_->bookmarks(longId_).first();
    QVERIFY(lib_->updateBookmark(b.id, QStringLiteral("Mile marker"), QStringLiteral("come back to this")));
    reader_->refreshBookmarks();
    QVERIFY(reader_->bookmarkList()->item(0)->text().contains(QStringLiteral("Mile marker")));
    QVERIFY(reader_->bookmarkList()->item(0)->text().contains(QStringLiteral("come back to this")));
    reader_->bookmarkFilter()->setText(QStringLiteral("nothing like this"));
    QVERIFY(reader_->bookmarkList()->item(0)->isHidden());
    reader_->bookmarkFilter()->clear();
    reader_->bookmarkAction()->trigger();  // again: removes it
    QTRY_COMPARE_WITH_TIMEOUT(lib_->bookmarks(longId_).size(), 0, 5000);
    QCOMPARE(reader_->bookmarkList()->count(), 0);
    QCOMPARE(reader_->bookmarkAction()->text(), QStringLiteral("Add bookmark"));
  }

  // ---- context menu ----

  void contextMenuOffersHighlightingForASelectionAndEditingForAHighlight() {
    openAndWait(longId_);
    gotoAndWait(3, 0);
    const QString text = pageText();
    qint64 s = 300, e = 380;
    while (text.at(s).isSpace()) ++s;
    while (text.at(e - 1).isSpace()) --e;
    QVERIFY(eval(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(s).arg(e)).toBool());
    QVariantMap info = QJsonDocument::fromJson(
                           eval(QStringLiteral("JSON.stringify(window.__zr.contextInfo(5,5))")).toString().toUtf8())
                           .object()
                           .toVariantMap();
    QVERIFY(info.value(QStringLiteral("sel")).toMap().value(QStringLiteral("ok")).toBool());
    std::unique_ptr<QMenu> menu(reader_->contextMenuFor(info));
    QVERIFY(menu->findChild<QMenu*>(QStringLiteral("ctxHighlightMenu")));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("ctx.addNote")));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("ctx.copy")));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("ctx.bookmark")));
    QVERIFY(!menu->findChild<QAction*>(QStringLiteral("ctx.removeHighlight")));
    for (const QString& c : annotationColors()) {
      QVERIFY(menu->findChild<QAction*>(QStringLiteral("ctx.highlight.") + c));
    }
    // Same entries as the Reader menu's colour submenu.
    QCOMPARE(reader_->highlightMenu()->actions().size(), annotationColors().size());
    QAction* pink = menu->findChild<QAction*>(QStringLiteral("ctx.highlight.pink"));
    const int before = int(lib_->annotations(longId_).size());
    pink->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(int(lib_->annotations(longId_).size()), before + 1, 5000);
    const Annotation made = lib_->annotations(longId_).last();
    QCOMPARE(made.color, QStringLiteral("pink"));
    QCOMPARE(made.start, s);
    QTRY_VERIFY_WITH_TIMEOUT(marks().contains(QString::number(made.id)), 8000);
    // Right click on the highlight itself: a point inside the mark finds it.
    eval(QStringLiteral("document.querySelector('mark.zr-hl[data-id=\"%1\"]').scrollIntoView({block:'center'}); 1").arg(made.id));
    QTest::qWait(300);
    const QJsonObject rect2 = evalJson(QStringLiteral(
        "(function(){var m=document.querySelector('mark.zr-hl[data-id=\"%1\"]');"
        "var r=m.getClientRects()[0];return {x:r.left+Math.min(6,r.width/2),y:r.top+r.height/2};})()")
                                           .arg(made.id));
    const qint64 hit = eval(QStringLiteral("window.__zr.markAtPoint(%1, %2)")
                                .arg(rect2.value(QStringLiteral("x")).toDouble())
                                .arg(rect2.value(QStringLiteral("y")).toDouble()))
                           .toLongLong();
    QCOMPARE(hit, made.id);
    QVariantMap info2;
    info2.insert(QStringLiteral("mark"), made.id);
    std::unique_ptr<QMenu> menu2(reader_->contextMenuFor(info2));
    QVERIFY(menu2->findChild<QAction*>(QStringLiteral("ctx.editNote")));
    QVERIFY(menu2->findChild<QMenu*>(QStringLiteral("ctxColorMenu")));
    QVERIFY(menu2->findChild<QAction*>(QStringLiteral("ctx.color.pink"))->isChecked());
    QVERIFY(!menu2->findChild<QAction*>(QStringLiteral("ctx.highlight.pink")));
    QAction* blue = menu2->findChild<QAction*>(QStringLiteral("ctx.color.blue"));
    blue->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(lib_->annotation(made.id)->color, QStringLiteral("blue"), 5000);
    menu2->findChild<QAction*>(QStringLiteral("ctx.removeHighlight"))->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!lib_->annotation(made.id).has_value(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!marks().contains(QString::number(made.id)), 8000);
    // And the asynchronous path used by a real right click runs without a menu in the headless test.
    reader_->requestContextMenu(QPoint(20, 20), reader_->mapToGlobal(QPoint(20, 20)), false);
    QTest::qWait(300);
  }

  // ---- export ----

  void exportFromTheReader() {
    openAndWait(longId_);
    gotoAndWait(1, 0);
    const QString md = dir_.filePath(QStringLiteral("out/notes.md"));
    const QString html = dir_.filePath(QStringLiteral("out/notes.html"));
    QVERIFY(QDir().mkpath(dir_.filePath(QStringLiteral("out"))));
    QString err;
    QVERIFY2(reader_->exportAnnotationsTo(md, &err), qPrintable(err));
    QVERIFY2(reader_->exportAnnotationsTo(html, &err), qPrintable(err));
    QFile f(md);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString mdText = QString::fromUtf8(f.readAll());
    const auto a = lib_->annotations(longId_).first();
    QVERIFY(mdText.startsWith(QStringLiteral("# The Long Book")));
    QVERIFY(mdText.contains(QStringLiteral("Ada Writer")));
    QVERIFY(mdText.contains(QStringLiteral("> ") + a.quote.left(40)));
    QVERIFY(mdText.contains(QStringLiteral("remember this")));
    QVERIFY(mdText.contains(QStringLiteral("## ")));
    QFile h(html);
    QVERIFY(h.open(QIODevice::ReadOnly));
    const QString hText = QString::fromUtf8(h.readAll());
    QVERIFY(hText.contains(QStringLiteral("<blockquote")));
    QVERIFY(hText.contains(QStringLiteral("remember this")));
    QVERIFY(!hText.contains(QStringLiteral("<script")));
  }

  // ---- library-wide window and the note editor ----

  void libraryWideDialogListsAndOpens() {
    AnnotationsDialog dlg(lib_.get(), readerThemeById(QStringLiteral("light")));
    dlg.show();
    QVERIFY(dlg.highlightList()->count() >= 2);  // long book + sub/sup book
    QCOMPARE(dlg.tabs()->count(), 2);
    QString texts;
    for (int i = 0; i < dlg.highlightList()->count(); ++i) {
      texts += dlg.highlightList()->item(i)->text();
    }
    QVERIFY(texts.contains(QStringLiteral("The Long Book")));
    QVERIFY(texts.contains(QStringLiteral("subsup")) || texts.contains(QStringLiteral("Sub")));
    dlg.filterEdit()->setText(QStringLiteral("remember"));
    QCOMPARE(dlg.highlightList()->count(), 1);
    QSignalSpy open(&dlg, &AnnotationsDialog::openRequested);
    dlg.tabs()->setCurrentIndex(AnnotationsDialog::Highlights);
    dlg.highlightList()->setCurrentRow(0);
    QCOMPARE(dlg.currentBookId(), longId_);
    dlg.openCurrent();
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.first().at(0).toLongLong(), longId_);
    QString err;
    const QString out = dir_.filePath(QStringLiteral("out/dialog.md"));
    QVERIFY2(dlg.exportBook(longId_, out, &err), qPrintable(err));
    QVERIFY(QFileInfo(out).size() > 100);
    dlg.filterEdit()->clear();
    const int n = dlg.highlightList()->count();
    dlg.highlightList()->setCurrentRow(0);
    dlg.deleteCurrent(false);
    QCOMPARE(dlg.highlightList()->count(), n - 1);
  }

  void noteDialogReturnsNoteAndColour() {
    NoteDialog dlg(QStringLiteral("Add note"), QStringLiteral("a quoted passage"), QStringLiteral("old"),
                   QStringLiteral("green"));
    QCOMPARE(dlg.note(), QStringLiteral("old"));
    QCOMPARE(dlg.color(), QStringLiteral("green"));
    QCOMPARE(dlg.colorButtons().size(), annotationColors().size());
    dlg.setColor(QStringLiteral("orange"));
    dlg.editor()->setPlainText(QStringLiteral("  new note \n"));
    QCOMPARE(dlg.color(), QStringLiteral("orange"));
    QCOMPARE(dlg.note(), QStringLiteral("new note"));
    NoteDialog bm(QStringLiteral("Bookmark note"), QStringLiteral("x"), QString(), QString());
    QVERIFY(bm.colorButtons().isEmpty());
    QVERIFY(bm.color().isEmpty());
  }
};

int main(int argc, char** argv) {
  registerEpubScheme();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && qEnvironmentVariableIsEmpty("DISPLAY") &&
      qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    std::fprintf(stderr, "tst_annotations_reader: no display (run under xvfb-run); skipping\n");
    return 77;
  }
  QApplication app(argc, argv);
  TstAnnotationsReader t;
  return QTest::qExec(&t, argc, argv);
}
#include "tst_annotations_reader.moc"
