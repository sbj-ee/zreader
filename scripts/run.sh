#!/bin/sh
# Launch zreader from the build tree (building it first if needed).
#
#   scripts/run.sh                      open the app on your real library (~/.local/share/zreader)
#   scripts/run.sh book.epub ...        import these ePubs, then run
#   scripts/run.sh --data-dir DIR       use another library folder (database, books, settings)
#   scripts/run.sh --no-scan            do not scan watch folders
#
# Nothing is installed: the binary stays in build/app/zreader.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
bin="$here/build/app/zreader"
app="$here/build/app/zreader.app/Contents/MacOS/zreader"   # macOS builds a bundle
if [ -x "$app" ]; then bin="$app"; fi
if [ ! -x "$bin" ]; then
  cmake -S "$here" -B "$here/build" -G Ninja
  cmake --build "$here/build" --target zreader
  if [ -x "$app" ]; then bin="$app"; fi
fi
exec "$bin" "$@"
