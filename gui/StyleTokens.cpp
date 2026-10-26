#include "StyleTokens.hpp"

namespace zreader {

namespace {

QColor c(const char* hex) { return QColor(QString::fromLatin1(hex)); }
QColor rgba(int r, int g, int b, double a) { return QColor(r, g, b, int(a * 255 + 0.5)); }
QColor withAlpha(const char* hex, double a) {
  QColor col(QString::fromLatin1(hex));
  col.setAlpha(int(a * 255 + 0.5));
  return col;
}

// The "Library" base of spec section 1; the themes below override what section 3 gives them.
ShelfTokens woodBase() {
  ShelfTokens t;
  t.titleFonts = {QStringLiteral("Source Serif 4"), QStringLiteral("Georgia"), QStringLiteral("DejaVu Serif"),
                  QStringLiteral("serif")};
  t.appBackground = c("#EFE6D2");
  t.panelTop = c("#1E120A");
  t.panelBottom = c("#2A1A0F");
  t.panelInnerShadow = rgba(0, 0, 0, 0.35);
  t.uprightFace = c("#3A2214");
  t.uprightHighlight = c("#5A3A24");
  t.boardTopSurface = c("#4A2C18");
  t.boardFrontColor = c("#33200F");
  t.boardHighlight = c("#6B4630");
  t.boardBottomEdge = c("#1A0D06");
  t.boardGlow = QColor(0, 0, 0, 0);
  t.uprightEdge = QColor(0, 0, 0, 0);
  t.topLight = rgba(255, 176, 80, 0.28);
  t.vignette = 0.35;
  t.warmWash = rgba(0xFF, 0xB3, 0x5A, 0.06);
  t.spines = {c("#A8744A"), c("#8C5430"), c("#B58A5A"), c("#4E2E1A"), c("#6B3E22"),
              c("#5A2220"), c("#C9B084"), c("#5B4A2A"), c("#8A4A2A"), c("#3A2214")};
  t.vellumIndex = 6;
  t.gold = c("#C9A24A");
  t.goldShadow = c("#7A5A1E");
  t.titleOnVellum = c("#6B4A1C");
  t.labelPanel = c("#2E1A0E");
  t.labelBorder = withAlpha("#A8832F", 0.60);
  t.authorColor = c("#C9A24A");
  t.rowLetter = withAlpha("#C9A24A", 0.85);
  t.spineOutline = QColor(0, 0, 0, 0);
  t.bandLine = QColor(0, 0, 0, 0);
  t.progressFill = c("#C9A24A");
  t.selectionOutline = withAlpha("#C9A24A", 0.80);
  t.tipBackground = c("#2A180D");
  t.tipText = c("#EAD9A8");
  t.tipBorder = withAlpha("#A8832F", 0.60);
  t.emptyText = c("#EAD9A8");
  t.bronze = c("#7A5A2E");
  t.bronzeHighlight = c("#B08A4A");
  t.bronzeShadow = c("#2E1F0E");
  t.pedestal = c("#2E1A0E");
  return t;
}

ShelfTokens makeLight() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("light");
  t.appBackground = c("#EFE6D2");
  t.uprightFace = c("#6B4630");
  t.uprightHighlight = c("#8A5E3A");
  t.boardTopSurface = c("#7A5233");
  t.boardFrontColor = c("#5A3A22");
  t.boardHighlight = c("#8F6644");
  t.boardBottomEdge = c("#33200F");
  t.panelTop = c("#4A3222");
  t.panelBottom = c("#5A3E2A");
  t.topLight = rgba(255, 196, 110, 0.20);
  t.vignette = 0.18;
  // about 10 % brighter
  t.spines = {c("#B88458"), c("#9E6238"), c("#C99C6A"), c("#5E3A22"), c("#7B4A2B"),
              c("#6A2A28"), c("#D8C494"), c("#6B5A36"), c("#9C5A36"), c("#4A2E1C")};
  t.gold = c("#D4AE55");
  t.authorColor = t.gold;
  t.rowLetter = withAlpha("#E3C878", 0.85);
  t.progressFill = t.gold;
  t.selectionOutline = withAlpha("#D4AE55", 0.80);
  return t;
}

ShelfTokens makeSepia() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("sepia");
  t.appBackground = c("#E2D2AC");
  t.uprightFace = c("#5A3A22");
  t.uprightHighlight = c("#7A5436");
  t.boardTopSurface = c("#5F3E24");
  t.boardFrontColor = c("#402614");
  t.boardHighlight = c("#7D573A");
  t.boardBottomEdge = c("#2A190F");
  t.panelTop = c("#3E2817");
  t.panelBottom = c("#4C321D");
  t.topLight = rgba(255, 180, 90, 0.24);
  // duller
  t.spines = {c("#A3825A"), c("#85583A"), c("#AD8C62"), c("#51361F"), c("#66432A"),
              c("#55302A"), c("#CDBA8E"), c("#5F5233"), c("#84533A"), c("#3F2B1B")};
  t.gold = c("#BE9B4E");
  t.authorColor = t.gold;
  t.rowLetter = withAlpha("#BE9B4E", 0.90);
  t.progressFill = t.gold;
  t.selectionOutline = withAlpha("#BE9B4E", 0.80);
  return t;
}

