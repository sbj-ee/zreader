// Saves screenshots of metadata editing: the Edit Metadata dialog (single and bulk), the cover chooser, inline
// editing in the list view, the Library menu entry, the right-click menu and the Authors / Series sidebar groups.
// Manual tool. Run under xvfb (no window manager there, so menus and dialogs are grabbed as widgets):
//
//   zreader_metadata_shots OUTDIR      (data dir: a fresh temp dir; never the real library)
#include "AppIcon.hpp"
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "MetadataDialog.hpp"
#include "BookListModel.hpp"
#include "PreferencesDialog.hpp"
#include "ReaderWidget.hpp"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QFileDialog>
#include <QFont>
#include <QHeaderView>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableView>
#include <QTreeWidget>
#include <QImage>
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString out;

QString plain(QString s) { return s.remove(QLatin1Char('&')); }

QAction* findAction(const QMenu* m, const QString& text) {
  for (QAction* a : m->actions()) {
    if (plain(a->text()) == text) {
      return a;
    }
  }
  return nullptr;
}

// A grab of the window with `chain` drawn open: chain[0] hangs under its title in the menu bar, every further
// menu opens to the right of the entry that leads to it. `highlight` is the entry to mark in the last menu.
void shotMenus(MainWindow& win, const QString& file, const QList<QMenu*>& chain, const QString& highlight = {}) {
  QTest::qWait(150);
  QPixmap base = win.grab();
  QPainter p(&base);
  QPoint origin;
  QMenu* top = chain.first();
  const QRect titleRect = win.menuBar()->actionGeometry(top->menuAction());
  origin = win.menuBar()->mapTo(&win, titleRect.bottomLeft());
  QPoint pos = origin;
  for (int i = 0; i < chain.size(); ++i) {
    QMenu* m = chain.at(i);
    m->ensurePolished();
    m->resize(m->sizeHint());
    if (i + 1 == chain.size() && !highlight.isEmpty()) {
      m->setActiveAction(findAction(m, highlight));
    } else if (i + 1 < chain.size()) {
      m->setActiveAction(chain.at(i + 1)->menuAction());
    }
    const QPixmap shot = m->grab();
    p.drawPixmap(pos, shot);
    p.setPen(QColor(0, 0, 0, 90));
    p.drawRect(QRect(pos, shot.size() / shot.devicePixelRatio()).adjusted(0, 0, -1, -1));
    if (i + 1 < chain.size()) {
      const QRect ar = m->actionGeometry(chain.at(i + 1)->menuAction());
      pos = pos + QPoint(m->width() - 2, ar.top());
    }
  }
  // Mark the menu title in the bar.
  p.setPen(QPen(QColor(0x2b, 0x7f, 0xd6), 2));
  p.drawRect(QRect(win.menuBar()->mapTo(&win, titleRect.topLeft()), titleRect.size()));
  p.end();
  base.save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
}

void shotWidget(QWidget* w, const QString& file) {
  w->show();
  QTest::qWait(250);
  w->grab().save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
}
}  // namespace


namespace {
// A cover picture to choose in the file dialog.
void makeCover(const QString& file, const QString& title, const QColor& bg) {
  QImage img(400, 600, QImage::Format_RGB32);
  img.fill(bg);
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QColor(255, 255, 255, 230));
  QFont f(QStringLiteral("DejaVu Serif"), 34, QFont::Bold);
  p.setFont(f);
  p.drawText(QRect(30, 120, 340, 300), Qt::AlignCenter | Qt::TextWordWrap, title);
  p.setPen(QPen(QColor(255, 255, 255, 160), 4));
  p.drawRect(QRect(20, 20, 360, 560));
  p.end();
  img.save(file);
}

