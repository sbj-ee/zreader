// Screenshots of PDF import (0.4.0), driven through the real MainWindow with a throwaway data dir (never the real
// library):
//
//   zreader_pdf_shots OUTDIR [--pdf FILE]...
//
// Run only through ~/bin/zr-headless. Imports the fixture PDF and an ePub of the same book (one linked book), a few
// ePubs, and every --pdf; then saves: the shelf and the grid with the linked book, the PDF reader in paper (light),
// sepia and night (dark), the contents from the PDF outline, a search hit, and one shot per --pdf.
#include "EpubFixture.hpp"
#include "EpubSchemeHandler.hpp"
#include "LibraryWidget.hpp"
#include "MainWindow.hpp"
#include "PdfReaderWidget.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
void save(QWidget& w, const QString& out, const QString& name) {
  QTest::qWait(250);
  const QString file = QDir(out).filePath(name);
  std::printf("%s %s\n", w.grab().save(file) ? "saved" : "FAILED", qPrintable(file));
}
}  // namespace

int main(int argc, char* argv[]) {
  registerEpubScheme();
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("zreader"));
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    QApplication::setStyle(fusion);
  }
  if (argc < 2) {
    std::printf("usage: zreader_pdf_shots OUTDIR [--pdf FILE]...\n");
    return 2;
  }
  const QString out = QString::fromLocal8Bit(argv[1]);
  QStringList pdfs;
  for (int i = 2; i < argc; ++i) {
    if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--pdf") && i + 1 < argc) {
      pdfs << QString::fromLocal8Bit(argv[++i]);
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
  win.resize(1280, 860);
  win.show();
  Library* lib = win.library();

  // the linked book: the fixture PDF, then an ePub with the same title and author
  const ImportResult pdf = lib->importBook(QStringLiteral(ZREADER_TEST_DATA_DIR "/pdf/outline.pdf"));
  const QString epub = writeSimpleEpub(data.path(), QStringLiteral("fc.epub"), QStringLiteral("Fixture Calculus"),
                                       QStringLiteral("Ada Fixture"), {QStringLiteral("The ePub of the fixture book.")}, true);
  const ImportResult linked = lib->importBook(epub);
  std::printf("fixture pdf %lld, epub %lld linked=%d\n", static_cast<long long>(pdf.bookId),
              static_cast<long long>(linked.bookId), linked.linked ? 1 : 0);
  writeEpub3Full(data.path());
  lib->importBook(QDir(data.path()).filePath(QStringLiteral("epub3-full.epub")));
  writeLongBook(data.path());
  lib->importBook(QDir(data.path()).filePath(QStringLiteral("long-book.epub")));
  QList<qint64> realIds;
  for (const QString& f : std::as_const(pdfs)) {
    const ImportResult r = lib->importBook(f);
    std::printf("import %s: %s %s\n", qPrintable(QFileInfo(f).fileName()), r.ok() ? "ok" : "FAILED", qPrintable(r.error));
    if (r.ok()) {
      realIds << r.bookId;
    }
  }
  win.libraryWidget()->reload();
  emit win.libraryWidget()->libraryEdited();

  win.setThemeId(QStringLiteral("light"));
  win.shelfAction()->trigger();
  QTest::qWait(400);
  save(win, out, QStringLiteral("01-shelf-linked-pdf-epub.png"));
  win.libraryWidget()->setViewMode(LibraryWidget::ViewMode::Grid);
  QTest::qWait(400);
  save(win, out, QStringLiteral("02-grid-linked-pdf-epub.png"));

  // the reader: the first real PDF (else the fixture)
  const qint64 main = realIds.isEmpty() ? pdf.bookId : realIds.first();
  win.openBookAs(main, QStringLiteral("pdf"));
  PdfReaderWidget* r = win.pdfReader();
  r->goToPage(realIds.isEmpty() ? 0 : 19);
  const QList<QPair<QString, QString>> themes = {{QStringLiteral("light"), QStringLiteral("paper")},
                                                 {QStringLiteral("sepia"), QStringLiteral("sepia")},
                                                 {QStringLiteral("dark"), QStringLiteral("night")}};
  int n = 3;
  for (const auto& [id, label] : themes) {
    win.setThemeId(id);
    save(win, out, QStringLiteral("%1-pdf-reader-%2.png").arg(n++, 2, 10, QLatin1Char('0')).arg(label));
  }
  win.setThemeId(QStringLiteral("light"));
  r->search(QStringLiteral("derivative"));
  save(win, out, QStringLiteral("07-pdf-search-hit.png"));
  r->search(QString());
  r->showContents(false);
  // the contents from the outline: the last PDF that has one (Strang's has none), else the fixture
  qint64 withOutline = pdf.bookId;
  for (qint64 id : std::as_const(realIds)) {
    win.showLibrary();
    win.openBookAs(id, QStringLiteral("pdf"));
    if (win.pdfReader()->tocEntryCount() > 0) {
      withOutline = id;
    }
    std::printf("book %lld: %d outline entries\n", static_cast<long long>(id), win.pdfReader()->tocEntryCount());
  }
  win.showLibrary();
  win.openBookAs(withOutline, QStringLiteral("pdf"));
  win.pdfReader()->showContents(true);
  win.pdfReader()->goToPage(14);
  save(win, out, QStringLiteral("06-pdf-contents-from-outline.png"));
  win.pdfReader()->showContents(false);
  for (int i = 1; i < realIds.size(); ++i) {
    win.showLibrary();
    win.openBookAs(realIds[i], QStringLiteral("pdf"));
    win.pdfReader()->goToPage(40);
    save(win, out, QStringLiteral("%1-pdf-%2.png").arg(7 + i, 2, 10, QLatin1Char('0')).arg(i));
  }
  if (!realIds.isEmpty()) {
    win.showLibrary();
    win.openBookAs(realIds.first(), QStringLiteral("pdf"));
    win.pdfReader()->view()->setFit(PdfPageView::Fit::Page);
    win.pdfReader()->goToPage(0);
    save(win, out, QStringLiteral("10-pdf-fit-page-cover.png"));
  }
  win.showLibrary();
  return 0;
}
