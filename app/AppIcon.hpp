#pragma once

#include <QIcon>

namespace zreader {

// The zreader icon (page fold, green Z), built from the PNG sizes compiled into the app (16 ... 512 px), so it
// works from the build tree as well as from an installed copy.
QIcon appIcon();

}  // namespace zreader