void shotOver(QWidget* base, QMenu* m, const QPoint& pos, const QString& file) {
  QTest::qWait(150);
  QPixmap shot = base->grab();
  QPainter p(&shot);
  m->ensurePolished();
  m->resize(m->sizeHint());
  p.drawPixmap(pos, m->grab());
  p.setPen(QColor(0, 0, 0, 90));
  p.drawRect(QRect(pos, m->size()).adjusted(0, 0, -1, -1));
  p.end();
  shot.save(QDir(out).filePath(file));
  std::printf("saved %s\n", qPrintable(file));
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
  win.resize(1180, 740);
  win.show();

  const QString src = data.filePath(QStringLiteral("src"));
  QDir().mkpath(src);
  struct Row { const char* title; const char* author; const char* series; const char* idx; };
  const Row rows[] = {
      {"The Long Book", "Ada Writer", "", ""},
      {"Field Notes on Marmots", "Bob Naturalist", "Field Notes", "1"},
      {"Field Notes on Quokkas", "Bob Naturalist", "Field Notes", "2"},
      {"A Treatise on Tea", "Ada Writer", "", ""},
      {"Letters from the Orchard", "Carol Poet", "Orchard Cycle", "1"},
      {"Letters from the Harbour", "Carol Poet", "Orchard Cycle", "2"},
      {"Quartz and Other Stories", "Dan Geologist", "", ""},
      {"The Lighthouse Keeper", "Eve Novelist", "", ""},
  };
  QStringList files;
  int n = 0;
  for (const Row& r : rows) {
    QString meta;
    if (*r.series) {
      meta = QStringLiteral("<meta name=\"calibre:series\" content=\"%1\"/><meta name=\"calibre:series_index\" content=\"%2\"/>")
                 .arg(QString::fromLatin1(r.series), QString::fromLatin1(r.idx));
    }
    files << writeSimpleEpub(src, QStringLiteral("book%1.epub").arg(n++), QString::fromLatin1(r.title),
                             QString::fromLatin1(r.author), {QStringLiteral("Chapter text for %1, with the marmot.").arg(QString::fromLatin1(r.title))},
                             true, meta);
  }
  win.importPaths(files);
  win.service()->waitForIdle();
  QTest::qWait(500);
  win.libraryWidget()->createCollection(QStringLiteral("to-read"), CollectionKind::Tag);
  win.libraryWidget()->createCollection(QStringLiteral("Favourites"), CollectionKind::Shelf);
  Library* lib = win.library();
  LibraryWidget* lw = win.libraryWidget();
  auto idOf = [&](const char* title) {
    for (const BookRecord& b : lib->listBooks()) {
      if (b.title == QString::fromLatin1(title)) {
        return b.id;
      }
    }
    return qint64(-1);
  };
  const qint64 marmots = idOf("Field Notes on Marmots");
  const qint64 tea = idOf("A Treatise on Tea");
  const qint64 quartz = idOf("Quartz and Other Stories");
  const qint64 lighthouse = idOf("The Lighthouse Keeper");
  lib->setBookTags(tea, {QStringLiteral("to-read")});

  // 00: the list view with the new Series column, and the Authors / Series groups open in the sidebar.
  lw->setViewMode(LibraryWidget::ViewMode::List);
  win.listAction()->setChecked(true);
  for (int i = 0; i < lw->sidebar()->topLevelItemCount(); ++i) {
    lw->sidebar()->topLevelItem(i)->setExpanded(true);
  }
  QTest::qWait(300);
  win.grab().save(QDir(out).filePath(QStringLiteral("00-library-list-authors-series.png")));
  std::printf("saved 00\n");

  // 01: Library menu with Edit Metadata…; 02: Sort By ▸ Series.
  {
    QTest::qWait(100);
    QMenu* m = win.menu(QStringLiteral("libraryMenu"));
    QTest::qWait(150);
    QPixmap base = win.grab();
    QPainter p(&base);
    const QRect tr = win.menuBar()->actionGeometry(m->menuAction());
    m->ensurePolished();
    m->resize(m->sizeHint());
    m->setActiveAction(findAction(m, QStringLiteral("Edit Metadata…")));
    const QPoint at = win.menuBar()->mapTo(&win, tr.bottomLeft());
    p.drawPixmap(at, m->grab());
    p.setPen(QColor(0, 0, 0, 90));
    p.drawRect(QRect(at, m->size()).adjusted(0, 0, -1, -1));
    p.setPen(QPen(QColor(0x2b, 0x7f, 0xd6), 2));
    p.drawRect(QRect(win.menuBar()->mapTo(&win, tr.topLeft()), tr.size()));
    p.end();
    base.save(QDir(out).filePath(QStringLiteral("01-library-menu-edit-metadata.png")));
    std::printf("saved 01\n");
  }
  shotMenus(win, "02-view-sort-by-series.png", {win.menu(QStringLiteral("viewMenu")), win.menu(QStringLiteral("sortMenu"))}, QStringLiteral("Series"));

  // 03: right-click menu of a book.
  {
    auto menu = lw->bookContextMenu({marmots});
    menu->setActiveAction(findAction(menu.get(), QStringLiteral("Edit Metadata…")));
    shotOver(&win, menu.get(), QPoint(420, 190), QStringLiteral("03-context-menu-edit-metadata.png"));
  }

  // 04, 05: the single-book dialog, untouched and edited.
  const QString covers = data.filePath(QStringLiteral("covers"));
  QDir().mkpath(covers);
  makeCover(QDir(covers).filePath(QStringLiteral("harbour-blue.png")), QStringLiteral("Quartz & Other Stories"), QColor(0x2b, 0x4c, 0x7e));
  makeCover(QDir(covers).filePath(QStringLiteral("forest-green.png")), QStringLiteral("Quartz & Other Stories"), QColor(0x2e, 0x6b, 0x4a));
  makeCover(QDir(covers).filePath(QStringLiteral("brick-red.png")), QStringLiteral("Quartz & Other Stories"), QColor(0x8c, 0x3b, 0x2f));
  {
    MetadataDialog dlg(lib, {quartz}, &win);
    shotWidget(&dlg, "04-metadata-dialog.png");
    dlg.titleEdit()->setText(QStringLiteral("Quartz and Other Stories (Revised)"));
    dlg.authorEdit()->setText(QStringLiteral("Dan Geologist; Ines Mineralogist"));
    dlg.seriesEdit()->setText(QStringLiteral("Stone Library"));
    dlg.seriesIndexSpin()->setValue(3);
    dlg.languageEdit()->setText(QStringLiteral("en"));
    dlg.descriptionEdit()->setPlainText(QStringLiteral("Twelve short stories about rocks, miners and the people who love them."));
    dlg.tagsEdit()->setText(QStringLiteral("short-stories, geology"));
    dlg.shelfList()->item(0)->setCheckState(Qt::Checked);
    shotWidget(&dlg, "05-metadata-dialog-edited.png");

    // 06: the cover chooser (the standard file dialog, without a native window manager here).
    QFileDialog fd(&dlg, QStringLiteral("Choose a cover image"), covers, QStringLiteral("Images (*.png *.jpg *.jpeg *.gif *.bmp *.webp);;All files (*)"));
    fd.setOption(QFileDialog::DontUseNativeDialog, true);
    fd.selectFile(QStringLiteral("forest-green.png"));
    fd.resize(760, 460);
    shotWidget(&fd, "06-cover-chooser.png");
    fd.hide();
    // 07: the chosen cover previewed, still unsaved.
    if (!dlg.chooseCoverFile(QDir(covers).filePath(QStringLiteral("forest-green.png")))) {
      std::printf("FAIL cover\n");
      return 1;
    }
    shotWidget(&dlg, "07-metadata-dialog-new-cover.png");
    dlg.accept();
  }
  lw->reload();
  QTest::qWait(300);
  win.grab().save(QDir(out).filePath(QStringLiteral("08-library-after-edit.png")));
  std::printf("saved 08\n");

  // 09: reopened: edited fields in bold, the book's own value in a tooltip; reset enabled.
  {
    MetadataDialog dlg(lib, {quartz}, &win);
    shotWidget(&dlg, "09-metadata-dialog-reopened-marked.png");
    dlg.resetToBooksOwnMetadata();
    shotWidget(&dlg, "10-metadata-dialog-after-reset-click.png");
    dlg.reject();
  }

  // 11: bulk edit of three selected books.
  {
    MetadataDialog dlg(lib, {tea, quartz, lighthouse}, &win);
    dlg.setAuthorCheck()->setChecked(true);
    dlg.bulkAuthorEdit()->setText(QStringLiteral("Anthology Editors"));
    dlg.setSeriesCheck()->setChecked(true);
    dlg.bulkSeriesEdit()->setText(QStringLiteral("Reading Group 2026"));
    dlg.addTagsEdit()->setText(QStringLiteral("book-club, 2026"));
    shotWidget(&dlg, "11-bulk-edit-dialog.png");
    dlg.accept();
  }
  lw->reload();
  lw->sidebar()->expandAll();
  lw->showSeries(QStringLiteral("Reading Group 2026"));
  QTest::qWait(300);
  win.grab().save(QDir(out).filePath(QStringLiteral("12-after-bulk-edit-series-group.png")));
  std::printf("saved 12\n");

  // 13: inline editing in the list.
  lw->showAllBooks();
  QTest::qWait(200);
  lw->editCell(marmots, BookListModel::TitleColumn);
  if (auto* ed = qobject_cast<QLineEdit*>(lw->tableView()->indexWidget(lw->tableView()->currentIndex()))) {
    ed->setText(QStringLiteral("Field Notes on Marmots, Annotated"));
    ed->setCursorPosition(ed->text().size());
  }
  QTest::qWait(200);
  win.grab().save(QDir(out).filePath(QStringLiteral("13-list-inline-edit-title.png")));
  std::printf("saved 13\n");
  if (auto* ed = qobject_cast<QLineEdit*>(lw->tableView()->indexWidget(lw->tableView()->currentIndex()))) {
    QTest::keyClick(ed, Qt::Key_Return);
  }
  QTest::qWait(200);
  lw->editCell(marmots, BookListModel::SeriesColumn);
  if (auto* ed = qobject_cast<QLineEdit*>(lw->tableView()->indexWidget(lw->tableView()->currentIndex()))) {
    ed->setText(QStringLiteral("Field Notes (Annotated)"));
    ed->setCursorPosition(ed->text().size());
  }
  QTest::qWait(200);
  win.grab().save(QDir(out).filePath(QStringLiteral("14-list-inline-edit-series.png")));
  std::printf("saved 14\n");
  if (auto* ed = qobject_cast<QLineEdit*>(lw->tableView()->indexWidget(lw->tableView()->currentIndex()))) {
    QTest::keyClick(ed, Qt::Key_Return);
  }
  QTest::qWait(300);

  // 15: sorted by series, with the edited rows; 16: context menu of an edited book (Reset entry).
  lw->setSort(SortField::Series, Qt::AscendingOrder);
  win.sortAction(SortField::Series)->trigger();
  lw->showAllBooks();
  QTest::qWait(300);
  win.grab().save(QDir(out).filePath(QStringLiteral("15-list-sorted-by-series.png")));
  std::printf("saved 15\n");
  {
    auto menu = lw->bookContextMenu({marmots});
    menu->setActiveAction(findAction(menu.get(), QStringLiteral("Reset to Book's Own Metadata…")));
    shotOver(&win, menu.get(), QPoint(420, 190), QStringLiteral("16-context-menu-reset-entry.png"));
  }
  // 17: the dark theme.
  win.setThemeId(QStringLiteral("dark"));
  QTest::qWait(300);
  {
    MetadataDialog dlg(lib, {marmots}, &win);
    shotWidget(&dlg, "17-metadata-dialog-dark.png");
  }
  win.setThemeId(QStringLiteral("light"));
  std::printf("done\n");
  return 0;
}
