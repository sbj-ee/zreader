#include "CoverImage.hpp"

#include <algorithm>

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QPainter>

namespace zreader {

QByteArray scaledCoverFromImageData(const QByteArray& data) {
  if (data.isEmpty()) {
    return {};
  }
  QBuffer in;
  in.setData(data);
  in.open(QIODevice::ReadOnly);
  QImageReader reader(&in);
  reader.setAutoTransform(true);
  // Refuse absurd dimensions before decoding (decompression-bomb guard).
  const QSize sz = reader.size();
  if (sz.isValid() && (static_cast<qint64>(sz.width()) * sz.height() > 100LL * 1000 * 1000)) {
    return {};
  }
  QImage img = reader.read();
  if (img.isNull() || img.width() < 1 || img.height() < 1) {
    return {};
  }
  if (img.width() > kCoverMaxWidth || img.height() > kCoverMaxHeight) {
    img = img.scaled(kCoverMaxWidth, kCoverMaxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  QByteArray out;
  QBuffer buf(&out);
  buf.open(QIODevice::WriteOnly);
  const bool ok = img.hasAlphaChannel() ? img.save(&buf, "PNG") : img.convertToFormat(QImage::Format_RGB32).save(&buf, "JPEG", 85);
  return ok ? out : QByteArray();
}

QByteArray generatedCoverTile(const QString& title, const QString& author) {
  const QByteArray digest =
      QCryptographicHash::hash((title + QLatin1Char('\n') + author).toUtf8(), QCryptographicHash::Sha256);
  const int hue = ((static_cast<unsigned char>(digest[0]) << 8) | static_cast<unsigned char>(digest[1])) % 360;
  const QColor base = QColor::fromHsl(hue, 110, 70);
  const QColor dark = QColor::fromHsl(hue, 120, 40);

  QImage img(kCoverMaxWidth, kCoverMaxHeight, QImage::Format_RGB32);
  // Note: qGuiApp is just a cast of QCoreApplication::instance(), so check the real type.
  if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
    // QPainter needs QGuiApplication (default font). Without one, paint the
    // vertical gradient straight into the pixel rows; no text.
    for (int y = 0; y < img.height(); ++y) {
      const double t = static_cast<double>(y) / (img.height() - 1);
      const QRgb px = qRgb(static_cast<int>(base.red() + (dark.red() - base.red()) * t),
                           static_cast<int>(base.green() + (dark.green() - base.green()) * t),
                           static_cast<int>(base.blue() + (dark.blue() - base.blue()) * t));
      QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
      std::fill(row, row + img.width(), px);
    }
  } else {
    QPainter p(&img);
    QLinearGradient grad(0, 0, 0, kCoverMaxHeight);
    grad.setColorAt(0.0, base);
    grad.setColorAt(1.0, dark);
    p.fillRect(img.rect(), grad);
    p.setPen(QPen(QColor(255, 255, 255, 90), 3));
    p.drawRect(QRect(18, 18, kCoverMaxWidth - 36, kCoverMaxHeight - 36));
    p.setPen(Qt::white);
    QFont titleFont;
    titleFont.setBold(true);
    titleFont.setPixelSize(42);
    p.setFont(titleFont);
    const QRect titleRect(40, 70, kCoverMaxWidth - 80, 360);
    p.drawText(titleRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, title);
    if (!author.isEmpty()) {
      QFont authorFont;
      authorFont.setPixelSize(26);
      p.setFont(authorFont);
      const QRect authorRect(40, kCoverMaxHeight - 160, kCoverMaxWidth - 80, 100);
      p.drawText(authorRect, Qt::AlignHCenter | Qt::AlignBottom | Qt::TextWordWrap, author);
    }
    p.end();
  }

  QByteArray out;
  QBuffer buf(&out);
  buf.open(QIODevice::WriteOnly);
  img.save(&buf, "PNG");
  return out;
}

}  // namespace zreader
