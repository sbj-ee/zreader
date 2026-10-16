#include "Version.hpp"

#include "zreader_version.hpp"

namespace zreader {

QString versionString() {
  return QStringLiteral(ZREADER_VERSION);
}

}  // namespace zreader
