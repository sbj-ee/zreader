#include "MathJaxAssets.hpp"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

#ifndef ZREADER_SOURCE_DIR
#define ZREADER_SOURCE_DIR ""
#endif

namespace zreader {

namespace {
QMutex g_mutex;
QString g_cachedPath;
QString g_cachedScript;
bool g_haveCache = false;
}  // namespace

QString mathJaxDirectory() {
  if (qEnvironmentVariableIsSet("ZREADER_MATHJAX_DIR")) {
    const QString d = qEnvironmentVariable("ZREADER_MATHJAX_DIR");
    return QFileInfo(QDir(d).filePath(QStringLiteral("mml-svg.js"))).isFile() ? QDir(d).absolutePath() : QString();
  }
  const QString bin = QCoreApplication::applicationDirPath();
  const QStringList candidates = {
      bin + QStringLiteral("/../share/zreader/mathjax"),
      bin + QStringLiteral("/../Resources/mathjax"),
      bin + QStringLiteral("/mathjax"),
      QStringLiteral(ZREADER_SOURCE_DIR "/third_party/mathjax"),
  };
  for (const QString& c : candidates) {
    if (!c.startsWith(QLatin1Char('/')) && c.isEmpty()) {
      continue;
    }
    if (QFileInfo(QDir(c).filePath(QStringLiteral("mml-svg.js"))).isFile()) {
      return QDir(c).absolutePath();
    }
  }
  return QString();
}

QString mathJaxScriptPath() {
  const QString d = mathJaxDirectory();
  return d.isEmpty() ? QString() : QDir(d).filePath(QStringLiteral("mml-svg.js"));
}

QString readerMathJaxScript() {
  QMutexLocker lock(&g_mutex);
  const QString path = mathJaxScriptPath();
  if (path.isEmpty()) {
    return QString();
  }
  if (g_haveCache && g_cachedPath == path) {
    return g_cachedScript;
  }
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return QString();
  }
  const QString source = QString::fromUtf8(f.readAll());
  // Everything runs in our isolated world. Nothing is typeset at start-up; the page calls typesetMath().
  g_cachedScript =
      QStringLiteral("window.MathJax = {startup: {typeset: false}, loader: {load: []},"
                     " options: {enableMenu: false, enableAssistiveMml: false}, svg: {fontCache: 'none'}};\n") +
      source + QStringLiteral("\n;window.__zr && window.__zr.typesetMath();");
  g_cachedPath = path;
  g_haveCache = true;
  return g_cachedScript;
}

bool chapterBytesHaveMath(const QByteArray& bytes) {
  // <math ...> or a prefixed <mml:math ...>
  return bytes.contains("<math") || bytes.contains(":math");
}

}  // namespace zreader
