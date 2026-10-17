// Bright covers on dark and sepia are dimmed (Designer v2.1, change 5): the luminance function, the overlay and border
// values, which themes dim, and the delegate's pixels. Offscreen, no library.
#include "BookListModel.hpp"
#include "CoverDelegate.hpp"
#include "LibraryWidget.hpp"

#include <QApplication>
#include <QListView>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QtTest>

using namespace zreader;

namespace {

QImage solid(const QColor& c, int w = 40, int h = 60) {
  QImage img(w, h, QImage::Format_ARGB32);
  img.fill(c);
  return img;
}

// Paints one cover through the delegate on a mid-grey-brown page and returns the tile.
QImage renderTile(CoverDelegate& d, const QColor& cover, QRect* coverRect) {
  QStandardItemModel m;
  auto* item = new QStandardItem;
  item->setData(QVariant::fromValue(QPixmap::fromImage(solid(cover, 160, 240))), BookListModel::CoverRole);
  item->setData(QStringLiteral("T"), BookListModel::TitleRole);
  item->setData(QStringLiteral("A"), BookListModel::AuthorRole);
  m.appendRow(item);
  QImage out(CoverDelegate::tileSize(false), QImage::Format_ARGB32);
  out.fill(QColor("#1B1612"));
  QPainter p(&out);
  QStyleOptionViewItem opt;
  opt.rect = QRect(QPoint(0, 0), out.size());
  opt.palette.setColor(QPalette::Mid, QColor("#3A2214"));
  opt.palette.setColor(QPalette::Text, QColor("#E8DCC0"));
  opt.palette.setColor(QPalette::PlaceholderText, QColor("#A8956C"));
  d.paint(&p, opt, m.index(0, 0));
  p.end();
  // the cover is bottom-aligned in the cover area: 4 px cell inset + 6 px pad, 222 px area, 160x240 scaled into 152x222
  const QRect area(4 + 6, 4 + 6, out.width() - 8 - 12, CoverDelegate::coverHeight(false));
  QSize s(160, 240);
  s.scale(area.size(), Qt::KeepAspectRatio);
  *coverRect = QRect(area.left() + (area.width() - s.width()) / 2, area.bottom() - s.height() + 1, s.width(), s.height());
  return out;
}

int gray(const QColor& c) { return qGray(c.rgb()); }

}  // namespace

