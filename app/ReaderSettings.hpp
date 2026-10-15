#pragma once

#include <QJsonObject>
#include <QSettings>
#include <QString>

namespace zreader {

// How the reading view looks. The colours come from the app theme (themeId).
struct ReaderSettings {
  QString themeId = QStringLiteral("light");
  QString fontFamily = QStringLiteral("Serif");  // a CSS family name or generic
  int fontSize = 19;                              // px
  double lineHeight = 1.6;
  int margin = 14;                                // side margin, in vw (0..30)
  bool publisherStyles = false;                   // keep the book's own fonts and colours

  static ReaderSettings load(QSettings& s);
  void save(QSettings& s) const;
  bool operator==(const ReaderSettings& o) const;
  // Clamps every value to its allowed range.
  void sanitize();
};

}  // namespace zreader
