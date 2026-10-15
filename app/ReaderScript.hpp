#pragma once

#include "ReaderSettings.hpp"
#include "ReaderTheme.hpp"

#include <QString>
#include <QStringList>

namespace zreader {

// The script injected into every chapter, in the isolated (application) world:
// it keeps book scripts out of reach of ours and ours out of the book's.
//
//   window.__zr.text()                the chapter text exactly as htmlToText() extracts it
//   window.__zr.state()               {offset, frac, atTop, atBottom, textLength, parseError}
//   window.__zr.scrollToOffset(n)     scroll so character n (UTF-16 units) is at the top
//   window.__zr.selectAtOffset(n)     put a collapsed selection there (findText starts from it)
//   window.__zr.snippetAt(n)          ~100 characters of text from n (for bookmarks)
//   window.__zr.applySettings(json)   (re)writes the reading stylesheet, keeping the position
//
// The character offsets are the ones core/HtmlText.cpp defines: the script
// replays the same text-extraction rules over the DOM.
// Font families appended to the reader font stack for glyph fallback (Unicode super/subscripts, math).
QStringList readerFallbackFamilies();
QString readerLibraryScript();
// The script that applies settings when a chapter has loaded.
QString readerApplyScript(const ReaderSettings& settings, const ReaderTheme& theme);
// The JSON handed to __zr.applySettings().
QString readerSettingsJson(const ReaderSettings& settings, const ReaderTheme& theme);

}  // namespace zreader
