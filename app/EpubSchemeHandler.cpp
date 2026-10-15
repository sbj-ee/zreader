#include "EpubSchemeHandler.hpp"

#include "EpubResources.hpp"
#include "MathJaxAssets.hpp"

#include <QBuffer>
#include <QXmlStreamReader>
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
  checked_.clear();
  math_.clear();
}

void EpubSchemeHandler::clearBook() {
  book_.reset();
  bookId_ = -1;
  lenient_.clear();
  checked_.clear();
  math_.clear();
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
  if ((mime == "application/xhtml+xml" || mime == "text/html") && chapterBytesHaveMath(res.data)) {
    math_.insert(epubZipPath(url));
  }
  const QString zipPath = epubZipPath(url);
  if (mime == "application/xhtml+xml" && !checked_.contains(zipPath)) {
    // Chromium's XML parser turns any well-formedness problem (including HTML entities such as &nbsp; with
    // no DTD) into an error page. Decide up front, with a strict parse, whether this chapter can be served
    // as XHTML at all; otherwise serve it as text/html so the lenient HTML parser (which also understands
    // inline <math> and <svg>) handles it.
    checked_.insert(zipPath);
    if (!isWellFormedXml(res.data)) {
      lenient_.insert(zipPath);
    }
  }
  if (mime == "application/xhtml+xml" && lenient_.contains(epubZipPath(url))) {
    mime = "text/html";
  }
  auto* buffer = new QBuffer(job);
  buffer->setData(res.data);
  buffer->open(QIODevice::ReadOnly);
  job->reply(mime, buffer);
}

bool isWellFormedXml(const QByteArray& data) {
  QXmlStreamReader xml(data);
  while (!xml.atEnd()) {
    xml.readNext();
  }
  return !xml.hasError();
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
