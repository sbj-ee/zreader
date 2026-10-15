#include "ReaderScript.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace zreader {

QStringList readerFallbackFamilies() {
  // Tried glyph by glyph after the chosen family. Picked from what vertex has: Noto Serif, Charis SIL and
  // DejaVu Serif cover every Unicode super/subscript; the Math fonts and DejaVu cover the operators
  // (Noto Serif lacks the sum, root and infinity signs). The rest are the usual macOS and Windows names.
  return {QStringLiteral("Noto Serif"),     QStringLiteral("Charis SIL"),      QStringLiteral("DejaVu Serif"),
          QStringLiteral("Georgia"),        QStringLiteral("Times New Roman"), QStringLiteral("STIX Two Text"),
          QStringLiteral("Noto Sans Math"), QStringLiteral("STIX Two Math"),   QStringLiteral("Cambria Math"),
          QStringLiteral("Asana Math"),     QStringLiteral("Apple Symbols"),   QStringLiteral("Symbol"),
          QStringLiteral("DejaVu Sans")};
}

QString readerLibraryScript() {
  QString quoted;
  for (const QString& f : readerFallbackFamilies()) {
    quoted += (quoted.isEmpty() ? QString() : QStringLiteral(", ")) + QLatin1Char('"') + f + QLatin1Char('"');
  }
  QString js = QStringLiteral(R"JS(
(function () {
  if (window.__zr) { return; }
  var SKIP = {script: 1, style: 1, head: 1, template: 1};
  var BLOCK = {p:1, div:1, h1:1, h2:1, h3:1, h4:1, h5:1, h6:1, li:1, ul:1, ol:1, dl:1, dt:1, dd:1, tr:1,
               table:1, blockquote:1, pre:1, section:1, article:1, aside:1, header:1, footer:1, nav:1,
               figure:1, figcaption:1, hr:1, body:1, address:1, fieldset:1, caption:1, details:1,
               summary:1, main:1};
  function localName(n) {
    var t = (n.localName || n.nodeName || '').toLowerCase();
    var c = t.indexOf(':');
    return c >= 0 ? t.slice(c + 1) : t;
  }
  function isSpace(ch) {
    // Same set as QChar::isSpace for the characters that occur in books.
    var c = ch.charCodeAt(0);
    return c === 32 || (c >= 9 && c <= 13) || c === 0xA0 || c === 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c === 0x2028 || c === 0x2029 || c === 0x202F || c === 0x205F || c === 0x3000 || c === 0x85;
  }
  function isBlank(s) {
    for (var i = 0; i < s.length; i++) { if (!isSpace(s.charAt(i))) { return false; } }
    return true;
  }

  var model = null;
  function build() {
    var paragraphs = [], cur = '', pending = false, base = 0, preDepth = 0, nodes = [];
    function trimSp() { var e = cur.length; while (e > 0 && cur.charCodeAt(e - 1) === 32) { e--; } cur = cur.slice(0, e); }
    function chopNl() { var e = cur.length; while (e > 0 && cur.charCodeAt(e - 1) === 10) { e--; } cur = cur.slice(0, e); }
    function addText(s, preserve) {
      for (var i = 0; i < s.length; i++) {
        var c = s.charAt(i);
        if (preserve) { cur += (c === '\r' ? '\n' : c); pending = false; continue; }
        if (isSpace(c)) { pending = true; continue; }
        if (pending && cur.length > 0 && cur.charCodeAt(cur.length - 1) !== 10) { cur += ' '; }
        pending = false;
        cur += c;
      }
    }
    function lineBreak() { trimSp(); cur += '\n'; pending = false; }
    function paraBreak(preserve) {
      if (!preserve) { trimSp(); chopNl(); } else { chopNl(); }
      if (!isBlank(cur)) { paragraphs.push(cur); base += cur.length + 2; }
      cur = ''; pending = false;
    }
    function walk(node) {
      for (var ch = node.firstChild; ch; ch = ch.nextSibling) {
        if (ch.nodeType === 3 || ch.nodeType === 4) {
          var txt = ch.nodeValue || '';
          var rec = {node: ch, start: base + cur.length, pre: preDepth > 0, pend: pending,
                     ls: (cur.length === 0 || cur.charCodeAt(cur.length - 1) === 10), len: 0};
          addText(txt, preDepth > 0);
          rec.len = (base + cur.length) - rec.start;
          if (txt.length > 0) { nodes.push(rec); }
        } else if (ch.nodeType === 1) {
          var name = localName(ch);
          if (SKIP[name]) { continue; }
          if (name === 'br') { lineBreak(); continue; }
          if (name === 'pre') { paraBreak(false); preDepth++; walk(ch); paraBreak(true); if (preDepth > 0) { preDepth--; } continue; }
          var block = !!BLOCK[name];
          if (block) { paraBreak(preDepth > 0); }
          walk(ch);
          if (block) { paraBreak(preDepth > 0); }
        }
      }
    }
    walk(document.documentElement);
    paraBreak(false);
    return {text: paragraphs.join('\n\n'), nodes: nodes};
  }
  function getModel() { if (!model) { model = build(); } return model; }

  // Offset (in the chapter text) of the character at raw index `idx` of a text node.
  function offsetIn(rec, idx) {
    if (rec.pre) { return rec.start + idx; }
    var t = rec.node.nodeValue || '', pend = rec.pend, ls = rec.ls, out = 0;
    for (var i = 0; i < idx && i < t.length; i++) {
      var c = t.charAt(i);
      if (isSpace(c)) { pend = true; }
      else { if (pend && !ls) { out++; } pend = false; out++; ls = false; }
    }
    return rec.start + out;
  }
  // The text node and raw index holding the character at offset `target`.
  function locate(target) {
    var nodes = getModel().nodes;
    if (!nodes.length) { return null; }
    var lo = 0, hi = nodes.length - 1, best = -1;
    while (lo <= hi) {
      var mid = (lo + hi) >> 1;
      if (nodes[mid].start <= target) { best = mid; lo = mid + 1; } else { hi = mid - 1; }
    }
    if (best < 0) { best = 0; }
    // Prefer a node that actually emitted text.
    while (best > 0 && nodes[best].len === 0) { best--; }
    var rec = nodes[best];
    if (target >= rec.start + rec.len && best + 1 < nodes.length && rec.len > 0) {
      // Past this node: the next one with text.
      var nx = best + 1;
      while (nx < nodes.length && nodes[nx].len === 0) { nx++; }
      if (nx < nodes.length) { rec = nodes[nx]; target = rec.start; }
    }
    var t = rec.node.nodeValue || '', i = 0;
    if (rec.pre) { i = Math.max(0, Math.min(t.length, target - rec.start)); }
    else {
      var pend = rec.pend, ls = rec.ls, out = 0;
      var want = target - rec.start;
      for (i = 0; i < t.length; i++) {
        var c = t.charAt(i);
        var step = 0;
        if (isSpace(c)) { pend = true; }
        else { if (pend && !ls) { step++; } step++; pend = false; ls = false; }
        if (out + step > want) {
          // `want` falls on this character (or on the space before it).
          while (i < t.length && isSpace(t.charAt(i))) { i++; }
          break;
        }
        out += step;
      }
      if (i >= t.length) { i = Math.max(0, t.length - 1); }
    }
    return {rec: rec, idx: i};
  }
  function rectAt(node, idx) {
    var r = document.createRange();
    var len = (node.nodeValue || '').length;
    if (len === 0) { return null; }
    var a = Math.max(0, Math.min(idx, len - 1));
    r.setStart(node, a); r.setEnd(node, a + 1);
    var rects = r.getClientRects();
    return rects.length ? rects[0] : r.getBoundingClientRect();
  }
  function topOffset() {
    var m = getModel(), nodes = m.nodes;
    if (!nodes.length) { return 0; }
    var edge = 2;
    // First text node whose last line ends below the top edge of the viewport.
    var lo = 0, hi = nodes.length - 1, found = nodes.length - 1;
    var rng = document.createRange();
    while (lo <= hi) {
      var mid = (lo + hi) >> 1;
      var n = nodes[mid].node;
      rng.selectNodeContents(n);
      var rects = rng.getClientRects();
      var bottom = rects.length ? rects[rects.length - 1].bottom : -1e9;
      if (nodes[mid].len === 0 || rects.length === 0) { bottom = -1e9; }
      if (bottom > edge) { found = mid; hi = mid - 1; } else { lo = mid + 1; }
    }
    var rec = nodes[found], node = rec.node;
    var len = (node.nodeValue || '').length;
    // Inside the node: first character whose line is below the edge.
    var a = 0, b = len - 1;
    var r0 = rectAt(node, 0);
    if (!r0 || r0.bottom > edge) { return rec.start; }
    while (a < b) {
      var md = (a + b) >> 1;
      var rr = rectAt(node, md);
      if (rr && rr.bottom > edge) { b = md; } else { a = md + 1; }
    }
    return offsetIn(rec, a);
  }
  function scrollToOffset(target) {
    if (target <= 0) { window.scrollTo(0, 0); return; }
    var loc = locate(target);
    if (!loc) { return; }
    var rect = rectAt(loc.rec.node, loc.idx);
    if (!rect) { return; }
    window.scrollTo(0, window.scrollY + rect.top - 4);
  }
  function selectAtOffset(target) {
    var loc = locate(target);
    if (!loc) { return false; }
    var r = document.createRange();
    var len = (loc.rec.node.nodeValue || '').length;
    r.setStart(loc.rec.node, Math.min(loc.idx, len));
    r.collapse(true);
    var sel = window.getSelection();
    sel.removeAllRanges(); sel.addRange(r);
    return true;
  }
  function state() {
    var se = document.scrollingElement || document.documentElement;
    var max = Math.max(0, se.scrollHeight - window.innerHeight);
    var y = window.scrollY || se.scrollTop || 0;
    var m = getModel();
    return {
      offset: y <= 0 ? 0 : topOffset(),
      frac: max > 0 ? Math.min(1, Math.max(0, y / max)) : 0,
      atTop: y <= 1,
      atBottom: max - y <= 2,
      textLength: m.text.length,
      parseError: document.getElementsByTagName('parsererror').length > 0
    };
  }
  var FALLBACK = '@FALLBACK@';
  var SUBSUP_SEL = /(^|[^\w-])(sub|sup)([^\w-]|$)/i;
  // Does the book's own CSS style <sub>/<sup>? Then our defaults must stay out of the way. A rule that only
  // resets them (vertical-align: baseline, no size change: the Meyer-reset trap) does not count.
  function bookStylesSubSup() {
    var found = false;
    function scan(rules) {
      for (var i = 0; i < rules.length && !found; i++) {
        var r = rules[i];
        if (r.selectorText) { if (SUBSUP_SEL.test(r.selectorText)) { found = true; } }
        else if (r.cssRules) { scan(r.cssRules); }
      }
    }
    var sheets = document.styleSheets;
    for (var j = 0; j < sheets.length && !found; j++) {
      var sh = sheets[j];
      if (sh.ownerNode && sh.ownerNode.id === 'zr-style') { continue; }
      try { scan(sh.cssRules); } catch (e) {}
    }
    if (!found) { return false; }
    var el = document.querySelector('sup, sub');
    if (!el) { return true; }
    var cs = getComputedStyle(el), ps = getComputedStyle(el.parentElement || document.body);
    var ratio = parseFloat(cs.fontSize) / (parseFloat(ps.fontSize) || 1);
    return cs.verticalAlign !== 'baseline' || ratio < 0.95 || (cs.position === 'relative' && cs.top !== 'auto');
  }
  // MathML: Qt 6.4's Chromium (102) predates MathML Core (Chromium 109), so <math> is an unknown inline
  // element there and its parts run together. When MathMLElement is missing we lay the common elements out
  // with CSS (no DOM rewrite beyond a few attributes and one wrapper span, so the text offsets are unchanged).
  // Newer Qt/Chromium builds render <math> natively and none of this is used.
  var NO_NATIVE_MATHML = (typeof MathMLElement === 'undefined');
  var MATH_CSS = [
    'math { display: inline; font-style: normal; white-space: nowrap; }',
    'math[display="block"] { display: block; text-align: center; margin: 0.8em 0; }',
    'math mi { font-style: italic; } math mi[data-zr="u"] { font-style: normal; }',
    'math mo { padding: 0 0.2em; } math mo[data-zr="f"] { padding: 0; } math mrow > mo:first-child { padding: 0 0.1em 0 0; }',
    'math mn, math mtext { font-style: normal; } math mspace { display: inline-block; width: 0.3em; }',
    'math msup > :nth-child(2), math msub > :nth-child(2), math msubsup > .zr-ss, math mmultiscripts > :nth-child(n+2)' +
      ' { font-size: 0.75em; line-height: 0; }',
    'math msup > :nth-child(2) { position: relative; top: -0.5em; } math msub > :nth-child(2) { position: relative; top: 0.25em; }',
    'math .zr-ss { display: inline-flex; flex-direction: column; vertical-align: middle; line-height: 1; }',
    'math .zr-ss > :nth-child(2) { order: -1; }',
    'math mfrac { display: inline-flex; flex-direction: column; vertical-align: middle; text-align: center; margin: 0 0.15em; }',
    'math mfrac > * { display: block; padding: 0 0.2em; } math mfrac > :first-child { border-bottom: 1px solid currentColor; }',
    'math msqrt { display: inline-block; border-top: 1px solid currentColor; } math msqrt::before { content: "\u221A"; }',
    'math mroot { display: inline-flex; align-items: baseline; } math mroot > :first-child { border-top: 1px solid currentColor; }',
    'math mroot > :first-child::before { content: "\u221A"; } math mroot > :nth-child(2) { order: -1; font-size: 0.6em; position: relative; top: -0.6em; }',
    'math munder, math mover, math munderover { display: inline-flex; flex-direction: column; vertical-align: middle; text-align: center; }',
    'math munder > :nth-child(2), math mover > :nth-child(2), math munderover > :nth-child(n+2) { font-size: 0.75em; }',
    'math mover > :nth-child(2), math munderover > :nth-child(3) { order: -1; }',
    'math mtable { display: inline-table; vertical-align: middle; border-collapse: collapse; }',
    'math mtr { display: table-row; } math mtd { display: table-cell; padding: 0.15em 0.4em; text-align: center; }',
    'math mfenced::before { content: "("; } math mfenced::after { content: ")"; }',
    'math annotation, math annotation-xml { display: none; }'
  ].join('\n');
  function prepareMath() {
    if (!NO_NATIVE_MATHML) { return; }
    try {
      var mis = document.querySelectorAll('mi'), i;
      for (i = 0; i < mis.length; i++) {
        if (!/^[A-Za-z\u0370-\u03ff\u2100-\u214f\u{1d400}-\u{1d7ff}]$/u.test((mis[i].textContent || '').trim())) { mis[i].setAttribute('data-zr', 'u'); }
      }
      var mos = document.querySelectorAll('mo');
      for (i = 0; i < mos.length; i++) {
        if (/^[()\[\]{}|\u2016\u2308\u2309\u230a\u230b\u27e8\u27e9]$/.test((mos[i].textContent || '').trim())) { mos[i].setAttribute('data-zr', 'f'); }
      }
      var ss = document.querySelectorAll('msubsup');
      for (i = 0; i < ss.length; i++) {
        var n = ss[i];
        if (n.children.length === 3 && !n.querySelector(':scope > .zr-ss')) {
          var w = document.createElement('span');
          w.className = 'zr-ss';
          n.insertBefore(w, n.children[1]);
          w.appendChild(n.children[2]);
          w.appendChild(n.children[1]);
        }
      }
    } catch (e) {}
  }
  function css(s) {
    var fam = s.fontFamily;
    var famCss = (/^(serif|sans-serif|monospace|cursive|fantasy)$/i.test(fam)) ? (fam + ', ' + FALLBACK) : ('"' + fam.replace(/"/g, '') + '", ' + FALLBACK + ', serif');
    var out = [];
    // Defaults live in a cascade layer: any unlayered rule, i.e. anything the book says, beats them.
    // The sub/sup block is switched off by html[data-zr-book-subsup] when the book styles them itself.
    out.push('@layer zr-defaults {');
    out.push('  html:not([data-zr-book-subsup]) :is(sub, sup) { font-size: 0.75em; line-height: 0; position: relative; vertical-align: baseline; }');
    out.push('  html:not([data-zr-book-subsup]) sup { top: -0.5em; }');
    out.push('  html:not([data-zr-book-subsup]) sub { top: 0.25em; }');
    out.push('  body { font-family: ' + famCss + '; }');
    if (NO_NATIVE_MATHML) { out.push(MATH_CSS); }
    out.push('}');
    out.push('html { background: ' + s.background + ' !important; }');
    out.push('body { background: ' + s.background + ' !important; color: ' + s.text + ' !important;' +
             ' margin: 0 !important; padding: 1.4em ' + s.margin + 'vw 3em !important; box-sizing: border-box !important;' +
             ' max-width: none !important; width: auto !important; }');
    out.push('::selection { background: ' + s.accent + '; color: ' + s.accentText + '; }');
    out.push('a, a:link, a:visited { color: ' + s.link + ' !important; }');
    if (!s.publisherStyles) {
      out.push('body { font-family: ' + famCss + ' !important; font-size: ' + s.fontSize + 'px !important;' +
               ' line-height: ' + s.lineHeight + ' !important; }');
      out.push('body *:not(a):not(code):not(pre):not(tt):not(kbd):not(samp):not(math):not(math *) { color: inherit !important;' +
               ' background-color: transparent !important; font-family: inherit !important; }');
      out.push('p, li, dd, blockquote, td, th { line-height: ' + s.lineHeight + ' !important; }');
      out.push('p, li, dd, td, th, blockquote, span, div { font-size: inherit; }');
      out.push('h1, h2, h3, h4, h5, h6 { line-height: 1.25 !important; }');
    } else {
      out.push('body { font-size: ' + s.fontSize + 'px; }');
    }
    out.push('math { color: inherit; }');
    out.push('pre, code, tt, kbd, samp { font-family: ui-monospace, "DejaVu Sans Mono", Menlo, Consolas, monospace !important; }');
    out.push('pre { white-space: pre-wrap; overflow-wrap: anywhere; }');
    out.push('img, svg, video { max-width: 100%; height: auto; }');
    out.push('table { border-collapse: collapse; } td, th { border-color: ' + s.border + '; }');
    out.push('hr { border-color: ' + s.border + '; }');
    return out.join('\n');
  }
  function applySettings(s) {
    var keep = null;
    try { var se = document.scrollingElement || document.documentElement; if ((window.scrollY || se.scrollTop) > 0) { keep = topOffset(); } } catch (e) {}
    var st = document.getElementById('zr-style');
    if (!st) {
      st = document.createElement('style');
      st.id = 'zr-style';
      (document.head || document.documentElement).appendChild(st);
    }
    prepareMath();
    st.textContent = css(s);
    try {
      // Measure with our defaults switched off, then decide.
      document.documentElement.setAttribute('data-zr-book-subsup', '');
      if (!bookStylesSubSup()) { document.documentElement.removeAttribute('data-zr-book-subsup'); }
    } catch (e) {}
    if (keep !== null) { scrollToOffset(keep); }
  }
  window.__zr = {
    text: function () { return getModel().text; },
    state: state,
    scrollToOffset: scrollToOffset,
    selectAtOffset: selectAtOffset,
    snippetAt: function (n) {
      var t = getModel().text;
      return t.substr(Math.max(0, n), 140).replace(/\s+/g, ' ').trim().substr(0, 100);
    },
    applySettings: applySettings
  };
})();
)JS");
  return js.replace(QStringLiteral("@FALLBACK@"), quoted);
}

QString readerSettingsJson(const ReaderSettings& s, const ReaderTheme& t) {
  QJsonObject o;
  o.insert(QStringLiteral("fontFamily"), s.fontFamily);
  o.insert(QStringLiteral("fontSize"), s.fontSize);
  o.insert(QStringLiteral("lineHeight"), s.lineHeight);
  o.insert(QStringLiteral("margin"), s.margin);
  o.insert(QStringLiteral("publisherStyles"), s.publisherStyles);
  o.insert(QStringLiteral("background"), cssColor(t.background));
  o.insert(QStringLiteral("text"), cssColor(t.text));
  o.insert(QStringLiteral("link"), cssColor(t.link));
  o.insert(QStringLiteral("border"), cssColor(t.border));
  o.insert(QStringLiteral("accent"), cssColor(t.accent));
  o.insert(QStringLiteral("accentText"), cssColor(t.accentText));
  return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString readerApplyScript(const ReaderSettings& settings, const ReaderTheme& theme) {
  return QStringLiteral("window.__zr && window.__zr.applySettings(%1);").arg(readerSettingsJson(settings, theme));
}

}  // namespace zreader
