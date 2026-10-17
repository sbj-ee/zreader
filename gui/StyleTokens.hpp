#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>

namespace zreader {

// Every colour and dimension of the Shelf view lives here, per theme, so the look can be changed in one place
// (the painting code in ShelfView.cpp uses nothing but these). Values follow the Designer's final v2 "Long Room"
// spec (zreader-shelf-pageturn-style-spec.md, sections 1 and 3); all lengths are 1x pixels (Qt scales them by the
// device pixel ratio). Dark mahogany, tightly packed aged leather, warm amber light, restrained gold: matte and
// quiet, no ornament, and never pure black or white. Green (#00CD00) belongs to the zterminal theme alone.
struct ShelfTokens {
  QString themeId;
  // false: the zterminal materials (flat slabs, outlined panels, monospace, no leather, gold, amber or props)
  bool wood = true;

  // ---- the wall of bays ----
  int uprightWidth = 28;
  int bayMin = 480;            // a bay (the opening between two uprights) is 480-560 px wide when it can be
  int bayMax = 560;
  int maxBays = 4;             // 2-4 across by window width (1 on a narrow one), sharing uprights
  int minSectionRows = 4;      // each bay holds 4-6 shelf rows
  int maxSectionRows = 6;
  int rowHeight = 150;         // one shelf row at most: the opening above the board, its top surface and its front edge
  int rowHeightMin = 120;      // rows are 120-150 px: the wall's rows share the view's height, in steps of ...
  int rowHeightStep = 10;      // ... this many px, so that dragging a window edge does not redraw every spine
  int headroom = 6;            // above the tallest book
  int boardTop = 6;            // the board's top surface strip
  int boardFront = 12;         // its front edge
  int boardShadow = 10;        // shadow below the board
  int panelInnerShadowHeight = 40;
  int slotPad = 6;             // between an upright and the first / last book of a shelf
  int baseInset = 2;           // books stand this far onto the board's top surface

  // ---- spines ----
  // heights are fractions (5 steps, bottom-aligned) of the opening above a board less the headroom: 126 px in a 150 px row
  // (62 %..100 %: Designer v2.1 change 7 wanted the rows less even than the earlier 70 %..100 %)
  QList<double> heightSteps = {0.62, 0.715, 0.81, 0.905, 1.0};
  int widthMin = 14;           // width 14 + pages / 25, clamped to 14..38
  int widthMax = 38;
  int pagesPerWidthPx = 25;
  int wordsPerPage = 300;      // a page is taken as this many words (page counts are not stored)
  int gapMax = 1;              // 0 or 1 px between books (random per book)
  int leanOneIn = 3;           // a shelf with room at its end leans its last book against the one before, one shelf in this many
  double leanMinDeg = 5;
  double leanMaxDeg = 7;
  int cornerTop = 1;
  int cornerBottom = 0;
  int titlePx = 11;            // 11 px at 1x, minimum 9
  int titleMinPx = 9;
  double titleSpacingEm = 0.06;     // letter-spacing of the stamp: .06em, tightened down to .03em to fit
  double titleMinSpacingEm = 0.03;
  int titleMaxLines = 2;            // a spine wider than wideSpine may stamp the title on two lines
  int authorPx = 8;
  int wideSpine = 28;          // wider than this: an author line under the title
  int narrowSpine = 20;        // narrower than this: the title only
  int labelPercent = 40;       // about this share of books get a dark label panel behind the title
  int progressBar = 3;
  int finishedBand = 4;
  int hoverLift = 8;           // pulled 8 px toward the viewer (up the page, about its base) and scaled
  double hoverScale = 1.04;
  int hoverMs = 140;
  double hoverBrighten = 0.12;
  int hoverShadowBlur = 14;
  int contactShadowPx = 3;
  int shadowMarginBottom = 4;  // room under a spine pixmap for its contact shadow
  int letterPx = 12;
  int propWidth = 100;         // room kept on the bottom shelf, far left, for the prop
  int propHeight = 132;        // about 140 px tall in the spec; it must fit the shelf row
  int propClearance = 16;      // the Atlas (and the ladder) stand at least this far above the bottom edge of the wall
  int ladderWidth = 14;        // the ladder: two rails across this width, rungs every ladderRungPitch px
  int ladderRail = 3;          // px, one rail
  int ladderRungPitch = 28;
  double ladderLeanDeg = 12;   // leaning to the right, on the last upright of the wall

