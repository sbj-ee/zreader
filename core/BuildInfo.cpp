#include "BuildInfo.hpp"

#include "Version.hpp"
#include "zreader_build_info.hpp"

#include <QRegularExpression>

namespace zreader {

QString normalizeCommitLabel(const QString& raw) {
  const QString s = raw.trimmed().toLower();
  if (s == QLatin1String("tarball")) {
    return s;
  }
  static const QRegularExpression re(QStringLiteral("^([0-9a-f]{7,40})(-dirty)?$"));
  const QRegularExpressionMatch m = re.match(s);
  if (!m.hasMatch()) {
    return QStringLiteral("tarball");
  }
  return m.captured(1).left(7) + m.captured(2);
}

bool isValidCommitLabel(const QString& label) {
  static const QRegularExpression re(QStringLiteral("^(?:[0-9a-f]{7}(?:-dirty)?|tarball)$"));
  return re.match(label).hasMatch();
}

QString formatVersionLabel(const QString& version, const QString& commitLabel) {
  return QStringLiteral("%1 (%2)").arg(version, normalizeCommitLabel(commitLabel));
}

QString formatWindowTitle(const QString& version, const QString& commitLabel, const QString& bookTitle) {
  const QString app = QStringLiteral("zreader %1").arg(formatVersionLabel(version, commitLabel));
  return bookTitle.isEmpty() ? app : QStringLiteral("%1 — %2").arg(bookTitle, app);
}

QString buildCommitLabel() { return normalizeCommitLabel(QStringLiteral(ZREADER_GIT_COMMIT)); }

QString buildVersionLabel() { return formatVersionLabel(versionString(), buildCommitLabel()); }

QString buildWindowTitle(const QString& bookTitle) {
  return formatWindowTitle(versionString(), buildCommitLabel(), bookTitle);
}

}  // namespace zreader