ShelfTokens makeDark() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("dark");
  t.appBackground = c("#130B06");
  t.uprightFace = c("#2A180D");
  t.uprightHighlight = c("#4A2E1A");
  t.boardTopSurface = c("#3A2212");
  t.boardFrontColor = c("#26150A");
  t.boardHighlight = c("#4A2E1A");
  t.boardBottomEdge = c("#120A04");
  t.panelTop = c("#130B06");
  t.panelBottom = c("#1C110A");
  t.panelInnerShadow = rgba(0, 0, 0, 0.45);
  t.topLight = rgba(255, 170, 70, 0.18);  // softer, candle-like
  t.vignette = 0.45;
  // about 20 % darker
  t.spines = {c("#8A5F3B"), c("#70431F"), c("#94704A"), c("#3E2414"), c("#55311A"),
              c("#471B19"), c("#A8956C"), c("#4A3C22"), c("#6F3A21"), c("#2B1A0F")};
  t.gold = c("#B8933F");
  t.authorColor = t.gold;
  t.titleOnVellum = c("#4A3312");
  t.rowLetter = withAlpha("#D9B860", 0.85);
  t.progressFill = t.gold;
  t.selectionOutline = withAlpha("#B8933F", 0.80);
  return t;
}

ShelfTokens makeZterminal() {
  ShelfTokens t;
  t.themeId = QStringLiteral("zterminal");
  t.wood = false;
  t.props = false;
  t.appBackground = c("#0D1117");
  t.panelTop = c("#0A0E11");
  t.panelBottom = c("#0D1117");
  t.panelInnerShadow = rgba(0, 0, 0, 0.35);
  t.uprightFace = c("#10161E");
  t.uprightHighlight = QColor(0, 0, 0, 0);
  t.uprightEdge = rgba(0, 205, 0, 0.25);
  t.uprightShadow = QColor(0, 0, 0, 0);
  t.uprightGrainAlpha = 0;
  t.uprightLighten = 100;
  t.uprightDarken = 100;
  t.boardTopSurface = c("#1B2230");  // a flat slab
  t.boardFrontColor = c("#0A0E11");
  t.boardHighlight = rgba(0, 205, 0, 0.35);
  t.boardBottomEdge = c("#0A0E11");
  t.boardGlow = rgba(0, 205, 0, 0.18);
  t.boardShadowColor = rgba(0, 0, 0, 0.40);
  t.topLight = rgba(0, 205, 0, 0.08);
  t.vignette = 0.35;
  t.warmWash = QColor(0, 0, 0, 0);
  t.spines = {c("#141B24"), c("#1C2733"), c("#162A1E"), c("#1F2A36"), c("#1A2430"), c("#1B3326")};
  t.vellumIndex = -1;
  t.gold = c("#00CD00");
  t.goldShadow = QColor(0, 0, 0, 0);
  t.titleOnVellum = t.gold;
  t.labelPanel = QColor(0, 0, 0, 0);
  t.labelBorder = QColor(0, 0, 0, 0);
  t.authorColor = c("#7DDE92");
  t.authorOpacity = 0.80;
  t.rowLetter = rgba(0, 205, 0, 0.80);
  t.spineOutline = rgba(0, 205, 0, 0.35);
  t.bandLine = rgba(0, 205, 0, 0.50);
  t.rubbedEnds = QColor(0, 0, 0, 0);
  t.ridgeLight = QColor(0, 0, 0, 0);
  t.ridgeDark = QColor(0, 0, 0, 0);
  t.grainAlpha = 0;
  t.rubbedPatch = QColor(0, 0, 0, 0);
  t.spineLeftHighlight = QColor(0, 0, 0, 0);
  t.spineRightShadow = rgba(0, 0, 0, 0.35);
  t.lightenTop = 100;
  t.darkenBottom = 100;
  t.labelPercent = 0;
  t.leanOneIn = 3;
  t.progressFill = c("#00CD00");
  t.selectionOutline = c("#00CD00");
  t.tipBackground = c("#0A0E11");
  t.tipText = c("#CDEBCD");
  t.tipBorder = rgba(0, 205, 0, 0.35);
  t.emptyText = c("#CDEBCD");
  t.titleFonts = {QStringLiteral("JetBrains Mono"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("monospace")};
  t.titleUppercase = true;
  t.monospace = true;
  t.bronze = t.bronzeHighlight = t.bronzeShadow = t.pedestal = QColor(0, 0, 0, 0);
  return t;
}

// ---- page turn ----

PageTurnTokens turnBase() {
  PageTurnTokens t;
  t.crestHighlight = rgba(255, 255, 255, 0.55);
  t.edgeShadow = rgba(0, 0, 0, 0.28);
  t.gutterShadow = rgba(0, 0, 0, 0.18);
  return t;
}

PageTurnTokens turnLight() {
  PageTurnTokens t = turnBase();
  t.themeId = QStringLiteral("light");
  t.front = c("#FBF8F0");
  t.text = c("#2B2118");
  t.back = c("#E9DFC4");
  t.ghostOpacity = 0.12;
  t.curlShadow = rgba(60, 35, 15, 0.26);
  t.hairline = c("#D8C79A");
  t.stackLineA = c("#D8C79A");
  t.stackLineB = c("#CBB88A");
  return t;
}

PageTurnTokens turnSepia() {
  PageTurnTokens t = turnBase();
  t.themeId = QStringLiteral("sepia");
  t.front = c("#F1E4C3");
  t.text = c("#3B2A18");
  t.back = c("#DECCA0");
  t.ghostOpacity = 0.12;
  t.curlShadow = rgba(70, 40, 15, 0.30);
  t.hairline = c("#D8C79A");
  t.stackLineA = c("#D8C79A");
  t.stackLineB = c("#CBB88A");
  return t;
}

PageTurnTokens turnDark() {
  PageTurnTokens t = turnBase();
  t.themeId = QStringLiteral("dark");
  t.front = c("#221C16");
  t.text = c("#E8DCC0");
  t.back = c("#2C241C");
  t.ghostOpacity = 0.10;
  t.crestHighlight = rgba(255, 240, 200, 0.18);
  t.edgeShadow = rgba(0, 0, 0, 0.55);
  t.curlShadow = rgba(0, 0, 0, 0.45);  // not in the spec: between the light themes and the edge shadow
  t.hairline = c("#3A3026");           // not in the spec
  t.stackLineA = c("#3A3026");
  t.stackLineB = c("#2C241C");
  return t;
}

PageTurnTokens turnZterminal() {
  PageTurnTokens t = turnBase();
  t.themeId = QStringLiteral("zterminal");
  t.front = c("#0D1117");
  t.text = c("#CDEBCD");
  t.back = c("#101820");
  t.ghostOpacity = 0.10;
  t.crestHighlight = rgba(0, 205, 0, 0.25);
  t.edgeShadow = rgba(0, 0, 0, 0.55);
  t.curlShadow = rgba(0, 0, 0, 0.45);  // not in the spec
  t.hairline = rgba(0, 205, 0, 0.35);
  t.stackLineA = rgba(0, 205, 0, 0.35);
  t.stackLineB = rgba(0, 205, 0, 0.18);  // not in the spec
  return t;
}

}  // namespace

