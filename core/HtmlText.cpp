#include "HtmlText.hpp"

#include <QHash>
#include <QSet>
#include <QStringDecoder>

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace zreader {

namespace {

const QSet<QString>& blockTags() {
  static const QSet<QString> tags = {
      QStringLiteral("p"),          QStringLiteral("div"),        QStringLiteral("h1"),
      QStringLiteral("h2"),         QStringLiteral("h3"),         QStringLiteral("h4"),
      QStringLiteral("h5"),         QStringLiteral("h6"),         QStringLiteral("li"),
      QStringLiteral("ul"),         QStringLiteral("ol"),         QStringLiteral("dl"),
      QStringLiteral("dt"),         QStringLiteral("dd"),         QStringLiteral("tr"),
      QStringLiteral("table"),      QStringLiteral("blockquote"), QStringLiteral("pre"),
      QStringLiteral("section"),    QStringLiteral("article"),    QStringLiteral("aside"),
      QStringLiteral("header"),     QStringLiteral("footer"),     QStringLiteral("nav"),
      QStringLiteral("figure"),     QStringLiteral("figcaption"), QStringLiteral("hr"),
      QStringLiteral("body"),       QStringLiteral("address"),    QStringLiteral("fieldset"),
      QStringLiteral("caption"),    QStringLiteral("details"),    QStringLiteral("summary"),
      QStringLiteral("main"),
  };
  return tags;
}

const QSet<QString>& skipTags() {
  static const QSet<QString> tags = {QStringLiteral("script"), QStringLiteral("style"),
                                     QStringLiteral("head"), QStringLiteral("template")};
  return tags;
}

QString namedEntityImpl(const QString& name, bool* ok) {
  static const QHash<QString, QString> table = {
      {QStringLiteral("amp"), QStringLiteral("&")},
      {QStringLiteral("lt"), QStringLiteral("<")},
      {QStringLiteral("gt"), QStringLiteral(">")},
      {QStringLiteral("quot"), QStringLiteral("\"")},
      {QStringLiteral("apos"), QStringLiteral("'")},
      {QStringLiteral("nbsp"), QStringLiteral(" ")},
      {QStringLiteral("ensp"), QStringLiteral(" ")},
      {QStringLiteral("emsp"), QStringLiteral(" ")},
      {QStringLiteral("thinsp"), QStringLiteral(" ")},
      {QStringLiteral("shy"), QString()},
      {QStringLiteral("zwj"), QString()},
      {QStringLiteral("zwnj"), QString()},
      {QStringLiteral("copy"), QStringLiteral("\u00A9")},
      {QStringLiteral("reg"), QStringLiteral("\u00AE")},
      {QStringLiteral("trade"), QStringLiteral("\u2122")},
      {QStringLiteral("mdash"), QStringLiteral("\u2014")},
      {QStringLiteral("ndash"), QStringLiteral("\u2013")},
      {QStringLiteral("hellip"), QStringLiteral("\u2026")},
      {QStringLiteral("lsquo"), QStringLiteral("\u2018")},
      {QStringLiteral("rsquo"), QStringLiteral("\u2019")},
      {QStringLiteral("sbquo"), QStringLiteral("\u201A")},
      {QStringLiteral("ldquo"), QStringLiteral("\u201C")},
      {QStringLiteral("rdquo"), QStringLiteral("\u201D")},
      {QStringLiteral("bdquo"), QStringLiteral("\u201E")},
      {QStringLiteral("laquo"), QStringLiteral("\u00AB")},
      {QStringLiteral("raquo"), QStringLiteral("\u00BB")},
      {QStringLiteral("bull"), QStringLiteral("\u2022")},
      {QStringLiteral("middot"), QStringLiteral("\u00B7")},
      {QStringLiteral("times"), QStringLiteral("\u00D7")},
      {QStringLiteral("divide"), QStringLiteral("\u00F7")},
      {QStringLiteral("minus"), QStringLiteral("\u2212")},
      {QStringLiteral("plusmn"), QStringLiteral("\u00B1")},
      {QStringLiteral("deg"), QStringLiteral("\u00B0")},
      {QStringLiteral("micro"), QStringLiteral("\u00B5")},
      {QStringLiteral("sect"), QStringLiteral("\u00A7")},
      {QStringLiteral("para"), QStringLiteral("\u00B6")},
      {QStringLiteral("dagger"), QStringLiteral("\u2020")},
      {QStringLiteral("euro"), QStringLiteral("\u20AC")},
      {QStringLiteral("pound"), QStringLiteral("\u00A3")},
      {QStringLiteral("yen"), QStringLiteral("\u00A5")},
      {QStringLiteral("cent"), QStringLiteral("\u00A2")},
      {QStringLiteral("frac12"), QStringLiteral("\u00BD")},
      {QStringLiteral("frac14"), QStringLiteral("\u00BC")},
      {QStringLiteral("frac34"), QStringLiteral("\u00BE")},
      {QStringLiteral("larr"), QStringLiteral("\u2190")},
      {QStringLiteral("rarr"), QStringLiteral("\u2192")},
      {QStringLiteral("infin"), QStringLiteral("\u221E")},
      {QStringLiteral("ne"), QStringLiteral("\u2260")},
      {QStringLiteral("le"), QStringLiteral("\u2264")},
      {QStringLiteral("ge"), QStringLiteral("\u2265")},
      {QStringLiteral("omega"), QStringLiteral("\u03C9")},
      {QStringLiteral("Omega"), QStringLiteral("\u03A9")},
      {QStringLiteral("mu"), QStringLiteral("\u03BC")},
      {QStringLiteral("pi"), QStringLiteral("\u03C0")},
      {QStringLiteral("alpha"), QStringLiteral("\u03B1")},
      {QStringLiteral("beta"), QStringLiteral("\u03B2")},
      {QStringLiteral("eacute"), QStringLiteral("\u00E9")},
      {QStringLiteral("egrave"), QStringLiteral("\u00E8")},
      {QStringLiteral("agrave"), QStringLiteral("\u00E0")},
      {QStringLiteral("aacute"), QStringLiteral("\u00E1")},
      {QStringLiteral("uuml"), QStringLiteral("\u00FC")},
      {QStringLiteral("ouml"), QStringLiteral("\u00F6")},
      {QStringLiteral("auml"), QStringLiteral("\u00E4")},
      {QStringLiteral("ntilde"), QStringLiteral("\u00F1")},
      {QStringLiteral("ccedil"), QStringLiteral("\u00E7")},
  };
  const auto it = table.constFind(name);
  *ok = (it != table.constEnd());
  return *ok ? it.value() : QString();
}

// Decodes the entity whose text (between '&' and ';') is `body`.
QString decodeEntity(const QString& body, bool* ok) {
  *ok = false;
  if (body.isEmpty()) {
    return QString();
  }
  if (body.at(0) == QLatin1Char('#')) {
    bool numOk = false;
    uint cp = 0;
    if (body.size() > 1 && (body.at(1) == QLatin1Char('x') || body.at(1) == QLatin1Char('X'))) {
      cp = body.mid(2).toUInt(&numOk, 16);
    } else {
      cp = body.mid(1).toUInt(&numOk, 10);
    }
    if (!numOk || cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      return QString();
    }
    *ok = true;
    if (cp == 0xA0) {
      return QStringLiteral(" ");
    }
    return QString::fromUcs4(reinterpret_cast<const char32_t*>(&cp), 1);
  }
  return namedEntityImpl(body, ok);
}

class TextBuilder {
 public:
  void addText(const QString& s, bool preserve) {
    for (const QChar c : s) {
      if (preserve) {
        current_.append(c == QLatin1Char('\r') ? QChar(u'\n') : c);
        pendingSpace_ = false;
        continue;
      }
      if (c.isSpace()) {
        pendingSpace_ = true;
        continue;
      }
      if (pendingSpace_ && !current_.isEmpty() && !current_.endsWith(QLatin1Char('\n'))) {
        current_.append(QLatin1Char(' '));
      }
      pendingSpace_ = false;
      current_.append(c);
    }
  }
  void lineBreak() {
    trimTrailingSpaces();
    current_.append(QLatin1Char('\n'));
    pendingSpace_ = false;
  }
  void paragraphBreak(bool preserve) {
    if (!preserve) {
      trimTrailingSpaces();
      while (current_.endsWith(QLatin1Char('\n'))) {
        current_.chop(1);
      }
    } else {
      while (current_.endsWith(QLatin1Char('\n'))) {
        current_.chop(1);
      }
    }
    if (!current_.trimmed().isEmpty()) {
      paragraphs_.append(current_);
    }
    current_.clear();
    pendingSpace_ = false;
  }
  QString finish() {
    paragraphBreak(false);
    return paragraphs_.join(QStringLiteral("\n\n"));
  }

 private:
  void trimTrailingSpaces() {
    while (current_.endsWith(QLatin1Char(' '))) {
      current_.chop(1);
    }
  }
  QStringList paragraphs_;
  QString current_;
  bool pendingSpace_ = false;
};

QString localTagName(const QString& raw) {
  QString name = raw.toLower();
  const qsizetype colon = name.indexOf(QLatin1Char(':'));
  if (colon >= 0) {
    name = name.mid(colon + 1);
  }
  return name;
}

}  // namespace

QString htmlNamedEntity(const QString& name, bool* ok) {
  return namedEntityImpl(name, ok);
}

// QStringDecoder knows encodings beyond UTF and Latin-1 only when Qt was built with ICU, which Qt's macOS builds are not.
// Windows-1252, by far the most common one in old books, is decoded here so it is the same on every platform.
static QString decodeWindows1252(const QByteArray& bytes) {
  static constexpr char16_t kHigh[32] = {  // 0x80 to 0x9F; the rest is Latin-1
      0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
      0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
  };
  QString out = QString::fromLatin1(bytes);
  for (QChar& c : out) {
    if (c.unicode() >= 0x80 && c.unicode() <= 0x9F) {
      c = QChar(kHigh[c.unicode() - 0x80]);
    }
  }
  return out;
}

#ifdef Q_OS_MACOS
// Any other encoding the system knows (windows-1251, shift_jis, ...); a null string when it can't be decoded.
static QString decodeWithSystem(const QByteArray& charset, const QByteArray& bytes) {
  const CFStringRef name = CFStringCreateWithCString(nullptr, charset.constData(), kCFStringEncodingASCII);
  if (!name) {
    return {};
  }
  const CFStringEncoding encoding = CFStringConvertIANACharSetNameToEncoding(name);
  CFRelease(name);
  if (encoding == kCFStringEncodingInvalidId) {
    return {};
  }
  const CFStringRef text = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(bytes.constData()),
                                                   static_cast<CFIndex>(bytes.size()), encoding, false);
  if (!text) {
    return {};
  }
  const QString out = QString::fromCFString(text);
  CFRelease(text);
  return out;
}
#endif

