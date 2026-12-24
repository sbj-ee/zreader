#pragma once

// Where Piper and its voice are: from Preferences > Read Aloud (speech/python, speech/voice in settings.ini) or the
// environment (ZREADER_PIPER_PYTHON, ZREADER_PIPER_VOICE), and otherwise from
// the usual place, ~/.local/share/zreader-tts.

#include "PiperServer.hpp"

class QSettings;

namespace zreader {

PiperConfig piperConfig(const QSettings& settings);

}  // namespace zreader
