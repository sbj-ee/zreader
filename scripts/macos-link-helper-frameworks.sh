#!/bin/bash
# Makes the QtWebEngineProcess helper inside zreader.app able to find the bundled Qt frameworks.
#
#   scripts/macos-link-helper-frameworks.sh /path/to/zreader.app
#
# macdeployqt rewrites the bundled Qt frameworks to @executable_path/../Frameworks/<lib>. For the zreader process that is
# zreader.app/Contents/Frameworks, but the helper is a separate executable at
#   Contents/Frameworks/QtWebEngineCore.framework/Versions/A/Helpers/QtWebEngineProcess.app/Contents/MacOS/QtWebEngineProcess
# so for it @executable_path/../Frameworks is <helper>.app/Contents/Frameworks, which does not exist: the helper dies at
# launch ("Library not loaded: @executable_path/../Frameworks/QtWebChannel.framework/..."), no renderer ever starts and
# every book shows a blank page. A relative symlink <helper>.app/Contents/Frameworks -> zreader.app/Contents/Frameworks
# fixes the whole transitive closure at once. Run it before codesigning.
set -euo pipefail
app="${1:-}"
[ -d "$app/Contents/Frameworks/QtWebEngineCore.framework" ] || { echo "usage: $0 /path/to/zreader.app" >&2; exit 2; }
app=$(cd "$app" && pwd -P)
fwroot="$app/Contents/Frameworks"
helper=$(find "$fwroot/QtWebEngineCore.framework" -maxdepth 4 -name QtWebEngineProcess.app | head -n 1)
[ -n "$helper" ] || { echo "QtWebEngineProcess.app helper missing" >&2; exit 1; }
link="$helper/Contents/Frameworks"
if [ -L "$link" ]; then rm "$link"; elif [ -e "$link" ]; then echo "$link exists and is not a symlink" >&2; exit 1; fi
# number of directories between $helper/Contents and $fwroot: the helper's depth below Frameworks, plus Contents itself
rel=${helper#"$fwroot"/}
depth=$(printf '%s' "$rel" | awk -F/ '{print NF}')
up=""
i=0
while [ "$i" -le "$depth" ]; do up="$up../"; i=$((i + 1)); done
ln -s "${up%/}" "$link"
[ -d "$link/QtCore.framework" ] || [ -d "$link/QtWebEngineCore.framework" ] || { echo "helper Frameworks link does not reach $fwroot" >&2; exit 1; }
echo "helper: ${helper#$app/}/Contents/Frameworks -> ${up%/}"
