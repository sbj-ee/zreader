// Screenshots of the Shelf view, driven through the real MainWindow with a throwaway data dir (never the real
// library):
//
//   zreader_shelf_shots OUTDIR [--real FILE]...
//
// Run under xvfb-run. The --real books (for example the NAS samples) are imported first and shot alone in all four
// themes; then synthetic books (several series, every reading state) join them for the busier shots, the hover
// pull-out with its tooltip, and a multi-selection.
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
#include <QRandomGenerator>
#include <QScreen>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>
#include <QToolTip>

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
  for (const QString& theme : {QStringLiteral("light"), QStringLiteral("zterminal")}) {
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
    const QPoint global = view->viewport()->mapToGlobal(r.center());
    QToolTip::showText(global, view->toolTipFor(target), view->viewport(), r);
    QTest::qWait(200);
    // The tooltip is a top-level window: grab it and draw it over a grab of the main window.
    QPixmap shot = win.grab();
    for (QWidget* w : QApplication::topLevelWidgets()) {
      if (w->isVisible() && QLatin1String(w->metaObject()->className()) == QLatin1String("QTipLabel")) {
        QPainter p(&shot);
        p.drawPixmap(w->pos() - win.pos(), w->grab());
        p.setPen(QColor(0, 0, 0, 90));
        p.drawRect(QRect(w->pos() - win.pos(), w->size()).adjusted(0, 0, -1, -1));
        std::printf("tooltip at %d,%d\n", w->x(), w->y());
      }
    }
    save(shot, QStringLiteral("shelf-hover-%1.png").arg(theme));
    QToolTip::hideText();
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
  return 0;
}
