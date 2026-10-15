#pragma once

#include "EpubBook.hpp"

#include <QSet>
#include <QString>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlSchemeHandler>

#include <memory>

namespace zreader {

// Registers the epub:// scheme. Must run before the QApplication is created
// (Chromium needs to know the scheme at start-up). Flags: SecureScheme only;
// the scheme is not local, so book pages cannot reach file:// URLs, and it has
// no CORS, cookie or CSP-bypass privileges.
void registerEpubScheme();

// True when `data` parses as strict XML (no DTD-less HTML entities, no unclosed tags).
bool isWellFormedXml(const QByteArray& data);

// Serves files of the open book out of the zip into the web view; nothing is
// extracted to disk. Lives in the GUI thread (Qt calls requestStarted there).
class EpubSchemeHandler : public QWebEngineUrlSchemeHandler {
  Q_OBJECT
 public:
  explicit EpubSchemeHandler(QObject* parent = nullptr);

  void setBook(std::shared_ptr<EpubBook> book, qint64 bookId);
  void clearBook();
  qint64 bookId() const { return bookId_; }
  // Zip paths to serve as text/html instead of XHTML (for chapters whose markup
  // is not well-formed XML, which Chromium refuses to render as XHTML).
  void setLenient(const QString& zipPath, bool lenient);
  bool isLenient(const QString& zipPath) const { return lenient_.contains(zipPath); }
  // True when a served copy of this chapter contains <math> (decided on the bytes, once, when served).
  bool chapterHasMath(const QString& zipPath) const { return math_.contains(zipPath); }

  void requestStarted(QWebEngineUrlRequestJob* job) override;

 private:
  std::shared_ptr<EpubBook> book_;
  qint64 bookId_ = -1;
  QSet<QString> lenient_;
  QSet<QString> checked_;
  QSet<QString> math_;
};

// Blocks every request that is not for the epub scheme (no network, no file://).
class BlockNetworkInterceptor : public QWebEngineUrlRequestInterceptor {
  Q_OBJECT
 public:
  explicit BlockNetworkInterceptor(QObject* parent = nullptr) : QWebEngineUrlRequestInterceptor(parent) {}
  void interceptRequest(QWebEngineUrlRequestInfo& info) override;
  // Also used by tests.
  static bool isAllowed(const QUrl& url);
};

}  // namespace zreader
