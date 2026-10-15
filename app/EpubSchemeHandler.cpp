#include "EpubSchemeHandler.hpp"

#include "EpubResources.hpp"

#include <QBuffer>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>

namespace zreader {

void registerEpubScheme() {
  QWebEngineUrlScheme scheme{QByteArray(kEpubScheme)};
  scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
  scheme.setFlags(QWebEngineUrlScheme::SecureScheme);
  QWebEngineUrlScheme::registerScheme(scheme);
}

EpubSchemeHandler::EpubSchemeHandler(QObject* parent) : QWebEngineUrlSchemeHandler(parent) {}

void EpubSchemeHandler::setBook(std::shared_ptr<EpubBook> book, qint64 bookId) {
  book_ = std::move(book);
  bookId_ = bookId;
  lenient_.clear();
}

void EpubSchemeHandler::clearBook() {
  book_.reset();
  bookId_ = -1;
  lenient_.clear();
}

void EpubSchemeHandler::setLenient(const QString& zipPath, bool lenient) {
  if (lenient) {
    lenient_.insert(zipPath);
  } else {
    lenient_.remove(zipPath);
  }
}

void EpubSchemeHandler::requestStarted(QWebEngineUrlRequestJob* job) {
  const QUrl url = job->requestUrl();
  if (!book_ || epubBookId(url) != bookId_) {
    job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    return;
  }
  EpubResource res = loadEpubResource(*book_, url);
  if (res.status != 200) {
    job->fail(res.status == 403 ? QWebEngineUrlRequestJob::RequestDenied : QWebEngineUrlRequestJob::UrlNotFound);
    return;
  }
  QByteArray mime = res.mime;
  if (mime == "application/xhtml+xml" && lenient_.contains(epubZipPath(url))) {
    mime = "text/html";
  }
  auto* buffer = new QBuffer(job);
  buffer->setData(res.data);
  buffer->open(QIODevice::ReadOnly);
  job->reply(mime, buffer);
}

bool BlockNetworkInterceptor::isAllowed(const QUrl& url) {
  return url.scheme() == QLatin1String(kEpubScheme) || url.scheme() == QLatin1String("about") || url.scheme() == QLatin1String("data") ||
         url.scheme() == QLatin1String("chrome-error");
}

void BlockNetworkInterceptor::interceptRequest(QWebEngineUrlRequestInfo& info) {
  if (!isAllowed(info.requestUrl())) {
    info.block(true);
  }
}

}  // namespace zreader
