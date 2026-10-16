// Screenshots of the Shelf view (the Long Room look), driven through the real MainWindow with a throwaway data dir
// (never the real library):
//
//   zreader_shelf_shots OUTDIR [--real FILE]...
//
// Run only through ~/bin/zr-headless. In order: the empty state (the Atlas statue, "No books yet") in every theme; the
// --real books (for example the NAS samples) alone in all four themes; synthetic books (several series, every reading
// state) added for the busier shots; the hover pull-out with its card and a multi-selection in every theme; a big
// library with a click on a row letter (before and after); and a wide window of three bays with the statue.
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "ShelfView.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QRandomGenerator>
#include <QScreen>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString out;

void save(const QPixmap& pm, const QString& file) {
  pm.save(QDir(out).filePath(file));
  std::printf("saved %s (%dx%d)\n", qPrintable(file), pm.width(), pm.height());
}
}  // namespace

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
  QStringList real;
  for (int i = 2; i < argc; ++i) {
    if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--real") && i + 1 < argc) {
      real << QString::fromLocal8Bit(argv[++i]);
    }
  }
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
  win.resize(1280, 800);
  win.show();
  win.shelfAction()->trigger();
  QTest::qWait(300);

  const QStringList themes = {QStringLiteral("light"), QStringLiteral("sepia"), QStringLiteral("dark"),
                              QStringLiteral("zterminal")};
  auto shotAll = [&](const QString& prefix) {
    for (const QString& theme : themes) {
      win.setThemeId(theme);
      QTest::qWait(250);
      save(win.grab(), QStringLiteral("%1-%2.png").arg(prefix, theme));
    }
  };
  // the empty library: an empty wall, "No books yet", and the Atlas statue (not in zterminal)
  shotAll(QStringLiteral("shelf-empty"));
  win.setThemeId(QStringLiteral("light"));

  for (const QString& f : std::as_const(real)) {
    win.library()->importBook(f);
  }
  win.libraryWidget()->reload();
  emit win.libraryWidget()->libraryEdited();  // refreshes the book count in the status bar
  std::printf("imported %d real book(s)\n", int(win.library()->bookCount()));
  if (!real.isEmpty()) {
    shotAll(QStringLiteral("shelf-nas"));
  }

  // ---- synthetic books ----
  const QString src = data.filePath(QStringLiteral("src"));
  QDir().mkpath(src);
  const QList<QPair<QString, QString>> titles = {
      {"Moby Dick", "Herman Melville"}, {"The Secret Garden", "Frances Hodgson Burnett"},
      {"Beyond Good and Evil", "Friedrich Nietzsche"}, {"The Old Man and the Sea", "Ernest Hemingway"},
      {"The Republic", "Plato"}, {"Silas Marner", "George Eliot"}, {"Jane Eyre", "Jane Austen"},
      {"The Red Badge of Courage", "Stephen Crane"}, {"Walden", "Henry David Thoreau"}, {"Jane Eyre", "Charlotte Bronte"},
      {"The Great Gatsby", "F. Scott Fitzgerald"}, {"The Odyssey", "Homer"}, {"Anna Karenina", "Leo Tolstoy"},
      {"Crime and Punishment", "Fyodor Dostoevsky"}, {"Leaves of Grass", "Walt Whitman"},
      {"The Call of the Wild", "Jack London"}, {"War and Peace", "Leo Tolstoy"},
      {"The Wind in the Willows", "Kenneth Grahame"}, {"Persuasion", "Jane Austen"},
      {"The Picture of Dorian Gray", "Oscar Wilde"}, {"Uncle Tom's Cabin", "Harriet Beecher Stowe"},
      {"Robinson Crusoe", "Daniel Defoe"}, {"The Last of the Mohicans", "James Fenimore Cooper"},
      {"Dr. Jekyll and Mr. Hyde", "Robert Louis Stevenson"}, {"A Book Without an Author", ""},
      {"A Remarkably Long Title That Needs To Be Wrapped Over Two Lines", "Ada Writer"}};
  QStringList files;
  int n = 0;
  for (const auto& [title, author] : titles) {
    files << writeSimpleEpub(src, QStringLiteral("syn%1.epub").arg(n++), title, author,
                             {QStringLiteral("Text of %1, with the marmot.").arg(title)}, false);
  }
  for (int i : {3, 1, 4, 2}) {  // a series, imported out of order
    files << writeSimpleEpub(src, QStringLiteral("syn%1.epub").arg(n++), QStringLiteral("Marmot Chronicle %1").arg(i),
                             QStringLiteral("Bob Naturalist"), {QStringLiteral("Marmot number %1.").arg(i)}, false,
                             QStringLiteral("<meta name=\"calibre:series\" content=\"The Marmot Chronicles\"/>"
                                            "<meta name=\"calibre:series_index\" content=\"%1\"/>").arg(i));
  }
  for (const QString& f : std::as_const(files)) {
    win.library()->importBook(f);
  }
  QRandomGenerator rng(2026);
  const QList<BookRecord> all = win.library()->listBooks();
  int k = 0;
  for (const BookRecord& b : all) {
    if (b.filePath.contains(QLatin1String("syn")) || b.title.startsWith(QLatin1String("Marmot"))) {
      win.library()->setWordCount(b.id, 12000 + qint64(rng.bounded(260000)));
    }
    ReadingState st;
    st.bookId = b.id;
    st.spineHref = QStringLiteral("x");
    switch (k++ % 7) {
      case 1:
        st.progress = 0.22;
        break;
      case 2:
        st.progress = 0.58;
        break;
      case 3:
        st.progress = 0.9;
        break;
      case 4:
        st.finished = true;
        st.progress = 1.0;
        break;
      default:
        continue;
    }
    win.library()->saveReadingState(st);
  }
  win.libraryWidget()->reload();
  emit win.libraryWidget()->libraryEdited();
  QTest::qWait(200);
  std::printf("library now has %d book(s)\n", int(win.library()->bookCount()));
  shotAll(QStringLiteral("shelf-mixed"));

  // ---- hover pull-out with its tooltip, multi-selection ----
  SpineShelfView* view = win.libraryWidget()->spineShelfView();
  for (const QString& theme : themes) {
    win.setThemeId(theme);
    win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::Shelf);
    QTest::qWait(250);
    BookListModel* m = view->bookModel();
    int target = -1;
    for (int r = 0; r < m->bookCount(); ++r) {
      if (m->books()[r].title == QLatin1String("Jane Eyre")) {
        target = r;
      }
    }
    if (target < 0) {
      target = std::min(6, m->bookCount() - 1);
    }
    view->setHoveredRow(target);
    view->finishHoverAnimation();
    const QRect r = view->spineRect(target);
    view->showTipFor(target, view->viewport()->mapToGlobal(r.center()));
    QTest::qWait(250);
    // The card is a window of its own: grab it and draw it over a grab of the main window.
    QPixmap shot = win.grab();
    if (QWidget* card = view->tipCard(); card && card->isVisible()) {
      QPainter p(&shot);
      p.drawPixmap(card->pos() - win.pos(), card->grab());
      std::printf("card at %d,%d\n", card->x(), card->y());
    }
    save(shot, QStringLiteral("shelf-hover-%1.png").arg(theme));
    view->hideTip();
    view->setHoveredRow(-1);

    QItemSelection sel;
    for (int r2 : {2, 3, 4, 9, 14}) {
      if (r2 < m->bookCount()) {
        const int pos = view->positionOfRow(r2);
        Q_UNUSED(pos);
        sel.select(m->index(r2, 0), m->index(r2, 0));
      }
    }
    view->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
    view->selectionModel()->setCurrentIndex(m->index(3, 0), QItemSelectionModel::NoUpdate);
    QTest::qWait(150);
    save(win.grab(), QStringLiteral("shelf-multiselect-%1.png").arg(theme));
    view->clearSelection();
  }

  // ---- a big library, and a click on a row letter ----
  {
    const QStringList words = {"Garden", "Lantern", "Harbour", "Orchard", "Winter", "Compass", "Meridian", "Archive",
                               "Almanac", "Foundry", "Cartography", "Tides", "Ledger", "Thistle", "Quarry", "Signal"};
    QStringList more;
    QRandomGenerator g(77);
    for (int i = 0; i < 190; ++i) {
      const QString title = QStringLiteral("The %1 of %2").arg(words[g.bounded(words.size())], words[g.bounded(words.size())]);
      more << writeSimpleEpub(src, QStringLiteral("big%1.epub").arg(i), title,
                              QStringLiteral("Author %1").arg(g.bounded(40)), {QStringLiteral("Text %1 %2.").arg(title).arg(i)}, false);
    }
    for (const QString& f : std::as_const(more)) {
      win.library()->importBook(f);
    }
    for (const BookRecord& b : win.library()->listBooks()) {
      if (b.filePath.contains(QLatin1String("big"))) {
        win.library()->setWordCount(b.id, 9000 + qint64(rng.bounded(300000)));
      }
    }
    win.libraryWidget()->reload();
    emit win.libraryWidget()->libraryEdited();
    QTest::qWait(300);
    std::printf("big library: %d book(s), %d bay(s), %d shelf rows\n", int(win.library()->bookCount()), view->bayCount(),
                view->layout().lineCount);
    for (const QString& theme : {QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("zterminal")}) {
      win.setThemeId(theme);
      win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::Shelf);
      QTest::qWait(250);
      view->verticalScrollBar()->setValue(0);
      QTest::qWait(150);
      save(win.grab(), QStringLiteral("shelf-big-%1.png").arg(theme));
      // click the letter of a shelf in the second section
      const int line = std::min(view->layout().lineCount - 1, view->layout().wall.sectionRows + 1);
      const QRect lr = view->letterRect(0, line);
      std::printf("letter '%s' (line %d) at y=%d\n", qPrintable(view->layout().letterOfLine(line)), line, lr.y());
      const int target = view->layout().rowTop(line);
      view->verticalScrollBar()->setValue(std::max(0, target - 2 * view->layout().rowHeight));
      QTest::qWait(150);
      save(win.grab(), QStringLiteral("shelf-letter-before-%1.png").arg(theme));
      QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->letterRect(0, line).center());
      QTest::qWait(200);
      std::printf("after the click: scroll %d (shelf top %d)\n", view->verticalScrollBar()->value(), target);
      save(win.grab(), QStringLiteral("shelf-letter-after-%1.png").arg(theme));
      view->verticalScrollBar()->setValue(0);
    }
  }

  // ---- a wide window: three bays, and the Atlas statue at the end of the bottom shelf ----
  win.setThemeId(QStringLiteral("light"));
  win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::Shelf);
  win.resize(1920, 940);
  QTest::qWait(400);
  for (const QString& theme : {QStringLiteral("light"), QStringLiteral("dark")}) {
    win.setThemeId(theme);
    QTest::qWait(250);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
    QTest::qWait(200);
    std::printf("wide: %d bays, prop at %d,%d\n", view->bayCount(), view->propRect().x(), view->propRect().y());
    save(win.grab(), QStringLiteral("shelf-wide-atlas-%1.png").arg(theme));
    view->verticalScrollBar()->setValue(0);
    QTest::qWait(150);
    save(win.grab(), QStringLiteral("shelf-wide-top-%1.png").arg(theme));
  }
  return 0;
}