  // ---- colours: the wall ----
  QColor appBackground;
  QColor panelTop, panelBottom;       // inside back panel
  QColor panelInnerShadow;            // over the first 40 px under each board
  QColor uprightFace, uprightHighlight, uprightEdge;  // edge: zterminal's 1 px outline on both sides
  QColor uprightShadow = QColor(0, 0, 0, 115);        // 3 px on the right, .45
  double uprightGrainAlpha = 0.05;
  double uprightLighten = 104;        // top-to-bottom: lighten 4 % to darken 8 %
  double uprightDarken = 108;
  QColor boardTopSurface, boardFrontColor, boardHighlight, boardBottomEdge;
  QColor boardGlow;                   // zterminal only (alpha 0 elsewhere)
  QColor boardShadowColor = QColor(0, 0, 0, 102);     // .40
  QColor topLight;                    // warm amber (zterminal: faint green), radial from the top centre of each bay
  double topLightFraction = 0.35;     // fades to nothing over this share of the bay's height
  double vignette = 0.35;             // edges of the whole view
  QColor warmWash;                    // multiply over all spines (alpha 0 = none)

  // ---- colours: spines ----
  QList<QColor> spines;               // the palette, picked by a hash of the book id (never 3 of one colour in a row)
  int vellumIndex = -1;               // the pale one: its title uses titleOnVellum
  QColor gold, goldShadow;            // thin bands, stamped titles, progress, row letters
  double goldBandAlpha = 0.75;
  QColor titleOnVellum;
  QColor labelPanel, labelBorder;
  QColor authorColor;
  double authorOpacity = 0.70;
  QColor rowLetter;                   // includes its alpha
  QColor spineOutline;                // zterminal panel outline (alpha 0 elsewhere)
  QColor bandLine;                    // zterminal's 1 px lines at 12 % and 88 % (alpha 0 elsewhere)
  QColor rubbedEnds = QColor(0, 0, 0, 64);                 // top 4 px and bottom 4 px, .25
  QColor ridgeLight = QColor(255, 235, 190, 26);           // raised bands: 1 px light over 1 px dark
  QColor ridgeDark = QColor(0, 0, 0, 71);
  double grainAlpha = 0.05;           // noise, multiplied
  QColor rubbedPatch = QColor(255, 220, 160, 26);
  QColor spineLeftHighlight = QColor(255, 235, 190, 31);   // 2 px, .12
  QColor spineRightShadow = QColor(0, 0, 0, 89);           // 3 px, .35
  int spineLeftHighlightPx = 2;
  int spineRightShadowPx = 3;
  double lightenTop = 105;            // face gradient: lighten 5 % at the top ...
  double darkenBottom = 112;          // ... darken 12 % at the bottom
  QColor contactShadow = QColor(0, 0, 0, 102);             // .40
  QColor hoverShadow = QColor(0, 0, 0, 128);               // .50
  QColor progressTrack = QColor(0, 0, 0, 89);              // .35
  QColor progressFill;                // gold (zterminal: #00CD00)
  QColor selectionOutline;            // gold at 80 % (zterminal: #00CD00)
  QColor tipBackground, tipText, tipBorder;
  QColor emptyText;
  QStringList titleFonts;             // families, first available wins
  bool titleUppercase = false;        // (zterminal) otherwise small caps
  bool monospace = false;

  // ---- the Atlas prop (bronze, matte) ----
  bool props = true;                  // false: the theme has none
  QColor bronze, bronzeHighlight, bronzeShadow, pedestal;
  // the ladder prop (dark wood rails #3A2214, rungs #4A2C18), shown with the Atlas
  QColor ladderRailColor = QColor("#3A2214");
  QColor ladderRungColor = QColor("#4A2C18");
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