const ShelfTokens& shelfTokens(const QString& themeId) {
  static const ShelfTokens light = makeLight();
  static const ShelfTokens sepia = makeSepia();
  static const ShelfTokens dark = makeDark();
  static const ShelfTokens zterm = makeZterminal();
  if (themeId == QLatin1String("sepia")) {
    return sepia;
  }
  if (themeId == QLatin1String("dark")) {
    return dark;
  }
  if (themeId == QLatin1String("zterminal")) {
    return zterm;
  }
  return light;
}

const ShelfTokens& shelfTokens(const char* themeId) { return shelfTokens(QString::fromLatin1(themeId)); }

const PageTurnTokens& pageTurnTokens(const QString& themeId) {
  static const PageTurnTokens light = turnLight();
  static const PageTurnTokens sepia = turnSepia();
  static const PageTurnTokens dark = turnDark();
  static const PageTurnTokens zterm = turnZterminal();
  if (themeId == QLatin1String("sepia")) {
    return sepia;
  }
  if (themeId == QLatin1String("dark")) {
    return dark;
  }
  if (themeId == QLatin1String("zterminal")) {
    return zterm;
  }
  return light;
}

const PageTurnTokens& pageTurnTokens(const char* themeId) { return pageTurnTokens(QString::fromLatin1(themeId)); }

