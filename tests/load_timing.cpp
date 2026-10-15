// Manual tool: how long does a chapter take to load in the reader?
//   zreader_loadtime BOOK.epub CHAPTER_SUFFIX [OTHER_SUFFIX] [RUNS]
// Navigates between CHAPTER and OTHER RUNS times (each load is a real navigation), prints the mean/median of
// jumpTo() -> chapterLoaded in milliseconds. If the chapter has math, also the time until MathJax finished.
// Temp library only. Run under xvfb-run.
#include "EpubBook.hpp"
#include "EpubSchemeHandler.hpp"
#include "Library.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cstdio>

using namespace zreader;

int main(int argc, char** argv) {
  registerEpubScheme();
  QApplication app(argc, argv);
  if (argc < 3) {
    std::fprintf(stderr, "usage: zreader_loadtime BOOK.epub CHAPTER_SUFFIX [OTHER_SUFFIX] [RUNS]\n");
    return 2;
  }
  const QString book = QString::fromLocal8Bit(argv[1]);
  const QString chapSuffix = QString::fromLocal8Bit(argv[2]);
  const QString otherSuffix = argc > 3 ? QString::fromLocal8Bit(argv[3]) : QString();
  const int runs = argc > 4 ? QString::fromLocal8Bit(argv[4]).toInt() : 15;
  QTemporaryDir dir;
  Library::Options o;
  o.dbPath = dir.filePath(QStringLiteral("library.db"));
  o.booksDir = dir.filePath(QStringLiteral("books"));
  Library lib(o);
  if (!lib.open()) {
    return 3;
  }
  const ImportResult r = lib.importBook(book);
  if (!r.ok()) {
    std::fprintf(stderr, "import failed\n");
    return 3;
  }
  ReaderWidget reader(&lib);
  reader.resize(1000, 720);
  reader.show();
  if (!QTest::qWaitForWindowExposed(&reader)) {
    return 4;
  }
  QSignalSpy first(&reader, &ReaderWidget::chapterLoaded);
  reader.openBook(r.bookId);
  if (!first.wait(60000)) {
    return 4;
  }
  QTest::qWait(1000);
  auto indexOf = [&](const QString& suffix) {
    for (int i = 0; i < reader.spineCount(); ++i) {
      if (reader.book()->spine().at(i).href.endsWith(suffix)) {
        return i;
      }
    }
    return -1;
  };
  const int a = indexOf(chapSuffix);
  int b = otherSuffix.isEmpty() ? -1 : indexOf(otherSuffix);
  if (a < 0) {
    std::fprintf(stderr, "chapter not found\n");
    return 5;
  }
  if (b < 0) {
    b = a == 0 ? 1 : 0;
  }
  QList<double> times, typeset;
  for (int i = 0; i < runs + 2; ++i) {
    for (int target : {b, a}) {
      if (target == reader.spineIndex()) {
        continue;  // already there: no navigation
      }
      QSignalSpy loaded(&reader, &ReaderWidget::chapterLoaded);
      QElapsedTimer t;
      t.start();
      reader.jumpTo(reader.book()->spine().at(target).href, 0);
      if (!loaded.wait(30000)) {
        std::fprintf(stderr, "timeout\n");
        return 6;
      }
      const double ms = t.nsecsElapsed() / 1e6;
      if (target == a && i >= 2) {  // two warm-up rounds
        times << ms;
        // Chapters with math: until MathJax has typeset (only the new reader has window.__zr.mathState).
        QString st;
        for (int k = 0; k < 600 && !st.startsWith(QLatin1String("ok")) && !st.startsWith(QLatin1String("failed")); ++k) {
          bool done = false;
          reader.evaluate(QStringLiteral("(window.__zr && window.__zr.mathState) ? window.__zr.mathState() : 'n/a'"),
                          [&](const QVariant& v) {
                            st = v.toString();
                            done = true;
                          });
          while (!done) {
            QTest::qWait(1);
          }
          if (st == QLatin1String("none") || st == QLatin1String("n/a") || st == QLatin1String("unavailable")) {
            break;
          }
          QTest::qWait(5);
        }
        if (st.startsWith(QLatin1String("ok"))) {
          typeset << t.nsecsElapsed() / 1e6;
        }
      }
      QTest::qWait(150);
    }
  }
  std::sort(times.begin(), times.end());
  double sum = 0;
  for (double v : times) {
    sum += v;
  }
  std::printf("chapter %s: runs=%d mean=%.1f ms median=%.1f ms min=%.1f max=%.1f\n", qPrintable(chapSuffix), int(times.size()),
              sum / times.size(), times[times.size() / 2], times.first(), times.last());
  if (!typeset.isEmpty()) {
    std::sort(typeset.begin(), typeset.end());
    std::printf("MathJax typeset done after (jumpTo -> svg in place): median=%.1f ms min=%.1f max=%.1f (n=%d)\n",
                typeset[typeset.size() / 2], typeset.first(), typeset.last(), int(typeset.size()));
  }
  return 0;
}
