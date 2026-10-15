#include "Version.hpp"

#include "version.hpp"

namespace zreader {

QString versionString() {
  return QStringLiteral(ZREADER_VERSION);
}

}  // namespace zreader
