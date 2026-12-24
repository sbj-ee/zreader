// The PDF reader widget (0.4.0): layout and fit, zoom, the outline as contents, search hits drawn on the page,
// selection and copy, bookmarks, the position saved and restored, and the rule that a page is never recoloured:
// the night theme changes the surround only. Fixture: tests/data/pdf/outline.pdf.
#include "EpubFixture.hpp"

#include <QTreeWidget>
#include "Anchor.hpp"
#include "AnnotationExport.hpp"
#include "Library.hpp"
#include "PdfReaderWidget.hpp"
#include "StyleTokens.hpp"

#include <QApplication>
#include <QClipboard>
#include <QListWidget>
#include <QMenu>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QScrollBar>
#include <QIcon>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QToolBar>
#include <QToolButton>
#include <QtTest>

using namespace zreader;

class TstPdfReader : public QObject {
  Q_OBJECT
  QTemporaryDir dir_;
  std::unique_ptr<Library> lib_;
  qint64 id_ = 0;

  QImage grabView(PdfReaderWidget& w) { return w.view()->viewport()->grab().toImage(); }

 private slots:
  void initTestCase() {
    QVERIFY(dir_.isValid());
    if (!qEnvironmentVariableIsEmpty("ZREADER_SHOT_DIR")) {
      QIcon::setThemeName(QStringLiteral("gnome"));  // a headless run has no desktop icon theme; the shots need the arrow
    }
    Library::Options o;
    o.dbPath = dir_.filePath(QStringLiteral("library.db"));
    o.booksDir = dir_.filePath(QStringLiteral("books"));
    lib_ = std::make_unique<Library>(o);
    QVERIFY(lib_->open());
    const ImportResult r = lib_->importBook(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    id_ = r.bookId;
  }

  void opensAndFitsWidth() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QString err;
    QVERIFY2(w.openBook(id_, &err), qPrintable(err));
    QCOMPARE(w.bookTitle(), QStringLiteral("Fixture Calculus"));
    QCOMPARE(w.view()->pageCount(), 3);
    QCOMPARE(w.view()->fit(), PdfPageView::Fit::Width);
    const QRectF r = w.view()->pageRect(0);
    const int vw = w.view()->viewport()->width();
    QVERIFY(std::abs(r.width() - (vw - 2 * pdfTokens(QStringLiteral("light")).sideMargin)) <= 2);
    QVERIFY(w.positionText().startsWith(QStringLiteral("Page 1 of 3")));
  }