QString decodeMarkup(const QByteArray& bytes) {
  if (bytes.startsWith("\xEF\xBB\xBF")) {
    return QString::fromUtf8(bytes.constData() + 3, bytes.size() - 3);
  }
  if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF")) {
    QStringDecoder dec(QStringDecoder::Utf16);
    return dec.decode(bytes);
  }
  // Look for an explicit non-UTF-8 charset in the first 1 KiB.
  const QByteArray head = bytes.left(1024).toLower();
  QByteArray charset;
  qsizetype p = head.indexOf("encoding=");
  if (p < 0) {
    p = head.indexOf("charset=");
  }
  if (p >= 0) {
    p = head.indexOf('=', p) + 1;
    while (p < head.size() && (head[p] == '"' || head[p] == '\'' || head[p] == ' ')) {
      ++p;
    }
    qsizetype e = p;
    while (e < head.size() && head[e] != '"' && head[e] != '\'' && head[e] != ' ' &&
           head[e] != '>' && head[e] != '?' && head[e] != ';' && head[e] != '/') {
      ++e;
    }
    charset = head.mid(p, e - p);
  }
  if (charset == "windows-1252" || charset == "cp1252" || charset == "x-cp1252") {
    return decodeWindows1252(bytes);
  }
  if (!charset.isEmpty() && charset != "utf-8" && charset != "utf8") {
    QStringDecoder dec(charset.constData());
    if (dec.isValid()) {
      return dec.decode(bytes);
    }
#ifdef Q_OS_MACOS
    if (const QString text = decodeWithSystem(charset, bytes); !text.isEmpty()) {
      return text;
    }
#endif
  }
  return QString::fromUtf8(bytes);
}

