// The app-wide colour themes (ReaderTheme): Designer v2.1's warm chrome palettes. Pure values, no widgets.
#include "ReaderTheme.hpp"

#include <QApplication>
#include <QPalette>
#include <QtTest>

using namespace zreader;

namespace {

QString hex(const QColor& c) { return c.name(QColor::HexRgb).toUpper(); }

// (a lookup by literal, so no temporary QString is involved: keeps GCC 13's -Wdangling-reference quiet)
const ReaderTheme& th(const char* id) {
  for (const ReaderTheme& t : readerThemes()) {
    if (t.id == QLatin1String(id)) {
      return t;
    }
  }
  return readerThemes().first();
}

bool neutralGray(const QColor& c) { return c.red() == c.green() && c.green() == c.blue(); }

// Qt's stock selection blues (Fusion #308CC6, Breeze/Windows #0078D7, the old #80C7F4, VS Code #264F78 ...): any colour
// whose blue channel clearly leads both others.
bool blueish(const QColor& c) { return c.blue() > c.red() + 24 && c.blue() > c.green() + 8; }

}  // namespace

class TstReaderTheme : public QObject {
  Q_OBJECT
 private slots:
  void lightPaletteIsWarm() {
    const ReaderTheme& t = th("light");
    QCOMPARE(hex(t.surface), QStringLiteral("#F3EBD8"));    // window
    QCOMPARE(hex(t.background), QStringLiteral("#FBF8F0"));  // base, also the reader page
    QCOMPARE(hex(t.altRow), QStringLiteral("#F0E7D0"));
    QCOMPARE(hex(t.text), QStringLiteral("#2B2118"));
    QCOMPARE(hex(t.muted), QStringLiteral("#6B5A44"));
    QCOMPARE(hex(t.accent), QStringLiteral("#8C5430"));      // selection
    QCOMPARE(hex(t.accentText), QStringLiteral("#F6EBCB"));
    QCOMPARE(hex(t.border), QStringLiteral("#D8C79A"));
  }
  void sepiaPaletteIsWarm() {
    const ReaderTheme& t = th("sepia");
    QCOMPARE(hex(t.surface), QStringLiteral("#E9DFC4"));
    QCOMPARE(hex(t.background), QStringLiteral("#F1E4C3"));
    QCOMPARE(hex(t.altRow), QStringLiteral("#E6D8B3"));
    QCOMPARE(hex(t.text), QStringLiteral("#3B2A18"));
    QCOMPARE(hex(t.accent), QStringLiteral("#6B3E22"));
    QCOMPARE(hex(t.accentText), QStringLiteral("#F1E4C3"));
    QCOMPARE(hex(t.border), QStringLiteral("#CBB88A"));
  }
  void darkPaletteIsWarm() {
    const ReaderTheme& t = th("dark");
    QCOMPARE(hex(t.surface), QStringLiteral("#1E1510"));
    QCOMPARE(hex(t.background), QStringLiteral("#1B1612"));
    QCOMPARE(hex(t.altRow), QStringLiteral("#241C15"));
    QCOMPARE(hex(t.text), QStringLiteral("#E8DCC0"));
    QCOMPARE(hex(t.muted), QStringLiteral("#A8956C"));
    QCOMPARE(hex(t.accent), QStringLiteral("#6B3E22"));
    QCOMPARE(hex(t.accentText), QStringLiteral("#F6EBCB"));
    QCOMPARE(hex(t.border), QStringLiteral("#3A2214"));
  }
  void zterminalStaysAsBuilt() {
    const ReaderTheme& t = th("zterminal");
    QCOMPARE(hex(t.background), QStringLiteral("#000000"));
    QCOMPARE(hex(t.surface), QStringLiteral("#101410"));
    QCOMPARE(hex(t.text), QStringLiteral("#E5E5E5"));
    QCOMPARE(hex(t.link), QStringLiteral("#00CD00"));
    QCOMPARE(hex(t.accent), QStringLiteral("#0A4A0A"));
  }