  void fitPageShowsAWholePage() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    w.view()->setFit(PdfPageView::Fit::Page);
    QVERIFY(w.view()->pageRect(0).height() <= w.view()->viewport()->height());
    const double z = w.view()->zoom();
    w.view()->zoomBy(1.2);
    QCOMPARE(w.view()->fit(), PdfPageView::Fit::Custom);
    QVERIFY(w.view()->zoom() > z);
  }

  void outlineIsTheContents() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(w.openBook(id_));
    QCOMPARE(w.tocEntryCount(), 4);  // Limits > One-sided limits, Integrals, Series
  }

  // 0.4.1 regression: Contents follows the page and keeps the clicked (deeper) entry instead of its parent.
  void contentsKeepsClickedSectionAndFollowsPage() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    w.showContents(true);
    QTreeWidget* toc = w.tocTree();
    QTreeWidgetItem* limits = toc->topLevelItem(0);
    QVERIFY(limits && limits->childCount() == 1);
    QTreeWidgetItem* oneSided = limits->child(0);  // same page as "Limits"
    toc->expandItem(limits);
    QTest::qWait(50);
    const QRect r = toc->visualItemRect(oneSided);
    QTest::mouseClick(toc->viewport(), Qt::LeftButton, {}, r.center());
    QTest::qWait(200);
    QCOMPARE(toc->currentItem(), oneSided);
    // ...and it went to the subsection's place on the page, not the top of page 1.
    QCOMPARE(w.view()->currentPage(), 0);
    QVERIFY2(w.view()->currentPageY() > 0.1, qPrintable(QString::number(w.view()->currentPageY())));
    w.goToPage(2);
    QTest::qWait(200);
    QCOMPARE(toc->currentItem()->text(0), QStringLiteral("Series"));
    w.goToPage(1);
    QTest::qWait(200);
    QCOMPARE(toc->currentItem()->text(0), QStringLiteral("Integrals"));
  }

  void goToPageMovesAndReportsPosition() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    w.goToPage(2);
    QCOMPARE(w.view()->currentPage(), 2);
    QVERIFY(w.positionText().startsWith(QStringLiteral("Page 3 of 3")));
  }

  void positionIsSavedAndRestored() {
    {
      PdfReaderWidget w(lib_.get());
      w.resize(900, 600);
      w.show();
      QVERIFY(QTest::qWaitForWindowExposed(&w));
      QVERIFY(w.openBook(id_));
      w.view()->setFit(PdfPageView::Fit::Page);
      w.goToPage(1);
      w.closeBook();
    }
    const auto st = lib_->pdfState(id_);
    QVERIFY(st.has_value());
    QCOMPARE(st->page, 1);
    QCOMPARE(st->fit, QStringLiteral("page"));
    PdfReaderWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    QCOMPARE(w.view()->fit(), PdfPageView::Fit::Page);
    QCOMPARE(w.view()->currentPage(), 1);
    w.view()->setFit(PdfPageView::Fit::Width);
    w.goToPage(0);
    w.closeBook();
  }

  void searchListsPagesAndHighlights() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    const QImage before = grabView(w);
    w.search(QStringLiteral("Searchword alpha"));
    QCOMPARE(w.searchHitCount(), 2);  // pages 1 and 3
    QCOMPARE(w.view()->currentPage(), 0);
    QVERIFY(w.view()->showMatch(2));
    QVERIFY(w.view()->currentPage() >= 1);
    QVERIFY(!w.view()->showMatch(1));  // page 2 has "Searchword beta"
    QVERIFY(w.view()->showMatch(0));
    QApplication::processEvents();
    QVERIFY(grabView(w) != before);  // the hit is painted
    w.search(QString());
    QCOMPARE(w.searchHitCount(), 0);
  }

  // 0.4.3: the Library button carries its label (like the ePub reader's), Esc and Alt+Left go back, and Esc with text
  // selected clears the selection first. ZREADER_SHOT_DIR, if set, receives a grab of the toolbar.
  void libraryButtonLabelledAndEscGoesBack() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    auto* bar = w.findChild<QToolBar*>(QStringLiteral("pdfToolbar"));
    QVERIFY(bar);
    const QByteArray shotDir = qgetenv("ZREADER_SHOT_DIR");
    if (!shotDir.isEmpty()) {
      bar->grab().save(QString::fromLocal8Bit(shotDir) + QStringLiteral("/pdf-toolbar.png"));
      w.grab().save(QString::fromLocal8Bit(shotDir) + QStringLiteral("/pdf-reader.png"));
    }
    QAction* lib = nullptr;
    for (QAction* a : bar->actions()) {
      if (a->text() == QStringLiteral("Library")) {
        lib = a;
      }
    }
    QVERIFY(lib);
    auto* button = qobject_cast<QToolButton*>(bar->widgetForAction(lib));
    QVERIFY(button);
    QCOMPARE(button->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
    QCOMPARE(lib->toolTip(), QStringLiteral("Back to the library (Esc)"));
    QVERIFY(lib->shortcuts().contains(QKeySequence(Qt::Key_Escape)));
    QVERIFY(lib->shortcuts().contains(QKeySequence(Qt::ALT | Qt::Key_Left)));

    QSignalSpy back(&w, &PdfReaderWidget::backRequested);
    // With a selection, the first Esc clears it and stays; the second goes back.
    const QRectF r = w.view()->pageRect(0);
    QWidget* vp = w.view()->viewport();
    const QPoint a = (r.topLeft() + QPointF(5, 5)).toPoint();
    const QPoint b = (r.topLeft() + QPointF(r.width() - 5, r.height() * 0.6)).toPoint();
    QTest::mousePress(vp, Qt::LeftButton, {}, a);
    QMouseEvent move(QEvent::MouseMove, QPointF(b), vp->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, {});
    QApplication::sendEvent(vp, &move);
    QTest::mouseRelease(vp, Qt::LeftButton, {}, b);
    QVERIFY(!w.view()->selectedText().isEmpty());
    w.activateWindow();
    vp->setFocus();
    QTest::keyClick(vp, Qt::Key_Escape);
    QVERIFY(w.view()->selectedText().isEmpty());
    QCOMPARE(back.count(), 0);
    QTest::keyClick(vp, Qt::Key_Escape);
    QCOMPARE(back.count(), 1);
    // The button (and its Alt+Left / Esc shortcuts) run the same action: back when nothing is selected.
    lib->trigger();
    QCOMPARE(back.count(), 2);
  }

  void selectionCopiesText() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    const QRectF r = w.view()->pageRect(0);
    const QPoint a = (r.topLeft() + QPointF(5, 5)).toPoint();
    const QPoint b = (r.topLeft() + QPointF(r.width() - 5, r.height() * 0.6)).toPoint();
    QWidget* vp = w.view()->viewport();
    QTest::mousePress(vp, Qt::LeftButton, {}, a);
    QMouseEvent move(QEvent::MouseMove, QPointF(b), vp->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, {});
    QApplication::sendEvent(vp, &move);
    QTest::mouseRelease(vp, Qt::LeftButton, {}, b);
    QVERIFY2(w.view()->selectedText().contains(QStringLiteral("Searchword")), qPrintable(w.view()->selectedText()));
    QVERIFY(!w.view()->selectedText().contains(QLatin1Char('\r')));
    w.copySelection();
    QCOMPARE(QApplication::clipboard()->text(), w.view()->selectedText());
  }

  void bookmarkToggles() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 600);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    w.goToPage(2);
    QVERIFY(!w.currentPageBookmarked());
    w.toggleBookmark();
    QVERIFY(w.currentPageBookmarked());
    const QList<Bookmark> bms = lib_->pdfBookmarks(id_);
    QCOMPARE(bms.size(), 1);
    QCOMPARE(bms.first().spineHref, pdfPageHref(2));
    QCOMPARE(bms.first().label, QStringLiteral("Page 3"));
    w.toggleBookmark();
    QVERIFY(!w.currentPageBookmarked());
    QCOMPARE(lib_->pdfBookmarks(id_).size(), 0);
  }

  void nightThemeKeepsThePageColours() {
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    const QRectF r = w.view()->pageRect(0);
    const QPoint inPage = (r.topLeft() + QPointF(8, 8)).toPoint();  // the white page margin
    const QPoint outside(2, w.view()->viewport()->height() / 2);
    for (const char* theme : {"light", "sepia", "dark", "zterminal"}) {
      w.setThemeId(QString::fromLatin1(theme));
      QApplication::processEvents();
      const QImage img = grabView(w);
      const QPoint px = inPage * img.devicePixelRatio();
      QCOMPARE(QColor(img.pixel(px)), QColor(Qt::white));
      QCOMPARE(QColor(img.pixel(outside * img.devicePixelRatio())), pdfTokens(QString::fromLatin1(theme)).surround);
    }
  }

  void refusesABookWithoutAPdf() {
    const QString epub = zreader::testing::writeSimpleEpub(dir_.path(), QStringLiteral("e.epub"), QStringLiteral("Only ePub"),
                                                           QStringLiteral("A"), {QStringLiteral("text")});
    const ImportResult r = lib_->importBook(epub);
    QVERIFY(r.ok());
    PdfReaderWidget w(lib_.get());
    QString err;
    QVERIFY(!w.openBook(r.bookId, &err));
    QVERIFY(!err.isEmpty());
    QVERIFY(!w.hasBook());
  }

  // ---- highlights and notes (0.5.0) ----
 private:
  // Drags over the first line of text on page 1.
  static void selectFirstLine(PdfReaderWidget& w) {
    PdfPageView* v = w.view();
    v->goToPage(0);
    auto book = PdfBook::open(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
    const PdfPageText page = book->anchorText(0);
    const qsizetype nl = page.text.indexOf(QLatin1Char('\n'));
    const QRectF line = book->document()
                            ->getSelectionAtIndex(0, 0, page.toRawEnd(nl < 0 ? page.text.size() : nl))
                            .boundingRectangle();
    const double s = v->pageRect(0).width() / book->pageSize(0).width();
    const QPointF origin = v->pageRect(0).topLeft() -
                           QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value());
    const QPoint from = (origin + QPointF(line.left() + 1, line.center().y()) * s).toPoint();
    const QPoint to = (origin + QPointF(line.right() - 1, line.center().y()) * s).toPoint();
    QTest::mousePress(v->viewport(), Qt::LeftButton, {}, from);
    QTest::mouseRelease(v->viewport(), Qt::LeftButton, {}, to);
  }
  static QPoint markCentre(PdfReaderWidget& w, qint64 id) {
    PdfPageView* v = w.view();
    auto book = PdfBook::open(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
    const double s = v->pageRect(0).width() / book->pageSize(0).width();
    const QPointF c = v->markPolygons(id).value(0).boundingRect().center() * s + v->pageRect(0).topLeft();
    return (c - QPointF(v->horizontalScrollBar()->value(), v->verticalScrollBar()->value())).toPoint();
  }
  void clearAnnotations() {
    for (const Annotation& a : lib_->pdfAnnotations(id_)) {
      lib_->removeAnnotation(a.id);
    }
  }

 private slots:
  void highlightIsSavedDrawnAndReloaded() {
    clearAnnotations();
    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    QCOMPARE(w.highlightSelection(), 0);  // nothing selected
    selectFirstLine(w);
    const QString selected = w.view()->selectedText().simplified();
    QVERIFY(!selected.isEmpty());
    w.view()->clearSelection();
    const QImage plain = grabView(w);
    selectFirstLine(w);
    const qint64 id = w.highlightSelection(QStringLiteral("green"));
    QVERIFY(id > 0);
    QVERIFY(w.view()->selectedText().isEmpty());
    const auto a = lib_->annotation(id);
    QVERIFY(a);
    QCOMPARE(a->spineHref, pdfPageHref(0));
    QCOMPARE(a->quote.simplified(), selected);
    QCOMPARE(a->color, QStringLiteral("green"));
    QVERIFY(!a->quote.contains(QLatin1Char('\r')));
    QVERIFY(grabView(w) != plain);
    QCOMPARE(w.view()->markAt(markCentre(w, id)), id);
    QCOMPARE(w.highlightList()->count(), 1);
    // The ePub side of the library does not see it.
    QVERIFY(lib_->annotations(id_).isEmpty());
    // The same passage again changes the colour instead of adding a second one.
    selectFirstLine(w);
    QCOMPARE(w.highlightSelection(QStringLiteral("pink"), QStringLiteral("remember this")), id);
    QCOMPARE(lib_->pdfAnnotations(id_).size(), 1);
    w.closeBook();
    QVERIFY(w.openBook(id_));
    w.view()->goToPage(0);
    QCOMPARE(w.highlightList()->count(), 1);
    QVERIFY(w.highlightList()->item(0)->text().contains(QStringLiteral("remember this")));
    QCOMPARE(w.view()->markAt(markCentre(w, id)), id);

    std::unique_ptr<QMenu> menu(w.buildContextMenu(markCentre(w, id)));
    QStringList entries;
    for (const QAction* act : menu->actions()) {
      entries << act->text();
    }
    QCOMPARE(entries, QStringList({QStringLiteral("Edit note…"), QStringLiteral("Colour"),
                                   QStringLiteral("Remove highlight")}));
    w.setAnnotationColor(id, QStringLiteral("blue"));
    QCOMPARE(lib_->annotation(id)->color, QStringLiteral("blue"));
    QCOMPARE(lib_->annotation(id)->note, QStringLiteral("remember this"));

    const QString md = exportBookAnnotations(*lib_, id_, ExportFormat::Markdown);
    QVERIFY2(md.contains(QStringLiteral("## Page 1\n")), qPrintable(md));
    QVERIFY(md.contains(QStringLiteral("remember this")));

    w.removeAnnotation(id);
    QCOMPARE(w.highlightList()->count(), 0);
    QCOMPARE(w.view()->markAt(QPoint(5, 5)), 0);
  }

  void staleOffsetsAreFoundAgainAndLostPassagesStayListed() {
    clearAnnotations();
    auto book = PdfBook::open(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
    const PdfPageText page = book->anchorText(1);
    const TextAnchor real = makeAnchor(page.text, 4, 14);
    Annotation a;
    a.bookId = id_;
    a.spineHref = pdfPageHref(1);
    a.spineIndex = 1;
    a.start = 0;  // wrong on purpose
    a.end = 10;
    a.quote = real.quote;
    a.prefix = real.prefix;
    a.suffix = real.suffix;
    const qint64 moved = lib_->addAnnotation(a);
    a.quote = QStringLiteral("not on this page");
    const qint64 lost = lib_->addAnnotation(a);
    QVERIFY(moved > 0 && lost > 0);

    PdfReaderWidget w(lib_.get());
    w.resize(900, 700);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    QVERIFY(w.openBook(id_));
    QCOMPARE(lib_->annotation(moved)->start, qint64(4));
    QCOMPARE(lib_->annotation(moved)->end, qint64(14));
    QVERIFY(!w.view()->markPolygons(moved).isEmpty());
    QVERIFY(w.view()->markPolygons(lost).isEmpty());
    QCOMPARE(w.highlightList()->count(), 2);
    QStringList lines{w.highlightList()->item(0)->text(), w.highlightList()->item(1)->text()};
    QCOMPARE(lines.filter(QStringLiteral("no longer in the text")).size(), 1);
    w.showAnnotation(moved);
    QCOMPARE(w.view()->currentPage() <= 1, true);
    clearAnnotations();
  }
};

QTEST_MAIN(TstPdfReader)
#include "tst_pdf_reader.moc"
