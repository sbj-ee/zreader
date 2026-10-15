#pragma once

#include <QString>

namespace zreader {

// The bundled MathJax (third_party/mathjax/mml-svg.js, Apache-2.0). Found relative to the binary:
//   <bin>/../share/zreader/mathjax   (installed layout, .deb)
//   <bin>/../Resources/mathjax       (macOS app bundle, for later)
//   <bin>/mathjax                    (build tree, copied next to the binary)
//   <source>/third_party/mathjax     (build tree fallback, also used by the tests)
// The environment variable ZREADER_MATHJAX_DIR overrides everything (an empty or bad directory means
// "not available", which the tests use to exercise the CSS fallback).
QString mathJaxDirectory();
// "<dir>/mml-svg.js", or empty when it cannot be found.
QString mathJaxScriptPath();

// The script injected into a chapter that contains <math>: the MathJax configuration (SVG output, no
// menu, no assistive MathML, no font cache, no typesetting on load), the bundled component, and a call to
// window.__zr.typesetMath(). Empty when the asset is missing. Cached after the first read.
QString readerMathJaxScript();

// Cheap check used by the scheme handler on the bytes of a served chapter.
bool chapterBytesHaveMath(const QByteArray& bytes);

}  // namespace zreader
