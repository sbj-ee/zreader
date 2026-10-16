// Saves screenshots of the page turn: the curl part-way in every theme (single page and two-page spread), the
// other styles, the Reading preferences with the new controls, and the frames of a short curl GIF.
// Manual tool; run it ONLY on a virtual display (xvfb), e.g. through ~/bin/zr-headless:
//
//   zreader_pageturn_shots OUTDIR [--real FILE.epub]
//
// It reads a temporary library (a made-up book, or the one real ePub given, copied read-only); never the user's.
#include "AppearanceDialog.hpp"
#include "EpubBook.hpp"
#include "EpubFixture.hpp"
#include "Library.hpp"
#include "PageTurn.hpp"
#include "ReaderSettings.hpp"
#include "ReaderWidget.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWebEngineView>

#include <cmath>
#include <cstdio>

using namespace zreader;
using namespace zreader::testing;

namespace {
QString out;
std::unique_ptr<ReaderWidget> reader;

QJsonObject pageState() {
  QVariant result;
  bool done = false;
  reader->evaluate(QStringLiteral("JSON.stringify(window.__zr.state())"), [&](const QVariant& v) {
    result = v;
    done = true;
  });
  QElapsedTimer t;
  t.start();
  while (!done && t.elapsed() < 10000) {
    QTest::qWait(10);
  }
  return QJsonDocument::fromJson(result.toString().toUtf8()).object();
}

void configure(int columns, const QString& theme, const QString& style) {
  ReaderSettings s = reader->settings();
  s.paged = true;
  s.columns = columns;
  s.themeId = theme;
  s.turnStyle = style;
  s.reduceMotion = false;
  s.fontSize = 19;
  reader->setSettings(s);
  QTest::qWait(900);
}

void gotoPage(int n) {
  reader->evaluate(QStringLiteral("window.__zr.gotoPage(%1)").arg(n), nullptr);
  QTest::qWait(400);
}

void save(const QPixmap& pm, const QString& file) {
  pm.save(QDir(out).filePath(file));
  std::printf("saved %s (%dx%d)\n", qPrintable(file), pm.width(), pm.height());
}

void placeOverlay() {
  reader->turnOverlay()->setGeometry(QRect(reader->webView()->mapTo(reader.get(), QPoint(0, 0)), reader->webView()->size()));
}
}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QString real;
  out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
  for (int i = 2; i + 1 < argc; ++i) {
    if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--real")) {
      real = QString::fromLocal8Bit(argv[i + 1]);
    }
  }
  QDir().mkpath(out);
  QDir().mkpath(QDir(out).filePath(QStringLiteral("gif-frames")));

  QTemporaryDir dir;
  Library::Options o;
  o.dbPath = dir.filePath(QStringLiteral("data/library.db"));
  o.booksDir = dir.filePath(QStringLiteral("data/books"));
  Library lib(o);
  if (!lib.open()) {
    return 2;
  }
  QDir().mkpath(dir.filePath(QStringLiteral("src")));
  QString path = real;
  if (path.isEmpty()) {
    path = writeLongBook(dir.filePath(QStringLiteral("src")), QStringLiteral("long.epub"), 4, 30);
  }
  const ImportResult r = lib.importBook(path);
  if (!r.ok()) {
    std::printf("import failed\n");
    return 3;
  }
  reader = std::make_unique<ReaderWidget>(&lib);
  reader->resize(1200, 780);
  reader->show();
  if (!QTest::qWaitForWindowExposed(reader.get())) {
    return 4;
  }
  reader->showPanel(-1);
  QSignalSpy loaded(reader.get(), &ReaderWidget::chapterLoaded);
  reader->openBook(r.bookId);
  loaded.wait(30000);
  QTest::qWait(1500);
  // A chapter with several pages of prose.
  int chapter = 0;
  for (int i = 0; i < reader->spineCount() && i < 12; ++i) {
    QSignalSpy l2(reader.get(), &ReaderWidget::chapterLoaded);
    reader->jumpTo(reader->book()->spine().at(i).href, 0);
    l2.wait(20000);
    QTest::qWait(900);
    ReaderSettings s = reader->settings();
    s.paged = true;
    reader->setSettings(s);
    QTest::qWait(700);
    if (pageState().value(QStringLiteral("pages")).toInt() >= 5) {
      chapter = i;
      break;
    }
  }
  std::printf("chapter %d\n", chapter);

  struct Case {
    int columns;
    QString name;
    QList<double> progress;
  };
  const QList<Case> cases = {{1, QStringLiteral("single"), {0.2, 0.5, 0.8}}, {2, QStringLiteral("spread"), {0.25, 0.55, 0.85}}};
  for (const char* theme : {"light", "sepia", "dark", "zterminal"}) {
    for (const Case& c : cases) {
      configure(c.columns, QString::fromLatin1(theme), QStringLiteral("none"));
      gotoPage(2);
      const QPixmap from = reader->webView()->grab();
      reader->turnPage(+1);
      QTest::qWait(500);
      const QPixmap to = reader->webView()->grab();
      reader->turnPage(-1);
      QTest::qWait(500);
      placeOverlay();
      for (double e : c.progress) {
        reader->turnOverlay()->showFrame(from, to, e, +1, TurnStyle::Curl, c.columns == 2);
        QTest::qWait(120);
        save(reader->grab(), QStringLiteral("pageturn-curl-%1-%2-%3.png").arg(QString::fromLatin1(theme), c.name).arg(int(e * 100)));
      }
      reader->turnOverlay()->abort();
    }
  }

  // The other styles, light, single page, half way.
  {
    configure(1, QStringLiteral("light"), QStringLiteral("none"));
    gotoPage(2);
    const QPixmap from = reader->webView()->grab();
    reader->turnPage(+1);
    QTest::qWait(500);
    const QPixmap to = reader->webView()->grab();
    reader->turnPage(-1);
    QTest::qWait(500);
    placeOverlay();
    for (TurnStyle st : {TurnStyle::Slide, TurnStyle::Fade}) {
      reader->turnOverlay()->showFrame(from, to, 0.5, +1, st, false);
      QTest::qWait(120);
      save(reader->grab(), QStringLiteral("pageturn-%1-light-single-50.png").arg(turnStyleId(st)));
    }
    reader->turnOverlay()->abort();
  }

  // A turn across a chapter edge, caught part-way: the real flow (picture of the last page, the next chapter loads,
  // picture of its first page, then the curl), sampled while the overlay plays. Slow speed so there is time to look.
  for (const char* theme : {"light", "dark"}) {
    configure(2, QString::fromLatin1(theme), QStringLiteral("curl"));
    ReaderSettings sl = reader->settings();
    sl.turnSpeed = QStringLiteral("slow");
    reader->setSettings(sl);
    QTest::qWait(700);
    QSignalSpy l3(reader.get(), &ReaderWidget::chapterLoaded);
    reader->jumpTo(reader->book()->spine().at(chapter).href, 0);
    l3.wait(20000);
    QTest::qWait(900);
    const int pages = pageState().value(QStringLiteral("pages")).toInt();
    gotoPage(pages - 1);
    QTest::qWait(500);
    QSignalSpy l4(reader.get(), &ReaderWidget::chapterLoaded);
    reader->turnPage(+1);
    QElapsedTimer t;
    t.start();
    bool saved = false;
    while (t.elapsed() < 15000 && !saved) {
      QTest::qWait(8);
      if (reader->turnOverlay()->state() == PageTurnOverlay::State::Playing && reader->turnOverlay()->progress() >= 0.4) {
        const double at = reader->turnOverlay()->progress();
        save(reader->grab(), QStringLiteral("pageturn-chapter-edge-curl-%1-spread-%2.png").arg(QString::fromLatin1(theme)).arg(int(at * 100)));
        saved = true;
      }
    }
    if (!saved) {
      std::printf("chapter-edge shot missed (%s)\n", theme);
    }
    QTest::qWait(1200);
  }
  {
    ReaderSettings sl = reader->settings();
    sl.turnSpeed = QStringLiteral("normal");
    reader->setSettings(sl);
    QTest::qWait(500);
  }

  // The preferences: the Reading controls with the page-turn rows (light and zterminal).
  for (const char* theme : {"light", "zterminal"}) {
    ReaderSettings s;
    s.themeId = QString::fromLatin1(theme);
    s.paged = true;
    AppearanceForm form(s);
    form.resize(520, form.sizeHint().height());
    form.show();
    QTest::qWait(300);
    save(form.grab(), QStringLiteral("pageturn-preferences-%1.png").arg(QString::fromLatin1(theme)));
  }

  // The GIF: light theme, two pages, one forward turn at the real timing curve (30 ms frames), single page too.
  for (const Case& c : cases) {
    configure(c.columns, QStringLiteral("light"), QStringLiteral("none"));
    gotoPage(2);
    const QPixmap from = reader->webView()->grab();
    reader->turnPage(+1);
    QTest::qWait(500);
    const QPixmap to = reader->webView()->grab();
    reader->turnPage(-1);
    QTest::qWait(500);
    placeOverlay();
    const QEasingCurve curve = pageTurnEasing(pageTurnTokens("light"));
    int n = 0;
    auto frame = [&](double e) {
      reader->turnOverlay()->showFrame(from, to, e, +1, TurnStyle::Curl, c.columns == 2);
      QTest::qWait(60);
      const QPixmap shot = reader->grab().scaledToWidth(c.columns == 2 ? 900 : 700, Qt::SmoothTransformation);
      shot.save(QDir(out).filePath(QStringLiteral("gif-frames/%1-%2.png").arg(c.name).arg(n++, 3, 10, QLatin1Char('0'))));
    };
    for (int i = 0; i < 4; ++i) {
      frame(0.0);  // rest
    }
    const int frames = 15;  // 450 ms at 30 ms
    for (int i = 1; i <= frames; ++i) {
      frame(curve.valueForProgress(double(i) / frames));
    }
    for (int i = 0; i < 6; ++i) {
      frame(1.0);
    }
    reader->turnOverlay()->abort();
    std::printf("gif frames %s: %d\n", qPrintable(c.name), n);
  }
  reader.reset();
  return 0;
}
