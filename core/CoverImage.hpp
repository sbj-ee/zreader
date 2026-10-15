#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>

namespace zreader {

// Largest stored cover; bigger images are scaled down (aspect kept).
inline constexpr int kCoverMaxWidth = 400;
inline constexpr int kCoverMaxHeight = 600;

// Decodes an ePub's cover image and re-encodes it at most kCoverMaxWidth x
// kCoverMaxHeight (JPEG, or PNG when it has transparency). Returns an empty
// array if the data is not a decodable image.
QByteArray scaledCoverFromImageData(const QByteArray& data);

// A generated cover tile for books without a cover: the title (and author) on a
// background colour derived from them, kCoverMaxWidth x kCoverMaxHeight, as
// PNG. The same title/author always give the same tile. Text (and the border)
// is drawn only when a QGuiApplication exists (QPainter needs fonts);
// otherwise the tile is the plain coloured gradient.
QByteArray generatedCoverTile(const QString& title, const QString& author);

}  // namespace zreader
