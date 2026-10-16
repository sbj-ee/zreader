#pragma once

#include <QMetaType>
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
  bool paged = false;                             // paginated columns instead of continuous scroll
  int columns = 1;                                // pages per spread in paged mode (1 or 2)
  QString turnStyle = QStringLiteral("curl");     // page turn in paged mode: curl, slide, fade or none
  QString turnSpeed = QStringLiteral("normal");   // slow, normal or fast
  bool reduceMotion = false;                      // a 150 ms cross-fade instead of any movement

  static ReaderSettings load(QSettings& s);
  void save(QSettings& s) const;
  bool operator==(const ReaderSettings& o) const;
  // Clamps every value to its allowed range.
  void sanitize();
};

}  // namespace zreader

Q_DECLARE_METATYPE(zreader::ReaderSettings)
