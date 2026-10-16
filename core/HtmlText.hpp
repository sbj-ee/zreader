#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace zreader {

// Decodes the bytes of an XHTML/HTML chapter to a QString: honours a BOM, an
// XML declaration encoding= or a <meta charset>, and defaults to UTF-8.
QString decodeMarkup(const QByteArray& bytes);

// Decodes a named HTML entity (without & and ;), e.g. "nbsp" or "mdash".
// *ok is false for unknown names.
QString htmlNamedEntity(const QString& name, bool* ok);

// Plain text of an (X)HTML chapter: tags stripped, entities decoded,
// script/style/head content dropped, whitespace collapsed inside paragraphs.
// Block elements (p, div, h1..h6, li, ...) start a new paragraph; paragraphs are
// separated by a blank line ("\n\n"); <br> becomes a single "\n". Tolerant of
// malformed markup (it is a scanner, not an XML parser), so one bad chapter
// never blocks an import.
QString htmlToText(const QString& html);
inline QString htmlToText(const QByteArray& bytes) { return htmlToText(decodeMarkup(bytes)); }

// The number of words in a text: runs of letters or digits (an apostrophe or hyphen inside a word does not split it).
qint64 countWords(const QString& text);

// A paragraph-sized slice of a chapter's text for full-text indexing.
struct TextChunk {
  qint64 offset = 0;  // start offset (UTF-16 units) in the chapter text
  QString text;
};

// Splits chapter text (paragraphs separated by blank lines) into chunks: tiny
// consecutive paragraphs are merged until a chunk reaches minChars; paragraphs
// longer than maxChars are split at whitespace.
QList<TextChunk> chunkText(const QString& text, int minChars = 200, int maxChars = 2000);

}  // namespace zreader
