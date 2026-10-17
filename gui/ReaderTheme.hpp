#pragma once

#include "InfinitySpinner.hpp"

#include <QColor>
#include <QList>
#include <QPalette>
#include <QString>

namespace zreader {

// A colour theme for the whole app (library, panels) and for the reading view.
// Built in: light, sepia and dark (warm "Long Room" chrome: Designer's v2.1 palettes, never pure white or black, a
// russet selection, no Qt blue) and "zterminal" (the zterminal/zwriter palette: black background, the xterm light
// grey text and zterminal's green; kept as built).
struct ReaderTheme {
  QString id;    // stable settings key
  QString name;  // shown in menus
  QColor background;  // reading page and list views (the "base")
  QColor surface;     // window, toolbars, panels
  QColor altRow;      // alternate rows of the list views
  QColor text;
  QColor muted;       // secondary text
  QColor link;
  QColor border;
  QColor accent;      // selection / highlights
  QColor accentText;  // text on the accent colour
  SpinnerTheme spinner = SpinnerTheme::Light;
  // Two-page spread: a shadow either side of the gutter (gutterPx wide, fading to nothing) and a 1 px page edge in the
  // gutter, so the spread reads as two pages. Alpha 0 = none (light, sepia and zterminal have neither). Dark has both.
  QColor gutterShadow = QColor(0, 0, 0, 0);
  QColor pageEdge = QColor(0, 0, 0, 0);
  int gutterPx = 30;

  bool isDark() const { return background.lightness() < 128; }
  // The highlight colour with this name (yellow, green, blue, pink, orange) as drawn over this theme's page:
  // translucent, so the text keeps its own colour; weaker on dark pages so light text stays readable.
  QColor highlight(const QString& colorName) const;
  // The opaque swatch of the same colour (menus, list markers).
  static QColor swatch(const QString& name);
};

const QList<ReaderTheme>& readerThemes();
// The theme with this id; the light theme when unknown.
const ReaderTheme& readerThemeById(const QString& id);
QString defaultThemeId();

QPalette paletteForTheme(const ReaderTheme& theme);
// A small stylesheet for the bits a palette does not cover (tool tips, panel borders).
QString styleSheetForTheme(const ReaderTheme& theme);

// "#rrggbb"
QString cssColor(const QColor& color);
// "rgba(r, g, b, a)" (alpha 0..1)
QString cssRgba(const QColor& color);

}  // namespace zreader
