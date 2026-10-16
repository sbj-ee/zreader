// Saves screenshots of highlights, notes and bookmarks: highlight colours in every theme, the highlights panel,
// the bookmarks panel, the note editor, the right-click menus, the Reader and Library menus, the library-wide
// window, highlights around sub/superscripts and an equation, paged mode, and an exported Markdown sample.
// Manual tool; run under xvfb:
//
//   zreader_annotation_shots OUTDIR      (data dir: a fresh temp dir; never the real library)
#include "AnnotationExport.hpp"
#include "AnnotationsDialog.hpp"
#include "Anchor.hpp"
#include "AppIcon.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "MainWindow.hpp"
#include "NoteDialog.hpp"
#include "ReaderTheme.hpp"
#include "ReaderWidget.hpp"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QWebEngineView>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QScreen>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>

#include <algorithm>
#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString out;
int failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++failures;
  }
}
bool waitFor(const std::function<bool()>& cond, int timeoutMs = 30000) {
  QElapsedTimer t;
  t.start();
  while (!cond() && t.elapsed() < timeoutMs) {
    QTest::qWait(25);
  }
  return cond();
}
QString plain(QString s) { return s.remove(QLatin1Char('&')); }
QAction* findAction(const QMenu* m, const QString& text) {
  for (QAction* a : m->actions()) {
    if (plain(a->text()) == text) {
      return a;
    }
  }
  return nullptr;
}

// The window as the screen shows it (QtWebEngine content is not part of QWidget::grab()).
QPixmap snapWindow(QMainWindow& win) {
  QTest::qWait(350);
  QPixmap pm;
  if (QScreen* s = win.screen()) {
    pm = s->grabWindow(win.winId());
  }
  if (pm.isNull()) {
    pm = win.grab();
  }
  return pm;
}
void save(const QPixmap& pm, const QString& file) {
  pm.save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
}
// A dialog as a pixmap (shown only for the grab: with no window manager here it would sit over the window).
QPixmap dialogShot(QDialog& d) {
  d.show();
  QTest::qWait(350);
  const QPixmap pm = d.grab();
  d.hide();
  QTest::qWait(200);
  return pm;
}
void overlayPixmap(QPixmap& base, const QPixmap& shot, const QPoint& pos) {
  QPainter p(&base);
  p.drawPixmap(pos, shot);
  p.setPen(QColor(0, 0, 0, 100));
  p.drawRect(QRect(pos, shot.size() / shot.devicePixelRatio()).adjusted(0, 0, -1, -1));
}
void overlay(QPixmap& base, QWidget* w, const QPoint& pos) {
  w->ensurePolished();
  if (qobject_cast<QMenu*>(w)) {
    w->resize(w->sizeHint());
  }
  QPainter p(&base);
  const QPixmap shot = w->grab();
  p.drawPixmap(pos, shot);
  p.setPen(QColor(0, 0, 0, 100));
  p.drawRect(QRect(pos, shot.size() / shot.devicePixelRatio()).adjusted(0, 0, -1, -1));
}

QByteArray xhtml(const QString& title, const QString& body) {
  return QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<html xmlns=\"http://www.w3.org/1999/xhtml\">"
                        "<head><title>%1</title></head><body>%2</body></html>")
      .arg(title, body)
      .toUtf8();
}