namespace {
PdfTokens pdfMake(const char* id, const char* surround, const char* border, QColor shadow, QColor selection,
                  QColor hit, QColor current, const char* label, QColor labelBack) {
  PdfTokens t;
  t.themeId = QString::fromLatin1(id);
  t.surround = QColor(QLatin1String(surround));
  t.pageBorder = QColor(QLatin1String(border));
  t.pageShadow = shadow;
  t.selection = selection;
  t.searchHit = hit;
  t.currentHit = current;
  t.pageLabel = QColor(QLatin1String(label));
  t.pageLabelBack = labelBack;
  return t;
}
}  // namespace

const PdfTokens& pdfTokens(const QString& themeId) {
  // Paper (light): a warm grey-tan desk under white pages, the theme's russet for selection.
  static const PdfTokens light = pdfMake("light", "#E4D9C0", "#D8C79A", QColor(43, 33, 24, 46),
                                         QColor(140, 84, 48, 77), QColor(242, 193, 78, 110), QColor(140, 84, 48, 110),
                                         "#F6EBCB", QColor(43, 33, 24, 200));
  static const PdfTokens sepia = pdfMake("sepia", "#D9C69C", "#CBB88A", QColor(59, 42, 24, 56),
                                         QColor(107, 62, 34, 77), QColor(242, 193, 78, 110), QColor(107, 62, 34, 110),
                                         "#F1E4C3", QColor(59, 42, 24, 200));
  // Night (dark): the original pages on the dark room colour; no inversion (Stephen, 2026-10-26).
  static const PdfTokens dark = pdfMake("dark", "#130B06", "#3A2214", QColor(0, 0, 0, 153), QColor(107, 62, 34, 102),
                                        QColor(242, 193, 78, 110), QColor(107, 62, 34, 140), "#E8DCC0",
                                        QColor(30, 21, 16, 220));
  static const PdfTokens zterm = pdfMake("zterminal", "#000000", "#2A3A2A", QColor(0, 0, 0, 153),
                                         QColor(0, 205, 0, 70), QColor(0, 205, 0, 80), QColor(0, 205, 0, 130),
                                         "#E5E5E5", QColor(16, 20, 16, 220));
  if (themeId == QLatin1String("sepia")) {
    return sepia;
  }
  if (themeId == QLatin1String("dark")) {
    return dark;
  }
  if (themeId == QLatin1String("zterminal")) {
    return zterm;
  }
  return light;
}

}  // namespace zreader
