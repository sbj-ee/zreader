// Runs the generated-cover tile with a QGuiApplication (offscreen) so the text
// drawing path is exercised.
#include "CoverImage.hpp"

#include <QGuiApplication>
#include <QImage>
#include <QtTest>

using namespace zreader;

class TstCoverGui : public QObject {
  Q_OBJECT
 private slots:
  void tileWithTextDiffersFromBlankBackground() {
    QVERIFY(qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr);
    const QImage withText = QImage::fromData(generatedCoverTile(QStringLiteral("Hello World"), QStringLiteral("Me")));
    QVERIFY(!withText.isNull());
    QCOMPARE(withText.size(), QSize(kCoverMaxWidth, kCoverMaxHeight));
    // Text is white; the title area must contain near-white pixels the plain gradient never has.
    bool foundWhite = false;
    for (int y = 70; y < 130 && !foundWhite; ++y) {
      for (int x = 40; x < kCoverMaxWidth - 40; ++x) {
        const QColor c = withText.pixelColor(x, y);
        if (c.red() > 235 && c.green() > 235 && c.blue() > 235) {
          foundWhite = true;
          break;
        }
      }
    }
    QVERIFY(foundWhite);
  }
};

QTEST_MAIN(TstCoverGui)
#include "tst_cover_gui.moc"