  void warmThemesHaveNoPureWhiteBlackOrNeutralGray() {
    for (const char* id : {"light", "sepia", "dark"}) {
      const ReaderTheme& t = th(id);
      for (const QColor& c : {t.background, t.surface, t.altRow, t.text, t.muted, t.border, t.accent, t.accentText}) {
        QVERIFY2(c != QColor(Qt::white) && c != QColor(Qt::black), id);
        QVERIFY2(!neutralGray(c), qPrintable(QStringLiteral("%1 %2").arg(QString::fromLatin1(id), hex(c))));
      }
      // the palette every widget draws from carries the same colours
      const QPalette p = paletteForTheme(t);
      for (QPalette::ColorRole role : {QPalette::Window, QPalette::Base, QPalette::AlternateBase, QPalette::Text,
                                       QPalette::Button, QPalette::Highlight, QPalette::HighlightedText, QPalette::ToolTipBase}) {
        const QColor c = p.color(role);
        QVERIFY2(c != QColor(Qt::white) && c != QColor(Qt::black), id);
        QVERIFY2(!neutralGray(c), id);
      }
    }
    // the named neutrals of the old build are gone
    for (const char* bad : {"#FFFFFF", "#1E1E1E", "#2B2B2B", "#F2F2F2", "#1A1A1A", "#D4D4D4", "#000000"}) {
      for (const char* id : {"light", "sepia", "dark"}) {
        const ReaderTheme& t = th(id);
        for (const QColor& c : {t.background, t.surface, t.altRow, t.text, t.muted, t.border, t.accent, t.accentText}) {
          QVERIFY2(hex(c) != QString::fromLatin1(bad), id);
        }
      }
    }
  }
  void selectionIsNeverQtBlue() {
    for (const ReaderTheme& t : readerThemes()) {
      QVERIFY2(!blueish(t.accent), qPrintable(t.id));
      QVERIFY2(!blueish(paletteForTheme(t).color(QPalette::Highlight)), qPrintable(t.id));
    }
    for (const char* id : {"light", "sepia", "dark"}) {
      const ReaderTheme& t = th(id);
      QVERIFY(t.accent.red() > t.accent.blue());  // russet / brown: red leads blue
      // the selected text stays readable on the selection colour
      QVERIFY2(qAbs(t.accentText.lightness() - t.accent.lightness()) > 80, id);
    }
  }
  void paletteFollowsTheTheme() {
    for (const ReaderTheme& t : readerThemes()) {
      const QPalette p = paletteForTheme(t);
      QCOMPARE(p.color(QPalette::Window), t.surface);
      QCOMPARE(p.color(QPalette::Base), t.background);
      QCOMPARE(p.color(QPalette::AlternateBase), t.altRow);
      QCOMPARE(p.color(QPalette::Text), t.text);
      QCOMPARE(p.color(QPalette::Highlight), t.accent);
      QCOMPARE(p.color(QPalette::HighlightedText), t.accentText);
      QCOMPARE(p.color(QPalette::Mid), t.border);
    }
  }
  void readerPageIsTheBase() {
    // the reading page colours (background, text) come from the theme: no pure white page in light
    QCOMPARE(hex(th("light").background), QStringLiteral("#FBF8F0"));
    QCOMPARE(hex(th("dark").background), QStringLiteral("#1B1612"));
    QVERIFY(th("dark").isDark());
    QVERIFY(!th("light").isDark());
    QVERIFY(!th("sepia").isDark());
  }
  void darkSpreadHasAGutterShadowAndAPageEdge() {
    const ReaderTheme& d = th("dark");
    QCOMPARE(d.gutterPx, 30);
    QCOMPARE(d.gutterShadow, QColor(0, 0, 0, 89));          // rgba(0,0,0,.35)
    QVERIFY(qAbs(d.gutterShadow.alphaF() - 0.35) < 0.005);
    QCOMPARE(hex(d.pageEdge), QStringLiteral("#3A2214"));  // 1 px page edge
    QCOMPARE(cssRgba(d.gutterShadow), QStringLiteral("rgba(0, 0, 0, 0.35)"));
    for (const char* id : {"light", "sepia", "zterminal"}) {  // the others keep a plain spread
      QCOMPARE(th(id).gutterShadow.alpha(), 0);
      QCOMPARE(th(id).pageEdge.alpha(), 0);
    }
  }
  void stylesheetUsesWarmBorders() {
    const QString css = styleSheetForTheme(th("dark"));
    QVERIFY(css.contains(QStringLiteral("#3a2214")));
    QVERIFY(css.contains(QStringLiteral("#1b1612")));
    QVERIFY(!css.contains(QStringLiteral("#2b2b2b")));
  }
};

QTEST_MAIN(TstReaderTheme)
#include "tst_reader_theme.moc"
