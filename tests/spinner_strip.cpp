// Renders a strip of spinner frames (one row per theme) to a PNG, for eyeballing
// the animation without a display:  spinner_strip out.png [frames=6] [scale=4]
// Not part of ctest.
#include "InfinitySpinner.hpp"

#include <QApplication>
#include <QImage>
#include <QPainter>

using namespace zreader;

int main(int argc, char** argv) {
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
  if (argc < 2) {
    qCritical("usage: spinner_strip out.png [frames] [scale]");
    return 2;
  }
  const int frames = argc > 2 ? qMax(1, QString::fromLocal8Bit(argv[2]).toInt()) : 6;
  const double scale = argc > 3 ? QString::fromLocal8Bit(argv[3]).toDouble() : 4.0;
  struct Row {
    SpinnerTheme theme;
    QColor bg;
  };
  const Row rows[] = {{SpinnerTheme::Light, QColor("#ffffff")},
                      {SpinnerTheme::Sepia, QColor("#f4ecd8")},
                      {SpinnerTheme::Dark, QColor("#1e1e1e")}};
  InfinitySpinner probe;
  probe.setScale(scale);
  const QSize cell = probe.sizeHint();
  QImage out(cell.width() * frames, cell.height() * 3, QImage::Format_ARGB32);
  out.fill(Qt::white);
  QPainter p(&out);
  for (int r = 0; r < 3; ++r) {
    for (int f = 0; f < frames; ++f) {
      const QRect cellRect(f * cell.width(), r * cell.height(), cell.width(), cell.height());
      p.fillRect(cellRect, rows[r].bg);
      InfinitySpinner::paintSpinner(&p, QRectF(cellRect), static_cast<double>(f) / frames,
                                    spinnerOutlineColor(rows[r].theme), true);
    }
  }
  p.end();
  return out.save(QString::fromLocal8Bit(argv[1])) ? 0 : 1;
}