QString htmlToText(const QString& html) {
  TextBuilder out;
  const qsizetype n = html.size();
  qsizetype i = 0;
  int preDepth = 0;
  while (i < n) {
    const QChar c = html.at(i);
    if (c == QLatin1Char('<')) {
      // Comment
      if (html.mid(i, 4) == QLatin1String("<!--")) {
        const qsizetype e = html.indexOf(QLatin1String("-->"), i + 4);
        i = (e < 0) ? n : e + 3;
        continue;
      }
      // CDATA: keep the text
      if (html.mid(i, 9) == QLatin1String("<![CDATA[")) {
        const qsizetype e = html.indexOf(QLatin1String("]]>"), i + 9);
        const qsizetype stop = (e < 0) ? n : e;
        out.addText(html.mid(i + 9, stop - (i + 9)), preDepth > 0);
        i = (e < 0) ? n : e + 3;
        continue;
      }
      // Doctype / processing instruction
      if (i + 1 < n && (html.at(i + 1) == QLatin1Char('!') || html.at(i + 1) == QLatin1Char('?'))) {
        const qsizetype e = html.indexOf(QLatin1Char('>'), i + 1);
        i = (e < 0) ? n : e + 1;
        continue;
      }
      // A '<' not followed by a tag-name start or '/' is literal text.
      const qsizetype nameStart = i + 1;
      const bool closing = nameStart < n && html.at(nameStart) == QLatin1Char('/');
      const qsizetype nm = closing ? nameStart + 1 : nameStart;
      if (nm >= n || !html.at(nm).isLetter()) {
        out.addText(QStringLiteral("<"), preDepth > 0);
        ++i;
        continue;
      }
      // Find the end of the tag, respecting quoted attribute values.
      qsizetype j = nm;
      QChar quote;
      while (j < n) {
        const QChar ch = html.at(j);
        if (!quote.isNull()) {
          if (ch == quote) {
            quote = QChar();
          }
        } else if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
          quote = ch;
        } else if (ch == QLatin1Char('>')) {
          break;
        }
        ++j;
      }
      qsizetype nameEnd = nm;
      while (nameEnd < j && !html.at(nameEnd).isSpace() && html.at(nameEnd) != QLatin1Char('/') &&
             html.at(nameEnd) != QLatin1Char('>')) {
        ++nameEnd;
      }
      const QString name = localTagName(html.mid(nm, nameEnd - nm));
      const bool selfClosing = (j > 0 && j <= n && j - 1 >= nm && html.at(j - 1) == QLatin1Char('/'));
      i = (j < n) ? j + 1 : n;

      if (!closing && skipTags().contains(name) && !selfClosing) {
        // Drop everything up to the matching close tag.
        const qsizetype e = html.indexOf(QLatin1String("</") + name, i, Qt::CaseInsensitive);
        if (e < 0) {
          i = n;
        } else {
          const qsizetype gt = html.indexOf(QLatin1Char('>'), e);
          i = (gt < 0) ? n : gt + 1;
        }
        continue;
      }
      if (name == QLatin1String("br")) {
        out.lineBreak();
        continue;
      }
      if (name == QLatin1String("pre")) {
        if (closing) {
          out.paragraphBreak(true);
          if (preDepth > 0) {
            --preDepth;
          }
        } else {
          out.paragraphBreak(false);
          ++preDepth;
        }
        continue;
      }
      if (blockTags().contains(name)) {
        out.paragraphBreak(preDepth > 0);
      }
      continue;
    }
    if (c == QLatin1Char('&')) {
      const qsizetype semi = html.indexOf(QLatin1Char(';'), i + 1);
      if (semi > i + 1 && semi - i <= 10) {
        bool ok = false;
        const QString rep = decodeEntity(html.mid(i + 1, semi - i - 1), &ok);
        if (ok) {
          out.addText(rep, preDepth > 0);
          i = semi + 1;
          continue;
        }
      }
      out.addText(QStringLiteral("&"), preDepth > 0);
      ++i;
      continue;
    }
    // Plain text run up to the next markup character.
    qsizetype e = i + 1;
    while (e < n && html.at(e) != QLatin1Char('<') && html.at(e) != QLatin1Char('&')) {
      ++e;
    }
    out.addText(html.mid(i, e - i), preDepth > 0);
    i = e;
  }
  return out.finish();
}

