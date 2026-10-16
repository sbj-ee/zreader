#include "StyleTokens.hpp"

namespace zreader {

namespace {

QColor c(const char* hex) { return QColor(QString::fromLatin1(hex)); }
QColor rgba(int r, int g, int b, double a) { return QColor(r, g, b, int(a * 255 + 0.5)); }

ShelfTokens woodBase() {
  ShelfTokens t;
  t.titleFonts = {QStringLiteral("Source Serif 4"), QStringLiteral("Georgia"), QStringLiteral("DejaVu Serif"),
                  QStringLiteral("serif")};
  t.textOnDark = c("#EAD9A8");
  t.textOnLight = c("#3A2410");
  t.authorOnDark = t.textOnDark;
  t.authorOnLight = t.textOnLight;
  t.spineOutline = QColor(0, 0, 0, 0);
  t.lipGlow = QColor(0, 0, 0, 0);
  // burgundy, forest, navy, tan, brown, slate, cream, rust: dark text colours on tan (4th) and cream (7th)
  t.spineTextDark = {false, false, false, true, false, false, true, false};
  return t;
}

ShelfTokens makeLight() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("light");
  t.appBackground = c("#EFE6D2");
  t.wallTop = c("#D2BC91");
  t.wallBottom = c("#BFA777");
  t.wallInnerShadow = rgba(60, 35, 15, 0.22);
  t.shelfTopBack = c("#6B4426");
  t.shelfTopFront = c("#7A4E2D");
  t.lip = c("#4E3019");
  t.lipTopEdge = c("#8A5E3A");
  t.lipBottomEdge = c("#2E1B0E");
  t.spines = {c("#7A2E2E"), c("#2F4A36"), c("#2B3A55"), c("#B08B57"),
              c("#5A3A24"), c("#4A5560"), c("#E6D5A8"), c("#9A5434")};
  t.selectionOutline = c("#2B3A55");
  t.selectionRing = c("#F6EBCB");
  return t;
}

ShelfTokens makeSepia() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("sepia");
  t.appBackground = c("#E2D2AC");
  t.wallTop = c("#B99C6C");
  t.wallBottom = c("#A58859");
  t.wallInnerShadow = rgba(60, 35, 15, 0.26);
  t.shelfTopBack = c("#5C3B22");
  t.shelfTopFront = c("#6A4528");
  t.lip = c("#45291A");
  t.lipTopEdge = c("#7D573A");
  t.lipBottomEdge = c("#2A190F");
  t.spines = {c("#6F3030"), c("#3A4A34"), c("#354050"), c("#A68451"),
              c("#54392A"), c("#55575A"), c("#DCCB9C"), c("#8F5535")};
  t.selectionOutline = c("#354050");
  t.selectionRing = c("#F1E4C3");
  return t;
}

ShelfTokens makeDark() {
  ShelfTokens t = woodBase();
  t.themeId = QStringLiteral("dark");
  t.appBackground = c("#1E1510");
  t.wallTop = c("#1A110B");
  t.wallBottom = c("#26180F");
  t.wallInnerShadow = rgba(0, 0, 0, 0.45);
  t.shelfTopBack = c("#402818");
  t.shelfTopFront = c("#4A2E1A");
  t.lip = c("#33200F");
  t.lipTopEdge = c("#6B4630");
  t.lipBottomEdge = c("#1A0F08");
  t.spines = {c("#6A2828"), c("#28402F"), c("#243248"), c("#8F7046"),
              c("#4A2F1D"), c("#3F4953"), c("#CDBD92"), c("#83472B")};
  t.textOnDark = c("#E0CFA0");
  t.textOnLight = c("#2A1A0B");
  t.authorOnDark = t.textOnDark;
  t.authorOnLight = t.textOnLight;
  t.underShadow = rgba(0, 0, 0, 0.5);
  t.selectionOutline = c("#00CD00");
  t.selectionRing = c("#E0CFA0");
  return t;
}

ShelfTokens makeZterminal() {
  ShelfTokens t;
  t.themeId = QStringLiteral("zterminal");
  t.wood = false;
  t.appBackground = c("#0D1117");
  t.wallTop = c("#0A0E11");
  t.wallBottom = c("#0D1117");
  t.wallInnerShadow = rgba(0, 0, 0, 0.4);
  t.shelfTopBack = c("#1B2230");
  t.shelfTopFront = c("#1B2230");  // a flat slab
  t.lip = c("#0A0E11");
  t.lipTopEdge = rgba(0, 205, 0, 0.35);
  t.lipBottomEdge = c("#0A0E11");
  t.lipGlow = rgba(0, 205, 0, 0.18);
  t.grainAlpha = 0;
  t.wallNoiseAlpha = 0;
  t.spines = {c("#141B24"), c("#1C2733"), c("#162A1E"), c("#1F2A36"), c("#1A2430"), c("#1B3326")};
  t.spineTextDark = {false, false, false, false, false, false};
  t.textOnDark = c("#00CD00");
  t.textOnLight = c("#00CD00");
  t.authorOnDark = c("#7DDE92");
  t.authorOnLight = c("#7DDE92");
  t.authorOpacity = 0.80;
  t.spineOutline = rgba(0, 205, 0, 0.35);
  t.brassOneIn = 0;  // no trim on the terminal panels
  t.spineLeftHighlight = QColor(0, 0, 0, 0);
  t.spineRightShadow = rgba(0, 0, 0, 0.35);
  t.castShadow = rgba(0, 0, 0, 0.45);
  t.selectionOutline = c("#00CD00");
  t.selectionRing = c("#0D1117");
  t.titleFonts = {QStringLiteral("JetBrains Mono"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("monospace")};
  t.titlePx = 11;
  t.titleMinPx = 9;
  t.titleUppercase = true;
  t.authorUppercase = true;
  t.monospace = true;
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

}  // namespace zreader
