#include "AppIcon.hpp"

#include <QString>

// Q_INIT_RESOURCE must run at global scope (not in a namespace, not anonymous): the resource lives in a static
// library, so it has to be pulled in explicitly.
static void initIconResources() {
  Q_INIT_RESOURCE(zreader_icons);
}

namespace zreader {

QIcon appIcon() {
  static const QIcon icon = [] {
    initIconResources();
    QIcon i;
    for (int size : {16, 32, 48, 64, 128, 256, 512}) {
      i.addFile(QStringLiteral(":/icons/zreader-%1.png").arg(size), QSize(size, size));
    }
    return i;
  }();
  return icon;
}

}  // namespace zreader
