#pragma once

// Where Piper and its voice are. Until Preferences has a page for them, they come from settings.ini
// (speech/python, speech/voice) or the environment (ZREADER_PIPER_PYTHON, ZREADER_PIPER_VOICE), and otherwise from
// the usual place, ~/.local/share/zreader-tts.

#include "PiperServer.hpp"

class QSettings;

namespace zreader {

PiperConfig piperConfig(const QSettings& settings);

}  // namespace zreader