class TstCoverDim : public QObject {
  Q_OBJECT
 private slots:
  void luminanceOfSolidColours() {
    QVERIFY(qFuzzyCompare(CoverDelegate::averageLuminance(solid(Qt::white)) + 1.0, 2.0));
    QVERIFY(qAbs(CoverDelegate::averageLuminance(solid(Qt::white)) - 1.0) < 0.01);
    QVERIFY(CoverDelegate::averageLuminance(solid(Qt::black)) < 0.01);
    QVERIFY(qAbs(CoverDelegate::averageLuminance(solid(QColor(128, 128, 128))) - 0.50) < 0.02);
    QVERIFY(CoverDelegate::averageLuminance(solid(QColor("#2E1A0E"))) < 0.2);
    QCOMPARE(CoverDelegate::averageLuminance(QImage()), 0.0);
    // transparent pixels do not count: a half white, half transparent image is still white
    QImage half(40, 60, QImage::Format_ARGB32);
    half.fill(Qt::transparent);
    QPainter p(&half);
    p.fillRect(QRect(0, 0, 20, 60), Qt::white);
    p.end();
    QVERIFY(CoverDelegate::averageLuminance(half) > 0.95);
    // a mostly white page with a little dark text (a NAS cover) stays above the threshold
    QImage page = solid(Qt::white, 200, 300);
    QPainter q(&page);
    q.fillRect(QRect(60, 120, 80, 8), QColor(40, 40, 40));
    q.end();
    QVERIFY(CoverDelegate::isBright(CoverDelegate::averageLuminance(page)));
  }
  void thresholdIsPointEightFive() {
    QCOMPARE(CoverDelegate::kBrightLuminance, 0.85);
    QVERIFY(CoverDelegate::isBright(0.86));
    QVERIFY(CoverDelegate::isBright(1.0));
    QVERIFY(!CoverDelegate::isBright(0.85));  // "above 0.85"
    QVERIFY(!CoverDelegate::isBright(0.84));
    QVERIFY(!CoverDelegate::isBright(0.0));
    // colours of the books' own artwork are not bright: pale parchment, mid blue, cream
    QVERIFY(!CoverDelegate::isBright(CoverDelegate::averageLuminance(solid(QColor("#C9B084")))));
    QVERIFY(!CoverDelegate::isBright(CoverDelegate::averageLuminance(solid(QColor("#8FA8E0")))));
    QVERIFY(!CoverDelegate::isBright(CoverDelegate::averageLuminance(solid(QColor("#E4D3A6")))));
    QVERIFY(CoverDelegate::isBright(CoverDelegate::averageLuminance(solid(QColor("#F8F8F8")))));
  }
  void overlayAndBorderValues() {
    QCOMPARE(CoverDelegate::dimOverlay(), QColor(20, 12, 6, 56));  // rgba(20,12,6,.22)
    QVERIFY(qAbs(CoverDelegate::dimOverlay().alphaF() - 0.22) < 0.005);
    QCOMPARE(CoverDelegate::dimBorder(), QColor(0, 0, 0, 102));    // rgba(0,0,0,.4)
    QVERIFY(qAbs(CoverDelegate::dimBorder().alphaF() - 0.40) < 0.005);
  }
  void onlyDarkAndSepiaDim() {
    QVERIFY(CoverDelegate::dimsOnTheme(QStringLiteral("dark")));
    QVERIFY(CoverDelegate::dimsOnTheme(QStringLiteral("sepia")));
    QVERIFY(!CoverDelegate::dimsOnTheme(QStringLiteral("light")));
    QVERIFY(!CoverDelegate::dimsOnTheme(QStringLiteral("zterminal")));
    QVERIFY(!CoverDelegate::dimsOnTheme(QString()));
  }
  void paintDimBlendsTheOverlayAndDrawsTheBorder() {
    QImage img = solid(Qt::white, 50, 70);
    QPainter p(&img);
    CoverDelegate::paintDim(&p, QRect(0, 0, 50, 70));
    p.end();
    // 255 * (1 - .22) + 20 * .22 = 203, 255 * .78 + 12 * .22 = 201.5, 255 * .78 + 6 * .22 = 200.2
    const QColor mid = img.pixelColor(25, 35);
    QVERIFY2(qAbs(mid.red() - 203) <= 2 && qAbs(mid.green() - 201) <= 2 && qAbs(mid.blue() - 200) <= 2, qPrintable(mid.name()));
    // the 1 px border is darker again: the overlay and rgba(0,0,0,.4) over white
    const QColor edge = img.pixelColor(0, 35);
    QVERIFY2(gray(edge) < gray(mid) - 40, qPrintable(edge.name()));
    QVERIFY(gray(img.pixelColor(49, 35)) < gray(mid) - 40);
    QVERIFY(gray(img.pixelColor(25, 0)) < gray(mid) - 40);
    QVERIFY(gray(img.pixelColor(25, 69)) < gray(mid) - 40);
    QVERIFY(gray(img.pixelColor(1, 35)) >= gray(mid) - 2);  // only 1 px
  }
  void delegateDimsBrightCoversOnlyWhenSwitchedOn() {
    CoverDelegate d(false);
    QRect cr;
    // off (light theme): a white cover is painted as it is
    QImage off = renderTile(d, Qt::white, &cr);
    QVERIFY(gray(off.pixelColor(cr.center())) > 250);
    // on (dark or sepia): the white cover is dimmed (about 203) ...
    d.setDimBrightCovers(true);
    QImage on = renderTile(d, Qt::white, &cr);
    const QColor c = on.pixelColor(cr.center());
    QVERIFY2(qAbs(c.red() - 203) <= 3, qPrintable(c.name()));
    QVERIFY(gray(on.pixelColor(cr.left(), cr.center().y())) < gray(c) - 40);  // the border
    // ... a dark cover is left alone: its pixels are exactly its colour
    const QColor ink("#2E4A8C");
    QImage dark = renderTile(d, ink, &cr);
    QCOMPARE(dark.pixelColor(cr.center()), ink);
    // ... and so is a mid-tone cover (a luminance of about 0.7)
    const QColor mid("#C0C0C0");
    QImage midImg = renderTile(d, mid, &cr);
    QCOMPARE(midImg.pixelColor(cr.center()), mid);
  }
  void libraryWidgetSwitchesTheDelegatesWithTheTheme() {
    QTemporaryDir dir;
    Library::Options o;
    o.dbPath = dir.filePath(QStringLiteral("library.db"));
    o.booksDir = dir.filePath(QStringLiteral("books"));
    Library lib(o);
    QVERIFY(lib.open());
    LibraryWidget w(&lib);
    auto delegates = [&] {
      return QList<CoverDelegate*>{qobject_cast<CoverDelegate*>(w.gridView()->itemDelegate()),
                                   qobject_cast<CoverDelegate*>(w.shelfView()->itemDelegate())};
    };
    for (const char* id : {"dark", "sepia", "light", "zterminal", "dark", "light"}) {
      w.setThemeId(QString::fromLatin1(id));
      for (CoverDelegate* d : delegates()) {
        QVERIFY(d != nullptr);
        QCOMPARE(d->dimBrightCovers(), CoverDelegate::dimsOnTheme(QString::fromLatin1(id)));
      }
    }
  }
};

QTEST_MAIN(TstCoverDim)
#include "tst_cover_dim.moc"
