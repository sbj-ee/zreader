// Manual tool (not a test): renders curl frames of two made-up text pages in every theme, as PNG contact sheets.
// Usage: pageturn_strip OUTDIR     (runs on the offscreen platform)
#include "PageTurn.hpp"
#include "StyleTokens.hpp"

#include <QApplication>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QTextOption>

#include <cstdio>

using namespace zreader;

namespace {
QPixmap textPage(const QSize& size, const QColor& paper, const QColor& ink, const QString& heading, int seed,
                 bool spread) {
  QImage img(size, QImage::Format_ARGB32_Premultiplied);
  img.fill(paper);
  QPainter p(&img);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  p.setPen(ink);
  QFont body(QStringLiteral("DejaVu Serif"), 11);
  QFont head = body;
  head.setPointSize(15);
  head.setBold(true);
  static const QString lorem =
      QStringLiteral("Observation is the quiet work of the mind, the first step in any honest inquiry. It asks nothing "
                     "more than presence and a willingness to see what is there, not what we wish were there. Yet this "
                     "simple act is not as simple as it seems. Our attention is restless, shaped by habit and "
                     "expectation, often drifting before it has truly settled. To observe well, we must return again "
                     "and again to the thing itself. We must learn to notice without naming too quickly, to hold back "
                     "the urge to explain before we have allowed the impression to form. ");
  const int cols = spread ? 2 : 1;
  const int colW = size.width() / cols;
  for (int c = 0; c < cols; ++c) {
    const QRect box(c * colW + colW / 8, 40, colW - colW / 4, size.height() - 90);
    p.setFont(head);
    p.drawText(QRect(box.left(), box.top(), box.width(), 40), Qt::AlignHCenter, c == 0 ? heading : QString());
    p.setFont(body);
    QTextOption o;
    o.setWrapMode(QTextOption::WordWrap);
    p.drawText(QRectF(box.left(), box.top() + 50, box.width(), box.height() - 50), lorem.repeated(4 + seed % 2) , o);
    p.drawText(QRect(box.left(), size.height() - 40, box.width(), 20), Qt::AlignHCenter, QString::number(62 + 2 * seed + c));
  }
  return QPixmap::fromImage(img);
}
}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  const QString out = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral(".");
  QDir().mkpath(out);
  const char* themes[] = {"light", "sepia", "dark", "zterminal"};
  for (bool spread : {false, true}) {
    const QSize size = spread ? QSize(900, 520) : QSize(520, 520);
    for (const char* id : themes) {
      const PageTurnTokens& t = pageTurnTokens(id);
      const QPixmap a = textPage(size, t.front, t.text, QStringLiteral("Chapter 4"), 0, spread);
      const QPixmap b = textPage(size, t.front, t.text, QStringLiteral("Chapter 5"), 1, spread);
      const double es[] = {0.1, 0.3, 0.5, 0.7, 0.9};
      const int gap = 12;
      QImage sheet(5 * size.width() + 6 * gap, size.height() + 2 * gap, QImage::Format_ARGB32_Premultiplied);
      sheet.fill(QColor(48, 36, 28));
      QPainter p(&sheet);
      for (int i = 0; i < 5; ++i) {
        paintTurnFrame(p, QRectF(gap + i * (size.width() + gap), gap, size.width(), size.height()), a, b, es[i], +1,
                       TurnStyle::Curl, spread, t);
      }
      p.end();
      const QString name = QStringLiteral("%1/curl-%2-%3.png").arg(out, QString::fromLatin1(id), spread ? "spread" : "single");
      sheet.save(name);
      std::printf("saved %s\n", qPrintable(name));
    }
  }
  return 0;
}