QString makeBook(const QString& dir) {
  ZipBuilder z;
  z.add(QStringLiteral("META-INF/container.xml"),
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>");
  z.add(QStringLiteral("OEBPS/content.opf"),
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">orchard-notebook</dc:identifier>"
        "<dc:title>The Orchard Notebook</dc:title><dc:creator>Ada Writer</dc:creator><dc:language>en</dc:language></metadata>"
        "<manifest><item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>"
        "<item id=\"c1\" href=\"c1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"c2.xhtml\" media-type=\"application/xhtml+xml\" properties=\"mathml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine></package>");
  z.add(QStringLiteral("OEBPS/nav.xhtml"),
        "<?xml version=\"1.0\" encoding=\"utf-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">"
        "<head><title>Contents</title></head><body><nav epub:type=\"toc\"><ol><li><a href=\"c1.xhtml\">A Walk in the Orchard</a></li>"
        "<li><a href=\"c2.xhtml\">Notes on Measurement</a></li></ol></nav></body></html>");
  z.add(QStringLiteral("OEBPS/c1.xhtml"),
        xhtml(QStringLiteral("A Walk in the Orchard"),
              QStringLiteral(
                  "<h1>A Walk in the Orchard</h1>"
                  "<p>The orchard lay behind the house, a long slope of apple trees planted by someone who had since forgotten "
                  "their names. In October the grass was wet to the knee, and the air smelled of cider and woodsmoke.</p>"
                  "<p>My grandfather kept a notebook in the pocket of his coat. Every morning he wrote down the weather, the "
                  "number of windfalls under each tree, and whatever else seemed worth remembering. <em>Nothing is too small "
                  "to be written down</em>, he used to say, <em>because small things are what we lose first.</em></p>"
                  "<p>I found the notebooks years later, tied with string in a biscuit tin. The handwriting leaned a little more "
                  "with each year, as if the pages were a hill he was slowly climbing.</p>"
                  "<p>On the last page of the oldest one he had drawn a map of the orchard, with every tree numbered. Tree "
                  "twelve, the crooked one by the gate, had a star beside it and the single word <strong>sweetest</strong>.</p>"
                  "<p>The cellar still held a few of his jars. Water boils at 100&#160;&#176;C, he had noted on the lid of one, "
                  "and sugar dissolves faster in H<sub>2</sub>O than in anything else we own; the sixth jar, "
                  "labelled 10<sup>3</sup> mg, was plum jam.</p>"
                  "<p>We ate the apples that autumn and said very little. It felt like the right way to read him.</p>")));
  z.add(QStringLiteral("OEBPS/c2.xhtml"),
        xhtml(QStringLiteral("Notes on Measurement"),
              QStringLiteral(
                  "<h1>Notes on Measurement</h1>"
                  "<p>He measured the trees with a length of knotted rope, and later with a surveyor's tape. For a trunk of "
                  "radius <math xmlns=\"http://www.w3.org/1998/Math/MathML\"><mi>r</mi></math> the girth is "
                  "<math xmlns=\"http://www.w3.org/1998/Math/MathML\"><mi>C</mi><mo>=</mo><mn>2</mn><mi>&#960;</mi><mi>r</mi></math>, "
                  "and from that he estimated the age of each tree to within a few years.</p>"
                  "<p>The yield he recorded in kilograms. A good year gave about 4.5&#215;10<sup>2</sup> kg from the whole slope, "
                  "and the quadratic fit he sketched in the margin read "
                  "<math xmlns=\"http://www.w3.org/1998/Math/MathML\"><mi>y</mi><mo>=</mo><msup><mi>x</mi><mn>2</mn></msup>"
                  "<mo>+</mo><mn>3</mn><mi>x</mi></math> over the first five seasons.</p>"
                  "<p>Whatever the equation said, the real measure was the taste of the fruit in the last week of September.</p>")));
  const QString path = QDir(dir).filePath(QStringLiteral("orchard.epub"));
  z.write(path);
  return path;
}

ReaderWidget* gReader = nullptr;

QVariant evalSync(const QString& js) {
  QVariant r;
  bool done = false;
  gReader->evaluate(js, [&](const QVariant& v) {
    r = v;
    done = true;
  });
  waitFor([&] { return done; }, 10000);
  return r;
}
QString chapterText() { return evalSync(QStringLiteral("window.__zr.text()")).toString(); }

// Selects the first occurrence of `needle` in the chapter and highlights it. Returns the annotation id.
qint64 highlight(const QString& needle, const QString& color, const QString& note = {}) {
  const QString text = chapterText();
  const qint64 s = text.indexOf(needle);
  if (s < 0) {
    std::printf("FAIL passage not found: %s\n", qPrintable(needle));
    ++failures;
    return 0;
  }
  evalSync(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(s).arg(s + needle.size()));
  qint64 id = -1;
  gReader->highlightSelection(color, note, [&](qint64 i) { id = i; });
  waitFor([&] { return id >= 0; }, 10000);
  QTest::qWait(500);
  return id;
}
void select(const QString& needle) {
  const QString text = chapterText();
  const qint64 s = text.indexOf(needle);
  evalSync(QStringLiteral("window.__zr.selectRange(%1, %2)").arg(s).arg(s + needle.size()));
  QTest::qWait(250);
}
// Page coordinates (view widget coordinates) of the start of `needle`.
QPoint pointOf(const QString& needle) {
  const QString text = chapterText();
  const qint64 s = text.indexOf(needle);
  const QString js = QStringLiteral(
      "(function(){window.__zr.selectRange(%1,%2);var g=getSelection().getRangeAt(0);"
      "g.startContainer.parentElement.scrollIntoView({block:'center'});var r=g.getClientRects()[0];"
      "return JSON.stringify({x:r.left+8,y:r.top+r.height/2});})()").arg(s).arg(s + needle.size());
  const QJsonObject o = QJsonDocument::fromJson(evalSync(js).toString().toUtf8()).object();
  return QPoint(int(o.value(QStringLiteral("x")).toDouble()), int(o.value(QStringLiteral("y")).toDouble()));
}
QVariantMap contextInfoAt(const QPoint& p) {
  const QString js = QStringLiteral("JSON.stringify(window.__zr.contextInfo(%1, %2))").arg(p.x()).arg(p.y());
  return QJsonDocument::fromJson(evalSync(js).toString().toUtf8()).object().toVariantMap();
}
}  // namespace

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  QApplication::setWindowIcon(appIcon());
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
  QDir().mkpath(out);
  QTemporaryDir data;
  qputenv("ZREADER_DATA_DIR", data.path().toUtf8());
  qputenv("ZREADER_NO_DIALOGS", "1");

  MainWindow::Options opts;
  opts.startScanner = false;
  MainWindow win(opts);
  if (!win.libraryOpened()) {
    std::printf("FAIL library\n");
    return 1;
  }
  win.resize(1180, 760);
  win.show();
  (void)QTest::qWaitForWindowExposed(&win);
  gReader = win.reader();
  Library* lib = win.library();

  const QString src = data.filePath(QStringLiteral("src"));
  QDir().mkpath(src);
  const QString orchardPath = makeBook(src);
  const QString marmotPath = writeSimpleEpub(
      src, QStringLiteral("marmots.epub"), QStringLiteral("Field Notes on Marmots"), QStringLiteral("Bob Naturalist"),
      {QStringLiteral("Marmots whistle to warn the colony, and the whistle carries across the whole valley."),
       QStringLiteral("In late summer they are fat and slow, and easy to watch from a distance of fifty metres.")});
  win.importPaths({orchardPath, marmotPath});
  win.service()->waitForIdle();
  qint64 orchard = -1, marmots = -1;
  for (const BookRecord& b : lib->listBooks()) {
    (b.title == QStringLiteral("The Orchard Notebook") ? orchard : marmots) = b.id;
  }
  check(orchard > 0 && marmots > 0, "both books imported");

  // Another book's annotations, written straight into the library (for the library-wide window).
  {
    const auto rec = lib->book(marmots);
    auto epub = EpubBook::open(rec->filePath);
    const QString t = epub->chapterText(0);
    auto add = [&](const QString& needle, const QString& color, const QString& note) {
      const qint64 s = t.indexOf(needle);
      const TextAnchor a = makeAnchor(t, s, s + needle.size());
      Annotation an;
      an.bookId = marmots;
      an.spineHref = epub->spine().at(0).href;
      an.spineIndex = 0;
      an.start = a.start;
      an.end = a.end;
      an.quote = a.quote;
      an.prefix = a.prefix;
      an.suffix = a.suffix;
      an.color = color;
      an.note = note;
      lib->addAnnotation(an);
    };
    add(QStringLiteral("the whistle carries across the whole valley"), QStringLiteral("blue"),
        QStringLiteral("Check how far: the next paper says 1.5 km."));
    add(QStringLiteral("easy to watch from a distance of fifty metres"), QStringLiteral("green"), QString());
    Bookmark b;
    b.bookId = marmots;
    b.spineHref = epub->spine().at(0).href;
    b.charOffset = t.indexOf(QStringLiteral("In late summer"));
    b.snippet = QStringLiteral("In late summer they are fat and slow, and easy to watch…");
    b.label = QStringLiteral("Field Notes on Marmots · 60%");
    b.note = QStringLiteral("Good place to start the talk.");
    lib->addBookmark(b);
  }

  win.openBook(orchard);
  check(waitFor([&] { return !win.reader()->isLoading() && win.reader()->hasBook(); }, 60000), "book opened");
  QTest::qWait(1800);

  // ---- highlights in five colours (one with a note), on every theme ----
  const QString p1 = QStringLiteral("a long slope of apple trees planted by someone who had since forgotten their names");
  const QString p2 = QStringLiteral("Nothing is too small to be written down");
  const QString p3 = QStringLiteral("the handwriting leaned a little more with each year");
  const QString p4 = QStringLiteral("Tree twelve, the crooked one by the gate");
  const QString p5 = QStringLiteral("Water boils at 100 °C, he had noted on the lid of one, and sugar dissolves faster in H2O than in anything else we own");
  const qint64 yellow = highlight(p1, QStringLiteral("yellow"));
  const qint64 green = highlight(p2, QStringLiteral("green"), QStringLiteral("He said this to me twice. Use it as the epigraph."));
  const qint64 blue = highlight(QStringLiteral("I found the notebooks years later"), QStringLiteral("blue"));
  const qint64 pink = highlight(p4, QStringLiteral("pink"));
  const qint64 orange = highlight(p5, QStringLiteral("orange"), QStringLiteral("Sub- and superscripts inside a highlight: H2O, 10^3."));
  check(yellow > 0 && green > 0 && blue > 0 && pink > 0 && orange > 0, "five highlights made");
  (void)p3;
  win.reader()->bookmarkAction()->trigger();  // a bookmark at the top of the chapter
  QTest::qWait(500);
  for (const char* theme : {"light", "sepia", "dark", "zterminal"}) {
    win.setThemeId(QString::fromLatin1(theme));
    QTest::qWait(900);
    save(snapWindow(win), QStringLiteral("01-highlight-colors-%1.png").arg(QString::fromLatin1(theme)));
  }
  win.setThemeId(QStringLiteral("light"));
  QTest::qWait(700);

  // ---- panels ----
  win.reader()->showPanel(3);
  QTest::qWait(600);
  save(snapWindow(win), QStringLiteral("02-highlights-panel-light.png"));
  win.setThemeId(QStringLiteral("dark"));
  QTest::qWait(900);
  save(snapWindow(win), QStringLiteral("02-highlights-panel-dark.png"));
  win.setThemeId(QStringLiteral("light"));
  QTest::qWait(700);

  // A second bookmark, with a note, in the next chapter.
  win.reader()->nextChapter();
  QTest::qWait(2500);
  win.reader()->bookmarkAction()->trigger();
  QTest::qWait(600);
  for (const Bookmark& b : lib->bookmarks(orchard)) {
    if (b.spineHref.endsWith(QStringLiteral("c2.xhtml"))) {
      lib->updateBookmark(b.id, QStringLiteral("Girth and age of a tree"), QStringLiteral("Try this on the old pear."));
    }
  }
  win.reader()->refreshBookmarks();
  win.reader()->showPanel(1);
  QTest::qWait(600);
  save(snapWindow(win), QStringLiteral("03-bookmarks-panel.png"));
  // The menu entry now reads "Remove bookmark".
  check(win.reader()->bookmarkAction()->text() == QStringLiteral("Remove bookmark"), "bookmark entry toggles its wording");

  // ---- sub/sup and an equation ----
  win.reader()->showPanel(-1);
  check(waitFor([&] { return evalSync(QStringLiteral("window.__zr.mathState()")).toString().startsWith(QStringLiteral("ok")); }, 40000),
        "math typeset");
  QTest::qWait(500);
  highlight(QStringLiteral("For a trunk of radius r the girth is C=2πr, and from that he estimated the age of each tree"),
            QStringLiteral("yellow"), QStringLiteral("The highlight covers the sentence; the typeset equations are not tinted."));
  highlight(QStringLiteral("A good year gave about 4.5×102 kg from the whole slope"), QStringLiteral("green"));
  QTest::qWait(400);
  save(snapWindow(win), QStringLiteral("04-highlight-around-math-and-superscripts.png"));
  win.setThemeId(QStringLiteral("dark"));
  QTest::qWait(900);
  save(snapWindow(win), QStringLiteral("04-highlight-around-math-dark.png"));
  win.setThemeId(QStringLiteral("light"));
  QTest::qWait(600);

  // ---- note editor ----
  {
    NoteDialog dlg(QStringLiteral("Add note"),
                   QStringLiteral("Whatever the equation said, the real measure was the taste of the fruit in the last week of September."),
                   QStringLiteral("The book's thesis in one line. Compare with chapter 1."), QStringLiteral("pink"), &win);
    const QPixmap shot = dialogShot(dlg);
    QPixmap base = snapWindow(win);
    overlayPixmap(base, shot, QPoint((base.width() - dlg.width()) / 2, 170));
    save(base, QStringLiteral("05-note-editor.png"));
  }

  // ---- right-click menus ----
  win.reader()->previousChapter();
  QTest::qWait(2500);
  {
    const QPoint at = pointOf(QStringLiteral("We ate the apples that autumn"));
    select(QStringLiteral("We ate the apples that autumn and said very little"));
    const QVariantMap info = contextInfoAt(at);
    std::unique_ptr<QMenu> menu(win.reader()->contextMenuFor(info));
    check(menu->findChild<QMenu*>(QStringLiteral("ctxHighlightMenu")) != nullptr, "selection menu offers highlighting");
    QPixmap base = snapWindow(win);
    const QPoint viewTopLeft = win.reader()->webView()->mapTo(&win, QPoint(0, 0));
    menu->ensurePolished();
    QPoint pos = viewTopLeft + at + QPoint(0, 12);
    pos.setY(std::min(pos.y(), base.height() - menu->sizeHint().height() - 40));
    QMenu* sub = menu->findChild<QMenu*>(QStringLiteral("ctxHighlightMenu"));
    menu->setActiveAction(sub->menuAction());
    overlay(base, menu.get(), pos);
    sub->ensurePolished();
    sub->resize(sub->sizeHint());
    sub->setActiveAction(findAction(sub, QStringLiteral("Green")));
    overlay(base, sub, pos + QPoint(menu->width() - 2, menu->actionGeometry(sub->menuAction()).top()));
    save(base, QStringLiteral("06-context-menu-selection.png"));
  }
  {
    win.reader()->evaluate(QStringLiteral("window.__zr.clearSelection(); 1"), nullptr);
    QTest::qWait(200);
    const QPoint at = pointOf(QStringLiteral("Nothing is too small"));
    win.reader()->evaluate(QStringLiteral("window.__zr.clearSelection(); 1"), nullptr);
    QTest::qWait(200);
    const QVariantMap info = contextInfoAt(at);
    check(info.value(QStringLiteral("mark")).toLongLong() == green, "right click on a highlight finds it");
    std::unique_ptr<QMenu> menu(win.reader()->contextMenuFor(info));
    QPixmap base = snapWindow(win);
    const QPoint viewTopLeft = win.reader()->webView()->mapTo(&win, QPoint(0, 0));
    QMenu* sub = menu->findChild<QMenu*>(QStringLiteral("ctxColorMenu"));
    menu->setActiveAction(findAction(menu.get(), QStringLiteral("Edit note…")));
    overlay(base, menu.get(), viewTopLeft + at + QPoint(0, 12));
    save(base, QStringLiteral("07-context-menu-highlight.png"));
    (void)sub;
  }

  // ---- menus ----
  {
    QMenu* m = win.menu(QStringLiteral("readerMenu"));
    QPixmap base = snapWindow(win);
    const QRect tr = win.menuBar()->actionGeometry(m->menuAction());
    const QPoint at = win.menuBar()->mapTo(&win, tr.bottomLeft());
    QMenu* sub = win.reader()->highlightMenu();
    m->ensurePolished();
    m->resize(m->sizeHint());
    m->setActiveAction(sub->menuAction());
    overlay(base, m, at);
    sub->ensurePolished();
    sub->resize(sub->sizeHint());
    sub->setActiveAction(findAction(sub, QStringLiteral("Pink")));
    overlay(base, sub, at + QPoint(m->width() - 2, m->actionGeometry(sub->menuAction()).top()));
    QPainter p(&base);
    p.setPen(QPen(QColor(0x2b, 0x7f, 0xd6), 2));
    p.drawRect(QRect(win.menuBar()->mapTo(&win, tr.topLeft()), tr.size()));
    p.end();
    save(base, QStringLiteral("08-reader-menu-highlight.png"));
  }
  {
    QMenu* m = win.menu(QStringLiteral("libraryMenu"));
    QPixmap base = snapWindow(win);
    const QRect tr = win.menuBar()->actionGeometry(m->menuAction());
    const QPoint at = win.menuBar()->mapTo(&win, tr.bottomLeft());
    m->ensurePolished();
    m->resize(m->sizeHint());
    m->setActiveAction(win.annotationsAction());
    overlay(base, m, at);
    QPainter p(&base);
    p.setPen(QPen(QColor(0x2b, 0x7f, 0xd6), 2));
    p.drawRect(QRect(win.menuBar()->mapTo(&win, tr.topLeft()), tr.size()));
    p.end();
    save(base, QStringLiteral("09-library-menu-bookmarks-and-notes.png"));
  }

  // ---- the library-wide window ----
  {
    AnnotationsDialog dlg(lib, readerThemeById(QStringLiteral("light")), &win);
    dlg.resize(780, 560);
    auto put = [&](const QString& file) {
      const QPixmap shot = dialogShot(dlg);
      QPixmap base = snapWindow(win);
      overlayPixmap(base, shot, QPoint((base.width() - dlg.width()) / 2, 90));
      save(base, file);
    };
    dlg.tabs()->setCurrentIndex(AnnotationsDialog::Highlights);
    dlg.highlightList()->setCurrentRow(1);
    put(QStringLiteral("10-all-books-highlights.png"));
    dlg.tabs()->setCurrentIndex(AnnotationsDialog::Bookmarks);
    dlg.bookmarkList()->setCurrentRow(0);
    put(QStringLiteral("11-all-books-bookmarks.png"));
    dlg.tabs()->setCurrentIndex(AnnotationsDialog::Highlights);
    dlg.filterEdit()->setText(QStringLiteral("whistle"));
    put(QStringLiteral("12-all-books-filtered-by-note.png"));
  }

  // ---- paged mode keeps the highlights ----
  {
    ReaderSettings s = win.readerSettings();
    s.paged = true;
    win.applyReaderSettings(s);
    QTest::qWait(1500);
    win.reader()->showPanel(-1);
    save(snapWindow(win), QStringLiteral("13-highlights-paged-mode.png"));
    s.paged = false;
    win.applyReaderSettings(s);
    QTest::qWait(1000);
  }

  // ---- export ----
  {
    const QString md = QDir(out).filePath(QStringLiteral("export-sample.md"));
    QString err;
    check(win.reader()->exportAnnotationsTo(md, &err), "markdown export written");
    check(win.reader()->exportAnnotationsTo(QDir(out).filePath(QStringLiteral("export-sample.html")), &err), "html export written");
    QFile f(md);
    f.open(QIODevice::ReadOnly);
    QPlainTextEdit view;
    QFont mono(QStringLiteral("DejaVu Sans Mono"), 10);
    view.setFont(mono);
    view.setReadOnly(true);
    view.setLineWrapMode(QPlainTextEdit::WidgetWidth);
    view.setPlainText(QString::fromUtf8(f.readAll()));
    view.resize(900, 960);
    view.show();
    QTest::qWait(300);
    save(view.grab(), QStringLiteral("14-exported-markdown.png"));
  }
  std::printf("%s\n", failures ? "SOME CHECKS FAILED" : "all checks passed");
  return failures ? 1 : 0;
}
