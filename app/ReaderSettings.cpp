#include "ReaderSettings.hpp"

#include <algorithm>

namespace zreader {

ReaderSettings ReaderSettings::load(QSettings& s) {
  ReaderSettings r;
  r.themeId = s.value(QStringLiteral("reader/theme"), r.themeId).toString();
  r.fontFamily = s.value(QStringLiteral("reader/fontFamily"), r.fontFamily).toString();
  r.fontSize = s.value(QStringLiteral("reader/fontSize"), r.fontSize).toInt();
  r.lineHeight = s.value(QStringLiteral("reader/lineHeight"), r.lineHeight).toDouble();
  r.margin = s.value(QStringLiteral("reader/margin"), r.margin).toInt();
  r.publisherStyles = s.value(QStringLiteral("reader/publisherStyles"), r.publisherStyles).toBool();
  r.sanitize();
  return r;
}

void ReaderSettings::save(QSettings& s) const {
  s.setValue(QStringLiteral("reader/theme"), themeId);
  s.setValue(QStringLiteral("reader/fontFamily"), fontFamily);
  s.setValue(QStringLiteral("reader/fontSize"), fontSize);
  s.setValue(QStringLiteral("reader/lineHeight"), lineHeight);
  s.setValue(QStringLiteral("reader/margin"), margin);
  s.setValue(QStringLiteral("reader/publisherStyles"), publisherStyles);
}

bool ReaderSettings::operator==(const ReaderSettings& o) const {
  return themeId == o.themeId && fontFamily == o.fontFamily && fontSize == o.fontSize &&
         lineHeight == o.lineHeight && margin == o.margin && publisherStyles == o.publisherStyles;
}

void ReaderSettings::sanitize() {
  fontSize = std::clamp(fontSize, 8, 64);
  lineHeight = std::clamp(lineHeight, 1.0, 3.0);
  margin = std::clamp(margin, 0, 30);
  if (fontFamily.trimmed().isEmpty()) {
    fontFamily = QStringLiteral("Serif");
  }
}

}  // namespace zreader
