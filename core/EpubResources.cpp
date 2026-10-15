#include "EpubResources.hpp"

#include <QMimeDatabase>
#include <QSet>

namespace zreader {

QUrl epubUrl(qint64 bookId, const QString& zipPath) {
  QUrl url;
  url.setScheme(QString::fromLatin1(kEpubScheme));
  url.setHost(QStringLiteral("b%1").arg(bookId));
  // Keep '#' out of the path: split an anchor off the zip path.
  const qsizetype hash = zipPath.indexOf(QLatin1Char('#'));
  const QString path = hash >= 0 ? zipPath.left(hash) : zipPath;
  url.setPath(QStringLiteral("/") + path, QUrl::DecodedMode);
  if (hash >= 0) {
    url.setFragment(zipPath.mid(hash + 1));
  }
  return url;
}

qint64 epubBookId(const QUrl& url) {
  if (url.scheme() != QLatin1String(kEpubScheme)) {
    return -1;
  }
  const QString host = url.host();
  if (host.size() < 2 || host.at(0) != QLatin1Char('b')) {
    return -1;
  }
  bool ok = false;
  const qint64 id = host.mid(1).toLongLong(&ok);
  return ok && id > 0 ? id : -1;
}

QString epubZipPath(const QUrl& url) {
  // path() is decoded already; resolveHref would decode a second time, so
  // re-encode the '%' signs first.
  QString path = url.path(QUrl::FullyDecoded);
  path.replace(QLatin1Char('%'), QStringLiteral("%25"));
  path.replace(QLatin1Char('#'), QStringLiteral("%23"));
  return EpubBook::resolveHref(QString(), path);
}

EpubResource loadEpubResource(const EpubBook& book, const QUrl& url) {
  EpubResource res;
  const QString path = epubZipPath(url);
  if (path.isEmpty()) {
    return res;
  }
  const ManifestItem* item = nullptr;
  for (const ManifestItem& m : book.manifest()) {
    if (m.href == path) {
      item = &m;
      break;
    }
  }
  if (!item) {
    // Tolerate case differences like the zip lookup does, but still only manifest files.
    for (const ManifestItem& m : book.manifest()) {
      if (m.href.compare(path, Qt::CaseInsensitive) == 0) {
        item = &m;
        break;
      }
    }
  }
  if (!item) {
    res.status = 404;
    return res;
  }
  QByteArray data;
  if (!book.readEntry(item->href, &data)) {
    res.status = 404;
    return res;
  }
  QString mime = item->mediaType.trimmed().toLower();
  const bool xhtml = mime == QLatin1String("application/xhtml+xml") || mime == QLatin1String("text/html") ||
                     item->href.endsWith(QLatin1String(".xhtml"), Qt::CaseInsensitive) ||
                     item->href.endsWith(QLatin1String(".html"), Qt::CaseInsensitive) ||
                     item->href.endsWith(QLatin1String(".htm"), Qt::CaseInsensitive);
  if (xhtml) {
    mime = QStringLiteral("application/xhtml+xml");
  } else if (mime.isEmpty() || mime == QLatin1String("application/octet-stream")) {
    mime = QMimeDatabase().mimeTypeForFile(item->href, QMimeDatabase::MatchExtension).name();
  }
  res.status = 200;
  res.mime = mime.toUtf8();
  res.data = std::move(data);
  return res;
}

}  // namespace zreader