QList<TextChunk> chunkText(const QString& text, int minChars, int maxChars) {
  QList<TextChunk> chunks;
  if (maxChars < 1) {
    maxChars = 1;
  }
  const QString sep = QStringLiteral("\n\n");
  qsizetype pos = 0;
  const qsizetype n = text.size();
  TextChunk cur;
  bool open = false;
  auto flush = [&]() {
    if (open && !cur.text.trimmed().isEmpty()) {
      chunks.append(cur);
    }
    cur = TextChunk();
    open = false;
  };
  while (pos < n) {
    qsizetype end = text.indexOf(sep, pos);
    if (end < 0) {
      end = n;
    }
    qsizetype p = pos;
    while (p < end) {  // split overlong paragraphs at whitespace
      qsizetype stop = end;
      if (stop - p > maxChars) {
        stop = p + maxChars;
        const qsizetype ws = text.lastIndexOf(QLatin1Char(' '), stop);
        if (ws > p + maxChars / 2) {
          stop = ws;
        }
      }
      const QString piece = text.mid(p, stop - p);
      if (open && cur.text.size() + piece.size() + 2 > maxChars) {
        flush();
      }
      if (!open) {
        cur.offset = p;
        cur.text = piece;
        open = true;
      } else {
        cur.text += sep + piece;
      }
      if (cur.text.size() >= minChars) {
        flush();
      }
      p = stop;
      while (p < end && text.at(p) == QLatin1Char(' ')) {
        ++p;
      }
    }
    pos = end + sep.size();
  }
  flush();
  return chunks;
}

qint64 countWords(const QString& text) {
  qint64 words = 0;
  bool in = false;
  for (qsizetype i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);
    const bool joiner = in && (c == QLatin1Char('\'') || c == QLatin1Char('-') || c == QChar(0x2019)) &&
                        i + 1 < text.size() && text.at(i + 1).isLetterOrNumber();
    if (c.isLetterOrNumber() || joiner) {
      if (!in) {
        ++words;
        in = true;
      }
    } else {
      in = false;
    }
  }
  return words;
}

}  // namespace zreader
