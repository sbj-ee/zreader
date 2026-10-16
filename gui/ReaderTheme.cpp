#include "ReaderTheme.hpp"

namespace zreader {

namespace {

ReaderTheme make(const char* id, const char* name, const char* bg, const char* surface, const char* text,
                 const char* muted, const char* link, const char* border, const char* accent,
                 const char* accentText, SpinnerTheme spinner) {
  ReaderTheme t;
  t.id = QString::fromLatin1(id);
  t.name = QString::fromLatin1(name);
  t.background = QColor(QLatin1String(bg));
  t.surface = QColor(QLatin1String(surface));
  t.text = QColor(QLatin1String(text));
  t.muted = QColor(QLatin1String(muted));
  t.link = QColor(QLatin1String(link));
  t.border = QColor(QLatin1String(border));
  t.accent = QColor(QLatin1String(accent));
  t.accentText = QColor(QLatin1String(accentText));
  t.spinner = spinner;
  return t;
}

}  // namespace

const QList<ReaderTheme>& readerThemes() {
  static const QList<ReaderTheme> themes = {
      make("light", "Light", "#ffffff", "#f2f2f2", "#1a1a1a", "#666666", "#0b57d0", "#d0d0d0", "#cfe2ff",
           "#101010", SpinnerTheme::Light),
      make("sepia", "Sepia", "#f4ecd8", "#e9dfc4", "#5b4636", "#8a7560", "#8a4b08", "#d3c4a3", "#e2cf9f",
           "#3b2c20", SpinnerTheme::Sepia),
      make("dark", "Dark", "#1e1e1e", "#2b2b2b", "#d4d4d4", "#9a9a9a", "#6cb6ff", "#3c3c3c", "#264f78",
           "#ffffff", SpinnerTheme::Dark),
      // zterminal's default xterm scheme: foreground 229,229,229 on black, ANSI green 0,205,0.
      make("zterminal", "zterminal", "#000000", "#101410", "#e5e5e5", "#8c8c8c", "#00cd00", "#2a3a2a",
           "#0a4a0a", "#e5ffe5", SpinnerTheme::Dark),
  };
  return themes;
}

QColor ReaderTheme::swatch(const QString& name) {
  if (name == QLatin1String("green")) {
    return QColor(0x3f, 0xae, 0x5d);
  }
  if (name == QLatin1String("blue")) {
    return QColor(0x3c, 0x8c, 0xdc);
  }
  if (name == QLatin1String("pink")) {
    return QColor(0xe0, 0x5a, 0x9a);
  }
  if (name == QLatin1String("orange")) {
    return QColor(0xe8, 0x86, 0x2a);
  }
  return QColor(0xe8, 0xc8, 0x00);  // yellow (also the fallback)
}

QColor ReaderTheme::highlight(const QString& colorName) const {
  QColor c = swatch(colorName);
  c.setAlphaF(isDark() ? 0.34 : 0.42);
  return c;
}

const ReaderTheme& readerThemeById(const QString& id) {
  for (const ReaderTheme& t : readerThemes()) {
    if (t.id == id) {
      return t;
    }
  }
  return readerThemes().first();
}

QString defaultThemeId() { return QStringLiteral("light"); }

QString cssColor(const QColor& c) { return c.name(QColor::HexRgb); }

QPalette paletteForTheme(const ReaderTheme& t) {
  QPalette p;
  p.setColor(QPalette::Window, t.surface);
  p.setColor(QPalette::WindowText, t.text);
  p.setColor(QPalette::Base, t.background);
  p.setColor(QPalette::AlternateBase, t.surface);
  p.setColor(QPalette::Text, t.text);
  p.setColor(QPalette::Button, t.surface);
  p.setColor(QPalette::ButtonText, t.text);
  p.setColor(QPalette::BrightText, t.accentText);
  p.setColor(QPalette::Highlight, t.accent);
  p.setColor(QPalette::HighlightedText, t.accentText);
  p.setColor(QPalette::ToolTipBase, t.surface);
  p.setColor(QPalette::ToolTipText, t.text);
  p.setColor(QPalette::PlaceholderText, t.muted);
  p.setColor(QPalette::Link, t.link);
  p.setColor(QPalette::LinkVisited, t.link);
  p.setColor(QPalette::Light, t.background);
  p.setColor(QPalette::Midlight, t.surface);
  p.setColor(QPalette::Mid, t.border);
  p.setColor(QPalette::Dark, t.border);
  p.setColor(QPalette::Shadow, t.border);
  p.setColor(QPalette::Disabled, QPalette::Text, t.muted);
  p.setColor(QPalette::Disabled, QPalette::WindowText, t.muted);
  p.setColor(QPalette::Disabled, QPalette::ButtonText, t.muted);
  return p;
}

QString styleSheetForTheme(const ReaderTheme& t) {
  return QStringLiteral(
             "QToolTip { color: %1; background: %2; border: 1px solid %3; }"
             "QToolBar { border: none; spacing: 4px; padding: 2px; background: %2; }"
             "QStatusBar { background: %2; color: %4; }"
             "QSplitter::handle { background: %3; }"
             "QTabWidget::pane { border: 1px solid %3; }"
             "QHeaderView::section { background: %2; color: %1; border: 0; border-right: 1px solid %3;"
             " border-bottom: 1px solid %3; padding: 3px 6px; }"
             "QLineEdit { padding: 3px; border: 1px solid %3; border-radius: 3px; background: %5; color: %1; }"
             "QMenu { border: 1px solid %3; }")
      .arg(cssColor(t.text), cssColor(t.surface), cssColor(t.border), cssColor(t.muted),
           cssColor(t.background));
}

QString cssRgba(const QColor& c) {
  return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alphaF(), 0, 'f', 2);
}

}  // namespace zreader
