#include "ReaderScript.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace zreader {

QStringList readerFallbackFamilies() {
  // Tried glyph by glyph after the chosen family. Picked from what Ubuntu 24.04 has: Noto Serif, Charis SIL and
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
  var SKIP = {script: 1, style: 1, head: 1, template: 1, 'mjx-container': 1};  // mjx-container: MathJax output, not book text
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
          if (SKIP[name] || ch.id === 'zr-page-tail') { continue; }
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
  // Paged mode (CSS columns, one or two per spread): the page is the horizontal scroll position / window width.
  // CSS multi-column overflow columns do not include body's trailing right padding (nor an empty right-hand column
  // on an odd-column spread) in scrollWidth, which would clamp scrollTo((pages - 1) * S, 0) short and shift the
  // last page right. A zero-content sibling of body (#zr-page-tail on <html>) extends the scrollable width to an
  // exact multiple of pageStride() without affecting body.scrollWidth, column layout, or text offsets.
  var curPaged = false, curCols = 1, anchor = 0, tailWidth = 0;
  function pageStride() { return Math.max(1, window.innerWidth); }
  function clearPageTail() {
    tailWidth = 0;
    var t = document.getElementById('zr-page-tail');
    if (t) { t.style.display = 'none'; t.style.left = '0px'; t.style.width = '0px'; }
  }
  function syncPageTail(pages, S) {
    if (!curPaged || pages <= 1) { clearPageTail(); return; }
    var target = pages * S;
    var t = document.getElementById('zr-page-tail');
    if (t && tailWidth === target && t.style.display !== 'none') { return; }
    if (!t) {
      t = document.createElement('div');
      t.id = 'zr-page-tail';
      t.setAttribute('aria-hidden', 'true');
      t.style.cssText = 'position:absolute!important;top:0!important;height:1px!important;margin:0!important;' +
                        'padding:0!important;border:0!important;pointer-events:none!important;visibility:hidden!important;';
      document.documentElement.appendChild(t);
    }
    t.style.left = (target - 1) + 'px';
    t.style.width = '1px';
    t.style.display = 'block';
    tailWidth = target;
  }
  function pageInfo() {
    var se = document.scrollingElement || document.documentElement, S = pageStride();
    var sw = document.body ? document.body.scrollWidth : se.scrollWidth;
    var pages = Math.max(1, Math.ceil((sw - 1) / S));
    syncPageTail(pages, S);
    var page = Math.min(pages - 1, Math.max(0, Math.round((window.scrollX || se.scrollLeft || 0) / S)));
    return {page: page, pages: pages};
  }
  function setPage(n) {
    var pi = pageInfo();
    n = Math.max(0, Math.min(pi.pages - 1, n));
    window.scrollTo(n * pageStride(), 0);
    return n;
  }
  var anchorY = -1;  // scroll position at which `anchor` was set (continuous mode): still there = the anchor is exact
  function pastEdge(r, edge) { return curPaged ? r.right > edge : r.bottom > edge; }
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
      var past = rects.length ? pastEdge(rects[rects.length - 1], edge) : false;
      if (nodes[mid].len === 0 || rects.length === 0) { past = false; }
      if (past) { found = mid; hi = mid - 1; } else { lo = mid + 1; }
    }
    var rec = nodes[found], node = rec.node;
    var len = (node.nodeValue || '').length;
    // Inside the node: first character whose line is below the edge.
    var a = 0, b = len - 1;
    var r0 = rectAt(node, 0);
    if (!r0 || pastEdge(r0, edge)) { return rec.start; }
    while (a < b) {
      var md = (a + b) >> 1;
      var rr = rectAt(node, md);
      if (rr && pastEdge(rr, edge)) { b = md; } else { a = md + 1; }
    }
    return offsetIn(rec, a);
  }
  // ---- fragment targets (0.4.1) ----
  // A link to #id (Contents, a List of Figures, a cross-reference) must land with the TARGET visible, not the chapter
  // start or just the caption. For a figure the target is the <figure>, or, for pandoc-style markup
  // (<p><a id="fig-1-1"></a> Caption</p><p><img/></p>), the caption block plus the image block after it. The target
  // is re-resolved after anything that re-paginates (settings, resize, MathJax, late images) until the reader moves.
  var fragId = null;
  function hasMedia(el) {
    return !!el && el.nodeType === 1 && (/^(img|svg|figure|table|video|canvas)$/i.test(localName(el)) ||
                                         !!el.querySelector('img, svg, figure, table, video, canvas'));
  }
  function blockOf(el) {
    var b = el;
    while (b && b.parentElement && b !== document.body) {
      var d = window.getComputedStyle(b).display;
      if (d && d !== 'inline' && d !== 'contents') { return b; }
      b = b.parentElement;
    }
    return el;
  }
  function fragmentTarget(id) {
    var el = document.getElementById(id);
    if (!el) { try { el = document.getElementsByName(id)[0] || null; } catch (e) { el = null; } }
    if (!el) { return null; }
    var fig = el.closest ? el.closest('figure') : null;
    if (fig) { return {first: fig, media: fig}; }
    var block = blockOf(el);
    if (hasMedia(block) && block !== document.body) { return {first: block, media: block}; }
    // An anchor in a caption: the figure is the next block (or the one after a short spacer).
    var nx = block.nextElementSibling;
    for (var k = 0; nx && k < 2; k++, nx = nx.nextElementSibling) {
      if (hasMedia(nx)) { return {first: block, media: nx}; }
    }
    // Caption after the image: the previous block.
    var pv = block.previousElementSibling;
    if (pv && hasMedia(pv) && /^(fig|figure|tab|table)[-_:.]/i.test(id)) { return {first: pv, media: pv}; }
    return {first: el.getClientRects().length ? el : block, media: null};
  }
  function scrollToFragment(id) {
    var t = fragmentTarget(id);
    if (!t) { fragId = null; return false; }
    fragId = id;
    var a = t.first.getBoundingClientRect();
    var m = t.media ? t.media.getBoundingClientRect() : a;
    if (curPaged) {
      var sx = window.scrollX || 0, S = pageStride();
      var pa = Math.floor((a.left + sx + 1) / S), pm = Math.floor((m.left + sx + 1) / S);
      // The page that shows the figure itself; the caption's page only when both are on it.
      setPage(t.media ? pm : pa);
    } else {
      var top = a.top, bottom = Math.max(a.bottom, m.bottom);
      var y = window.scrollY + (bottom - top <= window.innerHeight - 8 ? top : m.top) - 4;
      window.scrollTo(0, Math.max(0, y));
      anchorY = window.scrollY;
    }
    try { anchor = topOffset(); } catch (e) {}
    return true;
  }
  function restorePosition(keep) {
    if (fragId && scrollToFragment(fragId)) { return; }
    if (keep !== null && keep !== undefined) { scrollToOffset(keep); }
  }
  ['wheel', 'keydown', 'mousedown', 'touchstart'].forEach(function (ev) {
    window.addEventListener(ev, function () { fragId = null; }, true);
  });
  window.addEventListener('load', function () { if (fragId) { scrollToFragment(fragId); } });
  function scrollToOffset(target) {
    fragId = null;
    anchor = Math.max(0, target);
    if (target <= 0) { window.scrollTo(0, 0); return; }
    var loc = locate(target);
    if (!loc) { return; }
    var rect = rectAt(loc.rec.node, loc.idx);
    if (!rect) { return; }
    if (curPaged) {
      setPage(Math.max(0, Math.floor((rect.left + (window.scrollX || 0) + 1) / pageStride())));
      return;
    }
    window.scrollTo(0, window.scrollY + rect.top - 4);
    anchorY = window.scrollY;
  }
  function currentOffset() {
    var y = window.scrollY || 0;
    if (!curPaged && anchor > 0 && Math.abs(y - anchorY) < 3) { return anchor; }
    return topOffset();
  }
  function toEnd() {
    if (curPaged) { setPage(pageInfo().pages - 1); return; }
    var se = document.scrollingElement || document.documentElement;
    window.scrollTo(0, Math.max(0, se.scrollHeight - window.innerHeight));
  }
  // dir +1/-1: one page (or spread) forward/back. moved=false at the chapter edge.
  function turn(dir) {
    if (!curPaged) { return {moved: false, paged: false}; }
    var pi = pageInfo(), t = pi.page + dir;
    if (t < 0 || t >= pi.pages) { return {moved: false, paged: true, page: pi.page, pages: pi.pages}; }
    fragId = null;
    setPage(t);
    anchor = topOffset();
    var n = pageInfo();
    return {moved: true, paged: true, page: n.page, pages: n.pages, offset: anchor};
  }
  function gotoPage(n) { fragId = null; setPage(n); anchor = topOffset(); return pageInfo(); }
  var snapTimer = null, resizeTimer = null;
  window.addEventListener('scroll', function () {
    if (!curPaged) { return; }
    clearTimeout(snapTimer);
    snapTimer = setTimeout(function () {
      var S = pageStride(), x = window.scrollX, t = Math.round(x / S) * S;
      if (Math.abs(x - t) > 2) { window.scrollTo(t, 0); }
      try { anchor = topOffset(); } catch (e) {}
    }, 120);
  }, true);
  window.addEventListener('resize', function () {
    if (!curPaged && !fragId) { return; }
    clearTimeout(resizeTimer);
    resizeTimer = setTimeout(function () { restorePosition(anchor); }, 80);
  });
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
    if (curPaged) {
      var pi = pageInfo();
      anchor = pi.page === 0 ? 0 : topOffset();
      return {
        offset: anchor,
        frac: pi.pages > 1 ? pi.page / (pi.pages - 1) : 0,
        atTop: pi.page === 0,
        atBottom: pi.page >= pi.pages - 1,
        paged: true, page: pi.page, pages: pi.pages,
        textLength: m.text.length,
        parseError: document.getElementsByTagName('parsererror').length > 0
      };
    }
    return {
      offset: y <= 0 ? 0 : currentOffset(),
      frac: max > 0 ? Math.min(1, Math.max(0, y / max)) : 0,
      atTop: y <= 1,
      atBottom: max - y <= 2,
      paged: false, page: 0, pages: 1,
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
    var all = document.querySelectorAll('sup, sub'), el = null, i2;
    for (i2 = 0; i2 < all.length && !el; i2++) {
      if (!(all[i2].parentNode.classList && all[i2].parentNode.classList.contains('zr-ss'))) { el = all[i2]; }
    }
    var wrapped = false;
    if (!el) { el = all[0]; wrapped = true; }
    if (!el) { return true; }
    var cs = getComputedStyle(el), ps = getComputedStyle(el.parentElement || document.body);
    var ratio = parseFloat(cs.fontSize) / (parseFloat(ps.fontSize) || 1);
    return cs.verticalAlign !== 'baseline' || ratio < 0.95 || (!wrapped && cs.position === 'relative' && cs.top !== 'auto');
  }
  // MathML: Qt 6.4's Chromium (102) predates MathML Core (Chromium 109), so <math> is an unknown inline
  // element there and its parts run together. When MathMLElement is missing we lay the common elements out
  // with CSS, adding only attributes and a few wrapper spans (no text), so the text offsets are unchanged.
  // Newer Qt/Chromium builds render <math> natively and none of this is used.
  var NO_NATIVE_MATHML = (typeof MathMLElement === 'undefined');
  var MATH_CSS = [
    'math { display: inline; font-style: normal; white-space: nowrap; }',
    'math[display="block"] { display: block; text-align: center; margin: 0.8em 0; }',
    'math mi { font-style: italic; } math mi[data-zr="u"] { font-style: normal; }',
    'math mo { padding: 0 0.2em; } math mo[data-zr="f"] { padding: 0; } math mrow > mo:first-child { padding: 0 0.1em 0 0; }',
    'math mo[data-zr="op"] { font-size: 1.5em; padding: 0 0.1em; line-height: 1; }',
    'math mn, math mtext { font-style: normal; } math mspace { display: inline-block; width: 0.3em; }',
    // scripts
    'math msup > :nth-child(2), math msub > :nth-child(2), math .zr-msubsup, math mmultiscripts > :nth-child(n+2)' +
      ' { font-size: 0.75em; line-height: 0; }',
    'math msup > :nth-child(2) { position: relative; top: -0.5em; } math msub > :nth-child(2) { position: relative; top: 0.25em; }',
    'math .zr-msubsup { display: inline-flex; flex-direction: column; vertical-align: middle; line-height: 1; }',
    'math .zr-msubsup > :nth-child(2) { order: -1; }',
    // fractions: numerator over the bar over the denominator, centred
    'math mfrac { display: inline-flex; flex-direction: column; vertical-align: middle; text-align: center; margin: 0 0.2em; }',
    'math mfrac > * { display: block; padding: 0 0.25em; line-height: 1.25; }',
    'math mfrac > :first-child { border-bottom: 1px solid currentColor; padding-bottom: 0.08em; }',
    'math mfrac > :nth-child(2) { padding-top: 0.08em; }',
    // radicals: the sign, then the radicand under its own bar (the bar starts at the sign, not over it)
    'math msqrt, math mroot { display: inline-flex; align-items: flex-start; }',
    'math msqrt::before, math mroot::before { content: "\\221A"; line-height: 1.2; margin-right: -0.04em; }',
    'math .zr-rb { display: block; border-top: 1px solid currentColor; line-height: 1.2; padding: 0 0.1em 0 0.05em; margin-top: 0.13em; }',
    'math mroot > :nth-child(2) { order: -1; font-size: 0.6em; margin-right: -0.55em; margin-top: 0.2em; position: relative; }',
    // over / under
    'math munder, math mover, math munderover { display: inline-flex; flex-direction: column; vertical-align: middle; text-align: center; line-height: 1.1; }',
    'math munder > :nth-child(n+2), math mover > :nth-child(2), math munderover > :nth-child(n+2) { font-size: 0.75em; }',
    'math mover > :nth-child(2), math munderover > :nth-child(3) { order: -1; }',
    // tables and stretched fences
    'math mtable { display: inline-table; vertical-align: middle; border-collapse: separate; border-spacing: 0.6em 0.15em; }',
    'math mtr { display: table-row; } math mtd { display: table-cell; text-align: center; vertical-align: baseline; padding: 0.05em 0.2em; }',
    'math mrow[data-zr="fenced"] { display: inline-flex; align-items: center; }',
    'math mrow[data-zr="fenced"] > mo[data-zr="f"] { line-height: 1; transform: scaleX(0.75); }',
    'math mfenced::before { content: "("; } math mfenced::after { content: ")"; }',
    // pandoc and TeX converters wrap the layout in <semantics>; Chromium's own sheet hides its content, so show it
    'math semantics { display: inline; } math semantics > :first-child { display: inline; }',
    'math annotation, math annotation-xml { display: none; }'
  ].join('\n');
  function prepareMath() {
    if (!NO_NATIVE_MATHML) { return; }
    try {
      var i, n, w;
      var allMath = document.querySelectorAll('math');
      for (i = 0; i < allMath.length; i++) {
        if (!allMath[i]._zrSrc) { allMath[i]._zrSrc = new XMLSerializer().serializeToString(allMath[i]); }
      }
      var mis = document.querySelectorAll('mi');
      for (i = 0; i < mis.length; i++) {
        if (!/^[A-Za-z\u0370-\u03ff\u2100-\u214f\u{1d400}-\u{1d7ff}]$/u.test((mis[i].textContent || '').trim())) { mis[i].setAttribute('data-zr', 'u'); }
      }
      var mos = document.querySelectorAll('mo');
      for (i = 0; i < mos.length; i++) {
        var t = (mos[i].textContent || '').trim();
        if (/^[()\[\]{}|\u2016\u2308\u2309\u230a\u230b\u27e8\u27e9]$/.test(t)) { mos[i].setAttribute('data-zr', 'f'); }
        else if (/^[\u2211\u220f\u222b\u22c3\u22c2]$/.test(t) && mos[i].parentNode &&
                 /^(munder|mover|munderover|msub|msup|msubsup)$/.test(localName(mos[i].parentNode))) { mos[i].setAttribute('data-zr', 'op'); }
      }
      // msubsup: the two scripts, stacked (sup above sub). DOM order stays sub, sup; CSS reorders.
      var ss = document.querySelectorAll('msubsup');
      for (i = 0; i < ss.length; i++) {
        n = ss[i];
        if (n.children.length === 3) {
          var sub = n.children[1], sup = n.children[2];
          w = document.createElement('span');
          w.className = 'zr-msubsup';
          n.insertBefore(w, sub);
          w.appendChild(sub);
          w.appendChild(sup);
        }
      }
      // msqrt: all children become the radicand; mroot: the first child (the index stays outside).
      var rs = document.querySelectorAll('msqrt, mroot');
      for (i = 0; i < rs.length; i++) {
        n = rs[i];
        if (n.firstElementChild && n.firstElementChild.className === 'zr-rb') { continue; }
        w = document.createElement('span');
        w.className = 'zr-rb';
        var isRoot = localName(n) === 'mroot';
        n.insertBefore(w, n.firstChild);
        if (isRoot) {
          if (w.nextSibling) { w.appendChild(w.nextSibling); }
          while (w.nextSibling && w.nextSibling.nodeType !== 1) { n.removeChild(w.nextSibling); }
        } else {
          while (w.nextSibling) { w.appendChild(w.nextSibling); }
        }
      }
      // A fence next to a table grows with it.
      var tbs = document.querySelectorAll('mtable');
      for (i = 0; i < tbs.length; i++) {
        var par = tbs[i].parentNode;
        if (par && localName(par) === 'mrow') {
          var rows = tbs[i].querySelectorAll('mtr').length || 1;
          var fences = par.querySelectorAll(':scope > mo[data-zr="f"]');
          if (fences.length) {
            par.setAttribute('data-zr', 'fenced');
            for (var k = 0; k < fences.length; k++) { fences[k].style.fontSize = (0.9 * rows + 0.5) + 'em'; }
          }
        }
      }
    } catch (e) {}
  }
  // A <sub> and a <sup> side by side on the same base (x_i^2, in either order) are stacked, the sub
  // directly under the sup, in a zero-height inline-block. Only a wrapper span is added: no text, so the
  // character offsets are untouched. Works whether or not the book styles sub/sup itself.
  function prepareSubSup() {
    try {
      var list = document.querySelectorAll('sub, sup');
      for (var i = 0; i < list.length; i++) {
        var a = list[i];
        if (a.parentNode && a.parentNode.classList && a.parentNode.classList.contains('zr-ss')) { continue; }
        var b = a.nextSibling;
        if (b && b.nodeType === 1) {
          var na = localName(a), nb = localName(b);
          if ((na === 'sub' && nb === 'sup') || (na === 'sup' && nb === 'sub')) {
            var w = document.createElement('span');
            w.className = 'zr-ss';
            a.parentNode.insertBefore(w, a);
            w.appendChild(a);
            w.appendChild(b);
          }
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
    // Stacked pair (always, book-styled or not): both scripts are blocks of zero height sharing one baseline.
    out.push('  .zr-ss { display: inline-block; position: relative; line-height: 0; vertical-align: baseline; text-align: left; white-space: nowrap; }');
    out.push('  .zr-ss > sub, .zr-ss > sup { display: block; position: relative; line-height: 0; }');
    out.push('  .zr-ss > sup { top: -0.5em; } .zr-ss > sub { top: 0.25em; }');
    out.push('  body { font-family: ' + famCss + '; }');
    out.push('}');
    if (NO_NATIVE_MATHML) { out.push('@layer zr-defaults {\n' + MATH_CSS + '\n}'); }
    // Once MathJax has typeset a <math>, the original stays in the DOM (it is the book's text, and the offsets
    // count it) but is taken out of sight: out of flow, clipped, zero-size glyphs.
    out.push('math[data-zr-mj] { position: absolute !important; width: 1px !important; height: 1px !important; overflow: hidden !important;' +
             ' clip: rect(0 0 0 0) !important; font-size: 0 !important; white-space: nowrap !important; margin: 0 !important; padding: 0 !important; }');
    out.push('mjx-container.zr-mjx { color: inherit; }');
    out.push('html { background: ' + s.background + ' !important; }');
    var pad = s.paged ? (s.columns === 2 ? Math.min(6, Math.max(3, s.margin)) : Math.max(3, s.margin)) : s.margin;  // two-up: narrower margins so the columns stay readable
    out.push('body { background: ' + s.background + ' !important; color: ' + s.text + ' !important;' +
             ' margin: 0 !important; padding: 1.4em ' + pad + 'vw 3em !important; box-sizing: border-box !important;' +
             ' max-width: none !important; width: auto !important; }');
    if (s.paged) {
      // Paged: the body is one screen high and flows into columns that extend to the right; a page (or a
      // two-column spread) is exactly one window width, so scrolling by innerWidth turns the page.
      var n = s.columns === 2 ? 2 : 1;
      out.push('html { overflow: hidden !important; height: 100% !important; width: 100% !important;' +
               ' margin: 0 !important; padding: 0 !important; border: 0 !important;' +
               ' min-width: 0 !important; max-width: none !important; box-sizing: border-box !important; }');
      out.push('body { width: 100vw !important; min-width: 0 !important; max-width: none !important;' +
               ' border: 0 !important; height: 100vh !important; padding: 1.4em ' + pad + 'vw 1.6em !important;' +
               ' column-count: ' + n + ' !important; column-width: auto !important;' +
               ' column-gap: ' + (2 * pad) + 'vw !important; column-fill: auto !important; overflow: visible !important; }');
      if (n === 2 && (s.gutterShadow || s.pageEdge)) {
        // Two pages side by side: the shadow is painted on the root (it repeats once per window width, so every spread
        // has it; the body is made transparent so it does not cover it) and a 1 px rule in the middle of the column gap
        // is the page edge.
        if (s.gutterShadow) {
          var gp = s.gutterPx || 30;
          out.push('html { background-image: linear-gradient(to right, transparent calc(50% - ' + gp + 'px), ' + s.gutterShadow +
                   ' 50%, transparent calc(50% + ' + gp + 'px)) !important; background-size: 100vw 100% !important;' +
                   ' background-repeat: repeat-x !important; }');
          out.push('body { background-color: transparent !important; }');
        }
        if (s.pageEdge) {
          out.push('body { column-rule: 1px solid ' + s.pageEdge + ' !important; }');
        }
      }
      out.push('h1, h2, h3, h4, h5, h6 { break-after: avoid; } p { orphans: 2; widows: 2; }');
      out.push('img, svg, figure, table { break-inside: avoid; } img, svg { max-height: calc(100vh - 4.5em); object-fit: contain; }');
    }
    // Highlights: translucent tints (set per theme by the app) that leave the text colour alone, even when the
    // book colours its own text or backgrounds. A note shows as a dotted underline (the note is the tooltip).
    out.push('mark.zr-hl { color: inherit !important; padding: 0; }');
    out.push('mark.zr-hl[data-note] { border-bottom: 2px dotted currentColor; }');
    var hl = s.hl || {};
    for (var hc in hl) {
      if (Object.prototype.hasOwnProperty.call(hl, hc)) {
        out.push('html body mark.zr-hl[data-c="' + hc + '"] { background-color: ' + hl[hc] + ' !important; }');
      }
    }
    // The sentence being read aloud: tinted and underlined, also inside a highlight.
    out.push('mark.zr-speak { color: inherit !important; padding: 0; }');
    out.push('html body mark.zr-speak, html body [data-zr-speaking] { background-color: ' + s.speak +
             ' !important; box-shadow: 0 2px 0 ' + s.accent + '; }');
    out.push('::selection { background: ' + s.accent + '; color: ' + s.accentText + '; }');
    out.push('a, a:link, a:visited { color: ' + s.link + ' !important; }');
    if (!s.publisherStyles) {
      out.push('body { font-family: ' + famCss + ' !important; font-size: ' + s.fontSize + 'px !important;' +
               ' line-height: ' + s.lineHeight + ' !important; }');
      out.push('body *:not(a):not(code):not(pre):not(tt):not(kbd):not(samp):not(math):not(math *):not(mark.zr-hl):not(mark.zr-speak):not([data-zr-speaking]) { color: inherit !important;' +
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
    try {
      var se = document.scrollingElement || document.documentElement;
      var moved = curPaged ? (window.scrollX || se.scrollLeft) > 0 : (window.scrollY || se.scrollTop) > 0;
      if (moved) { keep = currentOffset(); }
    } catch (e) {}
    var st = document.getElementById('zr-style');
    if (!st) {
      st = document.createElement('style');
      st.id = 'zr-style';
      (document.head || document.documentElement).appendChild(st);
    }
    prepareMath();
    prepareSubSup();
    curPaged = !!s.paged;
    curCols = s.columns === 2 ? 2 : 1;
    st.textContent = css(s);
    try {
      // Measure with our defaults switched off, then decide.
      document.documentElement.setAttribute('data-zr-book-subsup', '');
      if (!bookStylesSubSup()) { document.documentElement.removeAttribute('data-zr-book-subsup'); }
    } catch (e) {}
    if (curPaged) { pageInfo(); } else { clearPageTail(); }
    if (fragId) { restorePosition(keep); }
    else if (keep !== null) { scrollToOffset(keep); }
    else if (curPaged) { anchor = 0; window.scrollTo(0, 0); }
  }
  // ---- MathJax (loaded by the app only into chapters that contain <math>) ----
  var mjState = 'none';
  function typesetMath() {
    var maths = document.querySelectorAll('math');
    if (!maths.length) { mjState = 'none'; return; }
    mjState = 'loading';
    var timer = setTimeout(function () { if (mjState === 'loading') { mjState = 'failed: timeout'; } }, 20000);
    var ready;
    try { ready = (window.MathJax && MathJax.startup && MathJax.startup.promise) ? MathJax.startup.promise : Promise.reject(new Error('MathJax is not loaded')); }
    catch (e) { ready = Promise.reject(e); }
    ready.then(function () {
      if (!MathJax.mathml2svg) { throw new Error('MathJax has no mathml2svg'); }
      var keep = null;
      try {
        var se = document.scrollingElement || document.documentElement;
        if ((curPaged ? (window.scrollX || se.scrollLeft) : (window.scrollY || se.scrollTop)) > 0) { keep = currentOffset(); }
      } catch (e1) {}
      if (!document.getElementById('zr-mjx-style')) {
        var sheet = MathJax.svgStylesheet();
        sheet.id = 'zr-mjx-style';
        (document.head || document.documentElement).appendChild(sheet);
      }
      var ok = 0, bad = 0;
      for (var i = 0; i < maths.length; i++) {
        var m = maths[i];
        if (m.hasAttribute('data-zr-mj')) { ok++; continue; }
        try {
          var src = m._zrSrc || new XMLSerializer().serializeToString(m);
          var c = MathJax.mathml2svg(src, {display: m.getAttribute('display') === 'block'});
          if (!c || !c.querySelector('svg') || c.querySelector('[data-mjx-error]') || c.querySelector('merror')) { bad++; continue; }
          var am = c.querySelector('mjx-assistive-mml');
          if (am) { am.remove(); }  // the book's own <math> stays in the DOM: no second copy of the text
          c.classList.add('zr-mjx');
          m.parentNode.insertBefore(c, m);
          m.setAttribute('data-zr-mj', '');
          ok++;
        } catch (e2) { bad++; }
      }
      mjState = ok > 0 ? (bad ? 'ok (' + bad + ' failed)' : 'ok') : 'failed: conversion';
      restorePosition(keep);
    }).catch(function (e) { mjState = 'failed: ' + (e && e.message ? e.message : e); })
      .then(function () { clearTimeout(timer); });
  }

  // ---- highlights (annotations) ----
  // A highlight is a run of <mark class="zr-hl" data-id data-c> elements wrapped around the text nodes in the
  // annotation's offset range. Wrapping splits text nodes but adds no text, and the offset model carries the
  // whitespace state across node boundaries, so offsets never change. Text inside <math> / MathJax output is
  // never wrapped (the typeset equation is an SVG; the book's own <math> stays hidden): a highlight that
  // crosses an equation is drawn on the text around it.
  function inMath(n) {
    for (var p = n.parentNode; p; p = p.parentNode) {
      if (p.nodeType === 1) { var nm = localName(p); if (nm === 'math' || nm === 'mjx-container') { return true; } }
    }
    return false;
  }
  function unwrapMarks() {
    var ms = document.querySelectorAll('mark.zr-hl');
    for (var i = 0; i < ms.length; i++) {
      var m = ms[i], p = m.parentNode;
      if (!p) { continue; }
      while (m.firstChild) { p.insertBefore(m.firstChild, m); }
      p.removeChild(m);
      p.normalize();
    }
    model = null;
  }
  // The raw character range of a text node whose characters lie at offsets [s, e) of the chapter text.
  function rawRange(rec, s, e) {
    var t = rec.node.nodeValue || '', a = -1, b = -1;
    if (rec.pre) {
      a = Math.max(0, s - rec.start); b = Math.min(t.length, e - rec.start);
      return b > a ? {a: a, b: b} : null;
    }
    var pend = rec.pend, ls = rec.ls, out = 0;
    for (var i = 0; i < t.length; i++) {
      var c = t.charAt(i);
      if (isSpace(c)) { pend = true; continue; }
      if (pend && !ls) { out++; }
      pend = false; ls = false;
      var pos = rec.start + out;
      out++;
      if (pos >= e) { break; }
      if (pos >= s) { if (a < 0) { a = i; } b = i + 1; }
    }
    return a >= 0 ? {a: a, b: b} : null;
  }
  function wrapAnnotation(an) {
    var nodes = getModel().nodes, todo = [];
    for (var i = 0; i < nodes.length; i++) {
      var rec = nodes[i];
      if (rec.start >= an.end) { break; }
      if (rec.len === 0 || rec.start + rec.len <= an.start) { continue; }
      if (!rec.node.parentNode || inMath(rec.node)) { continue; }
      var rr = rawRange(rec, an.start, an.end);
      if (rr) { todo.push({node: rec.node, a: rr.a, b: rr.b}); }
    }
    for (var k = 0; k < todo.length; k++) {
      var td = todo[k], r = document.createRange();
      r.setStart(td.node, td.a); r.setEnd(td.node, td.b);
      var mk = document.createElementNS('http://www.w3.org/1999/xhtml', 'mark');
      mk.className = 'zr-hl';
      mk.setAttribute('data-id', String(an.id));
      mk.setAttribute('data-c', an.color || 'yellow');
      if (an.note) { mk.setAttribute('data-note', ''); mk.setAttribute('title', an.note); }
      r.surroundContents(mk);
    }
    model = null;  // the text nodes were split: rebuild the model on next use
    return todo.length > 0;
  }
  // list: [{id, start, end, color, note}]. Returns the ids that could not be drawn (nothing but math there).
  function applyHighlights(list) {
    unwrapMarks();
    var missed = [];
    for (var i = 0; i < list.length; i++) {
      var ok = false;
      try { ok = wrapAnnotation(list[i]); } catch (e) { ok = false; }
      if (!ok) { missed.push(list[i].id); }
    }
    return {count: list.length - missed.length, missed: missed};
  }
  // The current selection as chapter offsets plus the quote and its surroundings.
  function selectionInfo() {
    var sel = window.getSelection();
    if (!sel || sel.rangeCount === 0 || sel.isCollapsed) { return {ok: false, reason: 'empty'}; }
    var rg = sel.getRangeAt(0), m = getModel(), nodes = m.nodes, s = -1, e = -1, sawMath = false;
    for (var i = 0; i < nodes.length; i++) {
      var rec = nodes[i];
      if (rec.len === 0 || !rg.intersectsNode(rec.node)) { continue; }
      if (inMath(rec.node)) { sawMath = true; continue; }
      var t = rec.node.nodeValue || '';
      var a = rec.node === rg.startContainer ? rg.startOffset : 0;
      var b = rec.node === rg.endContainer ? rg.endOffset : t.length;
      if (b <= a) { continue; }
      var so = offsetIn(rec, a), eo = offsetIn(rec, b);
      if (s < 0) { s = so; }
      e = Math.max(e, eo);
    }
    var text = m.text;
    if (s >= 0) {
      while (s < e && isSpace(text.charAt(s))) { s++; }
      while (e > s && isSpace(text.charAt(e - 1))) { e--; }
    }
    if (s < 0 || e <= s) {
      var inM = function (n) { return n && inMath(n.nodeType === 1 ? n.firstChild || n : n); };
      var els = [rg.startContainer, rg.endContainer], reason = 'empty';
      for (var j = 0; j < els.length; j++) {
        for (var p = els[j]; p; p = p.parentNode) {
          if (p.nodeType === 1 && (localName(p) === 'math' || localName(p) === 'mjx-container')) { reason = 'math'; }
        }
      }
      return {ok: false, reason: sawMath ? 'math' : reason};
    }
    return {ok: true, start: s, end: e, quote: text.slice(s, e), prefix: text.slice(Math.max(0, s - 40), s),
            suffix: text.substr(e, 40), touchesMath: sawMath};
  }
  function markAtPoint(x, y) {
    var el = document.elementFromPoint(x, y);
    while (el && !(el.nodeType === 1 && localName(el) === 'mark' && el.classList.contains('zr-hl'))) { el = el.parentElement; }
    return el ? parseInt(el.getAttribute('data-id'), 10) : 0;
  }
  function contextInfo(x, y) { return {sel: selectionInfo(), mark: markAtPoint(x, y)}; }
  // For tests: what is drawn, per annotation id.
  function marks() {
    var out = {}, ms = document.querySelectorAll('mark.zr-hl');
    for (var i = 0; i < ms.length; i++) {
      var id = ms[i].getAttribute('data-id');
      if (!out[id]) { out[id] = {text: '', color: ms[i].getAttribute('data-c'), note: ms[i].getAttribute('title') || '', pieces: 0}; }
      out[id].text += ms[i].textContent; out[id].pieces++;
    }
    return out;
  }
  function clearSelection() { var s = window.getSelection(); if (s) { s.removeAllRanges(); } }
  function selectRange(s, e) {
    var a = locate(s), b = locate(Math.max(s, e - 1));
    if (!a || !b) { return false; }
    var r = document.createRange();
    r.setStart(a.rec.node, Math.min(a.idx, (a.rec.node.nodeValue || '').length));
    r.setEnd(b.rec.node, Math.min(b.idx + 1, (b.rec.node.nodeValue || '').length));
    var sel = window.getSelection(); sel.removeAllRanges(); sel.addRange(r);
    return true;
  }
  // ---- read aloud ----
  function outermostMath(n) {
    var found = null;
    for (var p = n.parentNode; p; p = p.parentNode) {
      if (p.nodeType === 1 && localName(p) === 'math') { found = p; }
    }
    return found;
  }
  // The chapter text, the stretches of it that are equations, and where reading would start: at the selection,
  // else at the top of the page.
  function speechSource() {
    var m = getModel(), math = [], last = null;
    for (var i = 0; i < m.nodes.length; i++) {
      var rec = m.nodes[i];
      if (rec.len === 0) { continue; }
      var el = outermostMath(rec.node);
      if (!el) { continue; }
      var end = Math.min(m.text.length, rec.start + rec.len);
      if (el === last) { math[math.length - 1][1] = end; }
      else { math.push([rec.start, end]); last = el; }
    }
    // A space before the first symbol belongs to the words around the equation.
    for (var k = 0; k < math.length; k++) {
      while (math[k][0] < math[k][1] && isSpace(m.text.charAt(math[k][0]))) { math[k][0]++; }
    }
    var sel = selectionInfo();
    return {text: m.text, math: math, selected: !!sel.ok, from: sel.ok ? sel.start : currentOffset()};
  }
  function unspeak() {
    var i, marked = document.querySelectorAll('[data-zr-speaking]');
    for (i = 0; i < marked.length; i++) { marked[i].removeAttribute('data-zr-speaking'); }
    var ms = document.querySelectorAll('mark.zr-speak');
    for (i = 0; i < ms.length; i++) {
      var mk = ms[i], p = mk.parentNode;
      if (!p) { continue; }
      while (mk.firstChild) { p.insertBefore(mk.firstChild, mk); }
      p.removeChild(mk);
      p.normalize();
    }
    if (ms.length) { model = null; }
  }
  // Turns or scrolls to the spoken sentence, unless enough of it is already in view.
  function reveal(els) {
    var rects = [];
    for (var i = 0; i < els.length; i++) {
      var list = els[i].getClientRects();
      for (var j = 0; j < list.length; j++) {
        if (list[j].width > 1 && list[j].height > 1) { rects.push(list[j]); }
      }
    }
    if (!rects.length) { return; }
    var first = rects[0], lastRect = rects[rects.length - 1];
    if (curPaged) {
      for (var k = 0; k < rects.length; k++) {
        if (rects[k].right > 2 && rects[k].left < window.innerWidth - 2) { return; }
      }
      fragId = null;
      setPage(Math.max(0, Math.floor((first.left + (window.scrollX || 0) + 1) / pageStride())));
      anchor = topOffset();
    } else if (first.top < 0 || lastRect.bottom > window.innerHeight) {
      fragId = null;
      window.scrollTo(0, Math.max(0, window.scrollY + first.top - window.innerHeight * 0.15));
      anchor = topOffset();
      anchorY = window.scrollY;
    }
  }
  // Marks the sentence at offsets [s, e) as the one being spoken.
  function speakMark(s, e) {
    unspeak();
    var nodes = getModel().nodes, todo = [], els = [];
    for (var i = 0; i < nodes.length; i++) {
      var rec = nodes[i];
      if (rec.start >= e) { break; }
      if (rec.len === 0 || rec.start + rec.len <= s || !rec.node.parentNode) { continue; }
      if (inMath(rec.node)) {
        var m = outermostMath(rec.node);
        if (m && !m.hasAttribute('data-zr-speaking')) {
          m.setAttribute('data-zr-speaking', '');
          var drawn = m.previousElementSibling;
          if (drawn && localName(drawn) === 'mjx-container') { drawn.setAttribute('data-zr-speaking', ''); els.push(drawn); }
          else { els.push(m); }
        }
        continue;
      }
      var rr = rawRange(rec, s, e);
      if (rr) { todo.push({node: rec.node, a: rr.a, b: rr.b}); }
    }
    for (var k = 0; k < todo.length; k++) {
      var r = document.createRange();
      r.setStart(todo[k].node, todo[k].a); r.setEnd(todo[k].node, todo[k].b);
      var mk = document.createElementNS('http://www.w3.org/1999/xhtml', 'mark');
      mk.className = 'zr-speak';
      r.surroundContents(mk);
      els.push(mk);
    }
    model = null;
    reveal(els);
  }
  // For tests: the text marked as being spoken.
  function speaking() {
    var out = '', ms = document.querySelectorAll('mark.zr-speak');
    for (var i = 0; i < ms.length; i++) { out += ms[i].textContent; }
    return out;
  }
  window.__zr = {
    speechSource: speechSource,
    speakMark: speakMark,
    unspeak: unspeak,
    speaking: speaking,
    applyHighlights: applyHighlights,
    selectionInfo: selectionInfo,
    contextInfo: contextInfo,
    markAtPoint: markAtPoint,
    marks: marks,
    clearSelection: clearSelection,
    selectRange: selectRange,
    text: function () { return getModel().text; },
    state: state,
    scrollToOffset: scrollToOffset,
    scrollToFragment: scrollToFragment,
    fragmentPending: function () { return fragId !== null; },
    fragmentRect: function (id) {
      var t = fragmentTarget(id);
      if (!t) { return null; }
      var r = (t.media || t.first).getBoundingClientRect();
      return {left: r.left, top: r.top, right: r.right, bottom: r.bottom, w: window.innerWidth, h: window.innerHeight,
              media: !!t.media};
    },
    selectAtOffset: selectAtOffset,
    snippetAt: function (n) {
      var t = getModel().text;
      return t.substr(Math.max(0, n), 140).replace(/\s+/g, ' ').trim().substr(0, 100);
    },
    applySettings: applySettings,
    typesetMath: typesetMath,
    mathState: function () { return mjState; },
    turn: turn,
    toEnd: toEnd,
    gotoPage: gotoPage,
    pageInfo: pageInfo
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
  o.insert(QStringLiteral("paged"), s.paged);
  o.insert(QStringLiteral("columns"), s.columns);
  o.insert(QStringLiteral("background"), cssColor(t.background));
  o.insert(QStringLiteral("text"), cssColor(t.text));
  o.insert(QStringLiteral("link"), cssColor(t.link));
  o.insert(QStringLiteral("border"), cssColor(t.border));
  o.insert(QStringLiteral("accent"), cssColor(t.accent));
  o.insert(QStringLiteral("accentText"), cssColor(t.accentText));
  QColor speak = t.accent;
  speak.setAlphaF(0.28F);
  o.insert(QStringLiteral("speak"), cssRgba(speak));
  // two-page spread: gutter shadow and page edge (empty = none)
  o.insert(QStringLiteral("gutterShadow"), t.gutterShadow.alpha() > 0 ? cssRgba(t.gutterShadow) : QString());
  o.insert(QStringLiteral("gutterPx"), t.gutterPx);
  o.insert(QStringLiteral("pageEdge"), t.pageEdge.alpha() > 0 ? cssColor(t.pageEdge) : QString());
  QJsonObject hl;
  for (const QString& name : {QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("blue"),
                              QStringLiteral("pink"), QStringLiteral("orange")}) {
    hl.insert(name, cssRgba(t.highlight(name)));
  }
  o.insert(QStringLiteral("hl"), hl);
  return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString readerApplyScript(const ReaderSettings& settings, const ReaderTheme& theme) {
  return QStringLiteral("window.__zr && window.__zr.applySettings(%1);").arg(readerSettingsJson(settings, theme));
}

}  // namespace zreader
