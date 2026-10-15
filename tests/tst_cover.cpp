#include "CoverImage.hpp"
#include "EpubFixture.hpp"

#include <QGuiApplication>
#include <QImage>
#include <QtTest>

using namespace zreader;

class TstCover : public QObject {
  Q_OBJECT
 private slots:
  void smallCoverIsKeptAtSize() {
    const QByteArray out = scaledCoverFromImageData(testing::pngBytes(60, 90, QColor(200, 30, 30)));
    const QImage img = QImage::fromData(out);
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(60, 90));
  }
  void largeCoverIsScaledDownKeepingAspect() {
    const QByteArray out = scaledCoverFromImageData(testing::pngBytes(1600, 2400, QColor(10, 20, 30)));
    const QImage img = QImage::fromData(out);
    QVERIFY(!img.isNull());
    QVERIFY(img.width() <= kCoverMaxWidth && img.height() <= kCoverMaxHeight);
    QCOMPARE(img.size(), QSize(400, 600));
    const QByteArray wide = scaledCoverFromImageData(testing::pngBytes(2000, 1000, QColor(10, 20, 30)));
    QCOMPARE(QImage::fromData(wide).size(), QSize(400, 200));
  }
  void garbageIsRejected() {
    QVERIFY(scaledCoverFromImageData("definitely not an image").isEmpty());
    QVERIFY(scaledCoverFromImageData(QByteArray()).isEmpty());
  }
  void generatedTileHasCoverSizeAndIsDeterministic() {
    const QByteArray a = generatedCoverTile(QStringLiteral("A Title"), QStringLiteral("An Author"));
    const QImage img = QImage::fromData(a);
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(kCoverMaxWidth, kCoverMaxHeight));
    QCOMPARE(generatedCoverTile(QStringLiteral("A Title"), QStringLiteral("An Author")), a);
    QVERIFY(generatedCoverTile(QStringLiteral("Another Title"), QStringLiteral("An Author")) != a);
  }
  void generatedTileWithoutGuiAppIsStillValid() {
    // QTEST_GUILESS_MAIN: no QGuiApplication, so no text is drawn but the tile is fine.
    QVERIFY(qobject_cast<QGuiApplication*>(QCoreApplication::instance()) == nullptr);
    const QImage img = QImage::fromData(generatedCoverTile(QStringLiteral("No fonts"), QString()));
    QVERIFY(!img.isNull());
  }
};

QTEST_GUILESS_MAIN(TstCover)
#include "tst_cover.moc"
