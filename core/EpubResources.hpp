#pragma once

#include "EpubBook.hpp"

#include <QByteArray>
#include <QString>
#include <QUrl>

namespace zreader {

// The URL scheme the reader serves book files under: epub://b<book-id>/<zip path>.
// (The host is "b<id>", not the bare number, because a numeric host would be
// parsed as an IPv4 address.)
inline constexpr char kEpubScheme[] = "epub";

QUrl epubUrl(qint64 bookId, const QString& zipPath);
// The book id of an epub:// URL, or -1.
qint64 epubBookId(const QUrl& url);
// The zip path (percent-decoded, normalised, never above the root) an epub://
// URL points at, without the fragment.
QString epubZipPath(const QUrl& url);

struct EpubResource {
  int status = 404;  // 200, 403 or 404
  QByteArray mime;
  QByteArray data;
};

// Looks up one file of the book for the scheme handler. Only files listed in
// the OPF manifest are served (no META-INF, no arbitrary zip entries). XHTML is
// served as application/xhtml+xml, other types with the manifest's media type
// (or one guessed from the suffix).
EpubResource loadEpubResource(const EpubBook& book, const QUrl& url);

}  // namespace zreader
