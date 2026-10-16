#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

namespace zreader {

// Every colour and dimension of the Shelf view lives here, per theme, so the look can be changed in one place
// (the painting code in ShelfView.cpp uses nothing but these). Values follow the style spec
// "zreader Shelf view + page-turn style spec"; all lengths are 1x pixels (Qt scales them by the device pixel
// ratio). Warm, matte and quiet: no ornament, and never pure black or white.
struct ShelfTokens {
  QString themeId;
  bool wood = true;  // false: a flat slab (the zterminal theme has no wood)

  // ---- geometry ----
  int lipHeight = 16;          // shelf board front lip
  int lipRadius = 2;
  int topSurface = 8;          // the shelf's top surface, seen slightly from above, above the lip
  int minGapAbove = 28;        // from the top of the tallest book to the shelf above
  int surfaceInset = 2;        // books stand this far in front of the back wall (on the surface's back edge)
  int spineGap = 4;            // between spines
  int marginLeft = 24;
  int marginRight = 24;
  int widthMin = 22;           // spine width 22 + pages/20, clamped
  int widthMax = 44;
  int pagesPerWidthPx = 20;
  int wordsPerPage = 300;      // a page is taken as this many words (page counts are not stored)
  int heightMin = 150;
  int heightMax = 190;
  int heightNoData = 168;      // a book with nothing to measure
  int cornerTop = 2;
  int cornerBottom = 1;
  int titlePx = 12;            // minimum 10 (the font shrinks to fit narrow spines)
  int titleMinPx = 10;
  int authorPx = 9;
  int progressBar = 3;
  int hoverLift = 6;
  double hoverScale = 1.03;
  int hoverMs = 140;
  int brassBand = 3;
  int brassOneIn = 4;          // at most one book in this many carries the two thin brass bands
  int shadowMarginRight = 16;  // room around a spine pixmap for its cast shadow
  int shadowMarginBottom = 8;

  // ---- colours ----
  QColor appBackground;
  QColor wallTop, wallBottom;       // back wall behind the books
  QColor wallInnerShadow;           // over the first 40 px beneath each shelf above
  int wallInnerShadowHeight = 40;
  QColor shelfTopBack, shelfTopFront;  // top surface, lighter toward the front
  QColor lip, lipTopEdge, lipBottomEdge;
  QColor lipGlow;                   // zterminal only (alpha 0 elsewhere)
  QColor underShadow = QColor(0, 0, 0, 89);  // 10 px below the lip, alpha .35 fading to 0
  int underShadowHeight = 10;
  QColor grainLight = QColor(0xA9, 0x74, 0x4A), grainDark = QColor(0x1C, 0x0F, 0x06);
  double grainAlpha = 0.06;         // wood grain overlay (horizontal, stretched 12:1); 0 = none
  double wallNoiseAlpha = 0.04;     // fine paper/linen noise on the wall

  QList<QColor> spines;             // fills, picked by a hash of the book id
  QList<bool> spineTextDark;        // true: use textOnLight on this fill
  QColor textOnDark;                // text on the dark fills
  QColor textOnLight;               // text on the tan and cream fills
  QColor authorOnDark, authorOnLight;
  double authorOpacity = 0.70;
  QColor spineOutline;              // zterminal panel outline (alpha 0 elsewhere)
  QColor brass = QColor(0xB9, 0x8A, 0x2E);
  QColor spineLeftHighlight = QColor(255, 255, 255, 31);  // 2 px, .12
  QColor spineRightShadow = QColor(0, 0, 0, 71);          // 3 px, .28
  int spineLeftHighlightPx = 2;
  int spineRightShadowPx = 3;
  double lightenTop = 106;          // % : face gradient from lighter(106) at the top ...
  double darkenBottom = 110;        // ... to darker(110) at the bottom
  QColor contactShadow = QColor(0, 0, 0, 89);   // under each book on the shelf top, alpha .35
  QColor castShadow = QColor(40, 22, 10, 71);   // on the back wall, x +5, blur 10, alpha .28
  int castShadowDx = 5;
  int castShadowBlur = 10;
  QColor hoverShadow = QColor(0, 0, 0, 89);     // wider while pulled forward (blur 14, alpha .35)
  int hoverShadowBlur = 14;
  QColor progressTrack = QColor(0, 0, 0, 64);   // alpha .25
  QColor progressFill = QColor(0x00, 0xCD, 0x00);  // the family accent, all themes
  QColor selectionOutline;          // the theme's accent
  QColor selectionRing;             // a thin light ring outside it, so a selected dark spine stands out on the wall
  QStringList titleFonts;           // families, first available wins
  bool titleUppercase = false;
  bool authorUppercase = true;
  bool monospace = false;
};

// The tokens of a theme id ("light", "sepia", "dark", "zterminal"); light when unknown.
const ShelfTokens& shelfTokens(const QString& themeId);
// The same for a literal id (also keeps GCC 13's -Wdangling-reference quiet: no temporary QString is involved).
const ShelfTokens& shelfTokens(const char* themeId);

// Every colour, size and timing of the page turn lives here, per theme (see PageTurn.cpp, which uses nothing
// else). Values follow the page-turn section of the style spec; lengths are 1x pixels. Matte paper, no ornament.
struct PageTurnTokens {
  QString themeId;

  // ---- timing ----
  int durationMs = 450;         // the curl and the slide (before the speed setting)
  int fadeStyleMs = 300;        // the Fade style (before the speed setting)
  int reducedMotionMs = 150;    // reduced motion: a plain cross-fade, no curl
  int snapBackMs = 200;         // a drag released before the threshold goes back
  int minSettleMs = 120;        // the shortest finish of a drag released past the threshold
  double commitThreshold = 0.35;  // released past this fraction of the turn: it completes
  // cubic-bezier(.45, .05, .25, 1)
  double bezierX1 = 0.45, bezierY1 = 0.05, bezierX2 = 0.25, bezierY2 = 1.0;

  // ---- geometry ----
  double curlRadiusFrac = 0.12;  // curl radius as a fraction of the page width (sets the lit crest)
  int bandPx = 40;               // shaded band across the curl
  int edgeShadowPx = 60;         // shadow cast onto the page beneath, shrinks as the turn completes
  int gutterPx = 30;             // shadow either side of the centre gutter (two-page mode only)
  int stackLines = 4;            // 3-4 px of page-stack lines on the outer edges
  double lift = 0.45;            // how far the held corner rises while it travels (fraction of the page height)

  // ---- colours ----
  QColor front;          // paper of the turning page
  QColor text;           // text colour on it
  QColor back;           // the back of the curling page
  double ghostOpacity = 0.12;  // the page text showing through the back, mirrored
  QColor crestHighlight; // the lit crest of the curl
  QColor curlShadow;     // the trailing side of the curl band
  QColor edgeShadow;     // cast onto the page beneath
  QColor hairline;       // 1 px line at the turning edge
  QColor stackLineA;     // page-stack lines, alternating
  QColor stackLineB;
  QColor gutterShadow;   // at the gutter, fading to nothing over gutterPx
};

// The page-turn tokens of a theme id ("light", "sepia", "dark", "zterminal"); light when unknown.
const PageTurnTokens& pageTurnTokens(const QString& themeId);
const PageTurnTokens& pageTurnTokens(const char* themeId);

}  // namespace zreader
