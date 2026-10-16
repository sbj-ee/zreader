#include "ReaderWidget.hpp"

#include "EpubResources.hpp"
#include "EpubSchemeHandler.hpp"
#include "MathJaxAssets.hpp"
#include "ReaderScript.hpp"
#include "RichTextDelegate.hpp"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QEvent>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QRegularExpression>
#include <QSplitter>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineView>
#include <QtConcurrent>

#include <algorithm>

namespace zreader {

namespace {
constexpr int kHrefRole = Qt::UserRole + 1;
constexpr int kOffsetRole = Qt::UserRole + 2;
constexpr int kIdRole = Qt::UserRole + 3;

QString pathOfHref(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.left(h) : href;
}
QString fragmentOfHref(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.mid(h + 1) : QString();
}
}  // namespace

// Keeps navigation inside the open book: link clicks to anything but epub:// are
// refused (and reported), as is any epub:// URL of another book.
class ReaderPage : public QWebEnginePage {
  Q_OBJECT
 public:
  using QWebEnginePage::QWebEnginePage;
  qint64 allowedBookId = -1;

 signals:
  void externalLinkBlocked(const QUrl& url);

 protected:
  bool acceptNavigationRequest(const QUrl& url, NavigationType type, bool isMainFrame) override {
    Q_UNUSED(isMainFrame)
    if (url.scheme() == QLatin1String(kEpubScheme)) {
      return epubBookId(url) == allowedBookId;
    }
    if (url.scheme() == QLatin1String("about") || url.scheme() == QLatin1String("data") ||
        url.scheme() == QLatin1String("chrome-error")) {
      return true;
    }
    if (type == NavigationTypeLinkClicked) {
      emit externalLinkBlocked(url);
    }
    return false;
  }
  void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel, const QString&, int, const QString&) override {}
};

ReaderWidget::ReaderWidget(Library* library, QWidget* parent)
    : QWidget(parent), library_(library), theme_(readerThemeById(settings_.themeId)) {
  buildUi();
  buildActions();
  installScripts();
  applyThemeToPage();

  connect(&loadWatcher_, &QFutureWatcher<LoadResult>::finished, this, &ReaderWidget::onBookLoaded);
  pollTimer_.setInterval(400);
  connect(&pollTimer_, &QTimer::timeout, this, &ReaderWidget::poll);
  saveTimer_.setSingleShot(true);
  saveTimer_.setInterval(1200);
  connect(&saveTimer_, &QTimer::timeout, this, &ReaderWidget::saveNow);
}

ReaderWidget::~ReaderWidget() {
  pollTimer_.stop();
  saveTimer_.stop();
  saveNow();
  // The page must go before its profile.
  delete view_;
  view_ = nullptr;
  delete page_;
  page_ = nullptr;
  delete profile_;
  profile_ = nullptr;
}

QWebEnginePage* ReaderWidget::page() const { return page_; }

void ReaderWidget::buildUi() {
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  split_ = new QSplitter(Qt::Horizontal, this);
  layout->addWidget(split_);

  // An off-the-record profile: nothing (cache, cookies, storage) is written to disk.
  profile_ = new QWebEngineProfile(QString());
  profile_->setHttpCacheType(QWebEngineProfile::MemoryHttpCache);
  profile_->setPersistentCookiesPolicy(QWebEngineProfile::NoPersistentCookies);
  handler_ = new EpubSchemeHandler(profile_);
  profile_->installUrlSchemeHandler(QByteArray(kEpubScheme), handler_);
  profile_->setUrlRequestInterceptor(new BlockNetworkInterceptor(profile_));

  page_ = new ReaderPage(profile_, nullptr);
  QWebEngineSettings* ws = page_->settings();
  ws->setAttribute(QWebEngineSettings::JavascriptEnabled, false);  // book scripts never run
  ws->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, false);
  ws->setAttribute(QWebEngineSettings::JavascriptCanAccessClipboard, false);
  ws->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);
  ws->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, false);
  ws->setAttribute(QWebEngineSettings::AllowRunningInsecureContent, false);
  ws->setAttribute(QWebEngineSettings::PluginsEnabled, false);
  ws->setAttribute(QWebEngineSettings::PdfViewerEnabled, false);
  ws->setAttribute(QWebEngineSettings::WebGLEnabled, false);
  ws->setAttribute(QWebEngineSettings::Accelerated2dCanvasEnabled, false);
  ws->setAttribute(QWebEngineSettings::AutoLoadIconsForPage, false);
  ws->setAttribute(QWebEngineSettings::HyperlinkAuditingEnabled, false);
  ws->setAttribute(QWebEngineSettings::DnsPrefetchEnabled, false);
  ws->setAttribute(QWebEngineSettings::ScreenCaptureEnabled, false);
  ws->setAttribute(QWebEngineSettings::ErrorPageEnabled, true);
  ws->setAttribute(QWebEngineSettings::ShowScrollBars, true);
  ws->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, true);
  ws->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, false);

  view_ = new QWebEngineView(split_);
  view_->setPage(page_);
  view_->installEventFilter(this);
  if (view_->focusProxy()) {
    view_->focusProxy()->installEventFilter(this);
  }
  view_->setContextMenuPolicy(Qt::NoContextMenu);
  split_->addWidget(view_);

  connect(page_, &QWebEnginePage::loadFinished, this, &ReaderWidget::onLoadFinished);
  connect(page_, &QWebEnginePage::urlChanged, this, &ReaderWidget::onUrlChanged);
  connect(static_cast<ReaderPage*>(page_), &ReaderPage::externalLinkBlocked, this, [this](const QUrl& u) {
    emit statusMessage(tr("External links are disabled (%1).").arg(u.toString().left(80)));
  });

  // Side panel.
  tabs_ = new QTabWidget(split_);
  tabs_->setMinimumWidth(240);
  split_->addWidget(tabs_);
  split_->setStretchFactor(0, 1);
  split_->setStretchFactor(1, 0);
  split_->setSizes({900, 320});
  split_->setCollapsible(0, false);

  toc_ = new QTreeWidget(tabs_);
  toc_->setHeaderHidden(true);
  toc_->setIndentation(14);
  toc_->setUniformRowHeights(true);
  toc_->setExpandsOnDoubleClick(false);
  tabs_->addTab(toc_, tr("Contents"));

  bookmarks_ = new QListWidget(tabs_);
  bookmarks_->setWordWrap(true);
  bookmarks_->setContextMenuPolicy(Qt::CustomContextMenu);
  tabs_->addTab(bookmarks_, tr("Bookmarks"));

  auto* searchPage = new QWidget(tabs_);
  auto* sl = new QVBoxLayout(searchPage);
  sl->setContentsMargins(4, 4, 4, 4);
  searchEdit_ = new QLineEdit(searchPage);
  searchEdit_->setPlaceholderText(tr("Search in this book"));
  searchEdit_->setClearButtonEnabled(true);
  sl->addWidget(searchEdit_);
  searchStatus_ = new QLabel(searchPage);
  searchStatus_->setForegroundRole(QPalette::PlaceholderText);
  sl->addWidget(searchStatus_);
  results_ = new QListWidget(searchPage);
  results_->setItemDelegate(new RichTextDelegate(results_));
  results_->setUniformItemSizes(false);
  results_->setResizeMode(QListView::Adjust);  // rows re-wrap (and re-size) when the panel changes width
  results_->setWordWrap(true);
  results_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  results_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  sl->addWidget(results_, 1);
  tabs_->addTab(searchPage, tr("Search"));

  tabs_->setVisible(false);

  connect(toc_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
    const QString href = it->data(0, kHrefRole).toString();
    if (!href.isEmpty()) {
      goToHref(href);
    }
  });
  connect(toc_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it) {
    const QString href = it->data(0, kHrefRole).toString();
    if (!href.isEmpty() && QUrl(href).toString() != lastTocPath_) {
      goToHref(href);
    }
  });
  connect(bookmarks_, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
    jumpTo(it->data(kHrefRole).toString(), it->data(kOffsetRole).toLongLong());
  });
  connect(bookmarks_, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
    jumpTo(it->data(kHrefRole).toString(), it->data(kOffsetRole).toLongLong());
  });
  connect(bookmarks_, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) {
    QListWidgetItem* it = bookmarks_->itemAt(p);
    if (!it) {
      return;
    }
    QMenu menu(this);
    QAction* del = menu.addAction(tr("Delete bookmark"));
    if (menu.exec(bookmarks_->viewport()->mapToGlobal(p)) == del) {
      library_->removeBookmark(it->data(kIdRole).toLongLong());
      refreshBookmarks();
    }
  });
  auto* delAction = new QAction(tr("Delete bookmark"), bookmarks_);
  delAction->setShortcut(QKeySequence::Delete);
  delAction->setShortcutContext(Qt::WidgetShortcut);
  connect(delAction, &QAction::triggered, this, [this] {
    if (auto* it = bookmarks_->currentItem()) {
      library_->removeBookmark(it->data(kIdRole).toLongLong());
      refreshBookmarks();
    }
  });
  bookmarks_->addAction(delAction);
  connect(searchEdit_, &QLineEdit::returnPressed, this, [this] { runSearch(searchEdit_->text()); });
  connect(results_, &QListWidget::itemActivated, this, &ReaderWidget::activateHit);
  connect(results_, &QListWidget::itemClicked, this, &ReaderWidget::activateHit);
}

void ReaderWidget::buildActions() {
  backAction_ = new QAction(tr("Library"), this);
  backAction_->setToolTip(tr("Back to the library (Esc)"));
  backAction_->setShortcut(Qt::Key_Escape);
  connect(backAction_, &QAction::triggered, this, &ReaderWidget::backRequested);

  prevAction_ = new QAction(tr("Previous chapter"), this);
  prevAction_->setToolTip(tr("Previous chapter (Ctrl+Left)"));
  prevAction_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Left), QKeySequence(Qt::Key_BracketLeft)});
  connect(prevAction_, &QAction::triggered, this, &ReaderWidget::previousChapter);
  nextAction_ = new QAction(tr("Next chapter"), this);
  nextAction_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Right), QKeySequence(Qt::Key_BracketRight)});
  connect(nextAction_, &QAction::triggered, this, &ReaderWidget::nextChapter);

  contentsAction_ = new QAction(tr("Contents"), this);
  contentsAction_->setCheckable(true);
  contentsAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
  connect(contentsAction_, &QAction::triggered, this, [this](bool on) { showPanel(on ? 0 : -1); });

  bookmarkAction_ = new QAction(tr("Add bookmark"), this);
  bookmarkAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
  connect(bookmarkAction_, &QAction::triggered, this, &ReaderWidget::addBookmark);

  searchAction_ = new QAction(tr("Search in book"), this);
  searchAction_->setShortcut(QKeySequence::Find);
  connect(searchAction_, &QAction::triggered, this, [this] {
    showPanel(2);
    searchEdit_->setFocus();
    searchEdit_->selectAll();
  });
  findNextAction_ = new QAction(tr("Next hit"), this);
  findNextAction_->setShortcut(Qt::Key_F3);
  connect(findNextAction_, &QAction::triggered, this, [this] { stepHit(+1); });
  findPrevAction_ = new QAction(tr("Previous hit"), this);
  findPrevAction_->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3));
  connect(findPrevAction_, &QAction::triggered, this, [this] { stepHit(-1); });

  appearanceAction_ = new QAction(tr("Appearance…"), this);
  appearanceAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
  connect(appearanceAction_, &QAction::triggered, this, &ReaderWidget::appearanceRequested);

  biggerAction_ = new QAction(tr("Bigger text"), this);
  biggerAction_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)});
  connect(biggerAction_, &QAction::triggered, this, [this] {
    ReaderSettings s = settings_;
    s.fontSize += 1;
    setSettings(s);
    emit settingsChanged(settings_);
  });
  smallerAction_ = new QAction(tr("Smaller text"), this);
  smallerAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Minus));
  connect(smallerAction_, &QAction::triggered, this, [this] {
    ReaderSettings s = settings_;
    s.fontSize -= 1;
    setSettings(s);
    emit settingsChanged(settings_);
  });

  resetSizeAction_ = new QAction(tr("Actual size"), this);
  resetSizeAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
  connect(resetSizeAction_, &QAction::triggered, this, [this] {
    ReaderSettings s = settings_;
    s.fontSize = ReaderSettings().fontSize;
    setSettings(s);
    emit settingsChanged(settings_);
  });

  const QList<QAction*> all = {backAction_,   prevAction_,    nextAction_,     contentsAction_,
                               bookmarkAction_, searchAction_, findNextAction_, findPrevAction_,
                               appearanceAction_, biggerAction_, smallerAction_, resetSizeAction_};
  for (QAction* a : all) {
    a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(a);
  }
}

void ReaderWidget::installScripts() {
  QWebEngineScriptCollection& coll = page_->scripts();
  const auto old = coll.find(QStringLiteral("zreader"));
  for (const QWebEngineScript& s : old) {
    coll.remove(s);
  }
  QWebEngineScript script;
  script.setName(QStringLiteral("zreader"));
  script.setWorldId(QWebEngineScript::ApplicationWorld);  // the isolated world
  script.setInjectionPoint(QWebEngineScript::DocumentReady);
  script.setRunsOnSubFrames(false);
  script.setSourceCode(readerLibraryScript() + readerApplyScript(settings_, theme_));
  coll.insert(script);
}

void ReaderWidget::applyThemeToPage() { page_->setBackgroundColor(theme_.background); }

void ReaderWidget::setSettings(const ReaderSettings& settings) {
  ReaderSettings s = settings;
  s.sanitize();
  if (s == settings_) {
    return;
  }
  settings_ = s;
  theme_ = readerThemeById(s.themeId);
  applyThemeToPage();
  installScripts();
  if (book_) {
    page_->runJavaScript(readerApplyScript(settings_, theme_), QWebEngineScript::ApplicationWorld);
  }
}

void ReaderWidget::setTheme(const ReaderTheme& theme) {
  ReaderSettings s = settings_;
  s.themeId = theme.id;
  setSettings(s);
}

void ReaderWidget::evaluate(const QString& script, std::function<void(const QVariant&)> callback) {
  page_->runJavaScript(script, QWebEngineScript::ApplicationWorld,
                       [cb = std::move(callback)](const QVariant& v) {
                         if (cb) {
                           cb(v);
                         }
                       });
}

// ---- loading ----

void ReaderWidget::setLoading(bool loading, const QString& message) {
  if (loading_ == loading) {
    if (loading) {
      emit loadingChanged(true, message);
    }
    return;
  }
  loading_ = loading;
  emit loadingChanged(loading, message);
}

void ReaderWidget::openBook(qint64 bookId) {
  request_ = Request{};
  request_.bookId = bookId;
  const auto state = library_->readingState(bookId);
  if (state) {
    request_.href = state->spineHref;
    request_.offset = state->charOffset;
    request_.hasTarget = true;
  }
  openBookAt(bookId, request_.href, request_.offset);
}

void ReaderWidget::openBookAt(qint64 bookId, const QString& spineHref, qint64 charOffset, const QString& findTerm) {
  closeBook();
  const auto rec = library_->book(bookId);
  if (!rec) {
    emit openFailed(tr("That book is not in the library."));
    return;
  }
  request_ = Request{bookId, spineHref, charOffset, findTerm, !spineHref.isEmpty()};
  title_ = rec->title;
  setLoading(true, tr("Loading “%1”…").arg(rec->title));
  ++loadGeneration_;
  const QString path = rec->filePath;
  loadWatcher_.setFuture(QtConcurrent::run([path]() {
    LoadResult r;
    std::unique_ptr<EpubBook> b = EpubBook::open(path, &r.error);
    if (b) {
      // Warm the chapter text index? No: just parse. Reading a chapter happens on demand.
      r.book = std::shared_ptr<EpubBook>(std::move(b));
    }
    return r;
  }));
}

void ReaderWidget::onBookLoaded() {
  LoadResult r = loadWatcher_.result();
  if (!r.book) {
    setLoading(false);
    emit openFailed(tr("Could not open the book: %1").arg(r.error));
    request_ = Request{};
    return;
  }
  book_ = r.book;
  bookId_ = request_.bookId;
  handler_->setBook(book_, bookId_);
  static_cast<ReaderPage*>(page_)->allowedBookId = bookId_;
  library_->markOpened(bookId_);
  savedOnce_ = false;
  dirty_ = false;
  lastOffset_ = 0;
  lastFrac_ = 0.0;
  rebuildToc();
  refreshBookmarks();
  results_->clear();
  searchStatus_->clear();
  searchEdit_->clear();

  int idx = 0;
  if (request_.hasTarget) {
    const int found = book_->spineIndexForHref(request_.href);
    if (found >= 0) {
      idx = found;
    } else {
      request_.offset = 0;
    }
  } else {
    idx = nextLinear(-1, +1);
    if (idx < 0) {
      idx = 0;
    }
  }
  pollTimer_.start();
  emit bookOpened(bookId_, title_);
  navigateToSpine(idx, request_.hasTarget ? request_.offset : 0, request_.term);
}

void ReaderWidget::closeBook() {
  pollTimer_.stop();
  saveTimer_.stop();
  saveNow();
  const bool had = bookId_ > 0;
  if (loadWatcher_.isRunning()) {
    loadWatcher_.future().waitForFinished();
  }
  bookId_ = -1;
  book_.reset();
  handler_->clearBook();
  static_cast<ReaderPage*>(page_)->allowedBookId = -1;
  pending_ = Pending{};
  restoring_ = false;
  pollInFlight_ = false;
  toc_->clear();
  bookmarks_->clear();
  results_->clear();
  if (page_ && page_->url().isValid() && page_->url().scheme() == QLatin1String(kEpubScheme)) {
    page_->setUrl(QUrl(QStringLiteral("about:blank")));
  }
  setLoading(false);
  if (had) {
    emit bookClosed();
  }
}

QString ReaderWidget::currentSpineHref() const {
  if (!book_ || spineIndex_ < 0 || spineIndex_ >= book_->spine().size()) {
    return QString();
  }
  return book_->spine().at(spineIndex_).href;
}

int ReaderWidget::nextLinear(int from, int step) const {
  if (!book_) {
    return -1;
  }
  const int n = int(book_->spine().size());
  for (int i = from + step; i >= 0 && i < n; i += step) {
    if (book_->spine().at(i).linear) {
      return i;
    }
  }
  return -1;
}

void ReaderWidget::navigateToSpine(int index, qint64 offset, const QString& findTerm, const QString& fragment,
                                   bool toEnd) {
  if (!book_ || index < 0 || index >= book_->spine().size()) {
    return;
  }
  if (bookId_ > 0 && !restoring_) {
    saveNow();  // the position in the chapter we are leaving
  }
  const QString href = book_->spine().at(index).href;
  QUrl url = epubUrl(bookId_, href);
  if (!fragment.isEmpty()) {
    url.setFragment(fragment);
  }
  const bool sameDoc = index == spineIndex_ && page_->url().scheme() == QLatin1String(kEpubScheme) &&
                       page_->url().adjusted(QUrl::RemoveFragment) == url.adjusted(QUrl::RemoveFragment) &&
                       !loading_;
  spineIndex_ = index;
  restoring_ = true;
  pending_.offset = offset;
  pending_.findTerm = findTerm;
  pending_.toEnd = toEnd;
  lastOffset_ = std::max<qint64>(0, offset);
  lastFrac_ = 0.0;
  dirty_ = false;
  if (sameDoc && fragment.isEmpty()) {
    if (toEnd) {
      page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.toEnd();"), QWebEngineScript::ApplicationWorld);
    } else {
      jumpInPage(offset, findTerm);
    }
    pending_ = Pending{};
    QTimer::singleShot(450, this, [this] { restoring_ = false; });
    return;
  }
  page_->setUrl(url);
}

void ReaderWidget::onUrlChanged(const QUrl& url) {
  if (!book_ || epubBookId(url) != bookId_) {
    return;
  }
  const QString zipPath = epubZipPath(url);
  const int idx = book_->spineIndexForHref(zipPath);
  if (idx >= 0 && idx != spineIndex_) {
    // The user followed a link inside the book.
    spineIndex_ = idx;
    pending_ = Pending{};
    restoring_ = true;
    lastOffset_ = 0;
    lastFrac_ = 0.0;
  }
  highlightTocFor(zipPath);
}

void ReaderWidget::onLoadFinished(bool ok) {
  if (!book_) {
    setLoading(false);
    return;
  }
  if (!ok) {
    setLoading(false);
    restoring_ = false;
    emit statusMessage(tr("Could not load this chapter."));
    return;
  }
  const QString zipPath = epubZipPath(page_->url());
  // Chromium cannot render XHTML that is not well-formed XML; serve such a chapter as HTML instead.
  const QPointer<ReaderWidget> self(this);
  page_->runJavaScript(
      QStringLiteral("window.__zr ? JSON.stringify(window.__zr.state()) : ''"), QWebEngineScript::ApplicationWorld,
      [self, zipPath](const QVariant& v) {
        ReaderWidget* w = self.data();
        if (!w || !w->book_) {
          return;
        }
        const QJsonObject o = QJsonDocument::fromJson(v.toString().toUtf8()).object();
        const bool parseError = o.value(QStringLiteral("parseError")).toBool();
        if (parseError && !w->handler_->isLenient(zipPath)) {
          w->handler_->setLenient(zipPath, true);
          w->page_->triggerAction(QWebEnginePage::ReloadAndBypassCache);
          return;
        }
        w->startMathJax(zipPath);
        if (w->pending_.toEnd) {
          const QString toEnd = QStringLiteral("window.__zr && window.__zr.toEnd();");
          w->page_->runJavaScript(toEnd, QWebEngineScript::ApplicationWorld);
          QTimer::singleShot(300, w, [self, toEnd] {
            ReaderWidget* ww = self.data();
            if (ww && ww->restoring_ && ww->page_) {
              ww->page_->runJavaScript(toEnd, QWebEngineScript::ApplicationWorld);
            }
          });
        } else if (w->pending_.offset > 0 || !w->pending_.findTerm.isEmpty()) {
          w->jumpInPage(w->pending_.offset, w->pending_.findTerm);
        }
        w->pending_ = Pending{};
        w->setLoading(false);
        emit w->chapterLoaded(w->spineIndex_);
        if (QWidget* fw = QApplication::focusWidget(); !fw || !w->tabs_->isAncestorOf(fw)) {
          w->view_->setFocus();
        }
        QTimer::singleShot(450, w, [self] {
          if (ReaderWidget* ww = self.data()) {
            ww->restoring_ = false;
          }
        });
      });
}

// Chapters that contain <math> get MathJax (bundled, offline) typesetting their equations as SVG; a chapter
// without math never loads it. It runs in our isolated world only, so book scripts stay off. If the asset
// is missing or MathJax fails, the CSS MathML layout remains.
void ReaderWidget::startMathJax(const QString& zipPath) {
  mathState_ = QStringLiteral("none");
  if (!handler_->chapterHasMath(zipPath)) {
    return;
  }
  const QString js = readerMathJaxScript();
  if (js.isEmpty()) {
    mathState_ = QStringLiteral("unavailable");
    return;
  }
  mathState_ = QStringLiteral("requested");
  page_->runJavaScript(js, QWebEngineScript::ApplicationWorld);
}

void ReaderWidget::jumpInPage(qint64 offset, const QString& findTerm) {
  const QString js = QStringLiteral("window.__zr && window.__zr.scrollToOffset(%1);").arg(std::max<qint64>(0, offset));
  page_->runJavaScript(js, QWebEngineScript::ApplicationWorld);
  // Layout can still shift a little (images, fonts): settle once more.
  if (offset > 0) {
    const QPointer<ReaderWidget> self(this);
    QTimer::singleShot(300, this, [self, js] {
      ReaderWidget* w = self.data();
      if (w && w->restoring_ && w->page_) {
        w->page_->runJavaScript(js, QWebEngineScript::ApplicationWorld);
      }
    });
  }
  if (!findTerm.isEmpty()) {
    page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.selectAtOffset(%1);").arg(std::max<qint64>(0, offset)),
                         QWebEngineScript::ApplicationWorld);
    const QPointer<ReaderWidget> self(this);
    QTimer::singleShot(120, this, [self, findTerm] {
      ReaderWidget* w = self.data();
      if (w && w->page_) {
        w->page_->findText(findTerm);
      }
    });
  }
}

// ---- position ----

double ReaderWidget::currentProgress() const {
  if (!book_ || book_->spine().isEmpty()) {
    return 0.0;
  }
  const double n = double(book_->spine().size());
  return std::clamp((double(spineIndex_) + lastFrac_) / n, 0.0, 1.0);
}

void ReaderWidget::poll() {
  if (!book_ || loading_ || pollInFlight_ || restoring_ || !isVisible()) {
    return;
  }
  pollInFlight_ = true;
  const QPointer<ReaderWidget> self(this);
  const quint64 gen = loadGeneration_;
  page_->runJavaScript(QStringLiteral("window.__zr ? JSON.stringify(window.__zr.state()) : ''"),
                       QWebEngineScript::ApplicationWorld, [self, gen](const QVariant& v) {
                         ReaderWidget* w = self.data();
                         if (!w) {
                           return;
                         }
                         w->pollInFlight_ = false;
                         if (gen != w->loadGeneration_ || w->restoring_ || !w->book_) {
                           return;
                         }
                         const QJsonObject o = QJsonDocument::fromJson(v.toString().toUtf8()).object();
                         if (!o.isEmpty()) {
                           w->handleState(o.toVariantMap());
                         }
                       });
}

void ReaderWidget::handleState(const QVariantMap& state) {
  const qint64 offset = state.value(QStringLiteral("offset")).toLongLong();
  const double frac = state.value(QStringLiteral("frac")).toDouble();
  lastAtBottom_ = state.value(QStringLiteral("atBottom")).toBool();
  const bool paged = state.value(QStringLiteral("paged")).toBool();
  const int page = paged ? state.value(QStringLiteral("page")).toInt() : 0;
  const int pages = paged ? std::max(1, state.value(QStringLiteral("pages")).toInt()) : 1;
  const bool pageChanged = page != lastPage_ || pages != lastPages_;
  lastPage_ = page;
  lastPages_ = pages;
  if (!savedOnce_ || offset != lastOffset_ || std::abs(frac - lastFrac_) > 1e-6) {
    lastOffset_ = offset;
    lastFrac_ = frac;
    dirty_ = true;
    saveTimer_.start(savedOnce_ ? 1200 : 200);
    emit positionChanged(currentProgress());
  }
  if (pageChanged) {
    emit pageInfoChanged();
  }
}

void ReaderWidget::saveNow() {
  if (!book_ || bookId_ <= 0 || !dirty_ || spineIndex_ < 0 || spineIndex_ >= book_->spine().size()) {
    return;
  }
  ReadingState st;
  st.bookId = bookId_;
  st.spineHref = book_->spine().at(spineIndex_).href;
  st.charOffset = lastOffset_;
  st.progress = currentProgress();
  const bool lastChapter = nextLinear(spineIndex_, +1) < 0;
  st.finished = lastChapter && lastAtBottom_;
  if (st.finished) {
    st.progress = 1.0;
  }
  if (library_->saveReadingState(st)) {
    dirty_ = false;
    savedOnce_ = true;
  }
}

// ---- navigation ----

void ReaderWidget::nextChapter() {
  const int n = nextLinear(spineIndex_, +1);
  if (n >= 0) {
    navigateToSpine(n, 0, QString());
  } else {
    emit statusMessage(tr("This is the last chapter."));
  }
}

void ReaderWidget::previousChapter() {
  // Past the first screenful: go to the top of this chapter first.
  const int n = nextLinear(spineIndex_, -1);
  if (n >= 0) {
    navigateToSpine(n, 0, QString());
  } else {
    emit statusMessage(tr("This is the first chapter."));
  }
}

QString ReaderWidget::positionText() const {
  const int pct = int(currentProgress() * 100.0 + 0.5);
  if (settings_.paged && book_) {
    return tr("Page %1 of %2 · %3%").arg(lastPage_ + 1).arg(lastPages_).arg(pct);
  }
  return tr("%1%").arg(pct);
}

void ReaderWidget::turnPage(int direction) {
  if (!book_ || loading_ || turnInFlight_) {
    return;
  }
  if (!settings_.paged) {
    page_->runJavaScript(QStringLiteral("window.scrollBy(0, %1 * window.innerHeight * 0.9);").arg(direction),
                         QWebEngineScript::ApplicationWorld);
    return;
  }
  turnInFlight_ = true;
  const QPointer<ReaderWidget> self(this);
  const quint64 gen = loadGeneration_;
  page_->runJavaScript(QStringLiteral("JSON.stringify(window.__zr ? window.__zr.turn(%1) : {})").arg(direction),
                       QWebEngineScript::ApplicationWorld, [self, direction, gen](const QVariant& v) {
                         ReaderWidget* w = self.data();
                         if (!w) {
                           return;
                         }
                         w->turnInFlight_ = false;
                         if (gen != w->loadGeneration_ || !w->book_) {
                           return;
                         }
                         const QJsonObject o = QJsonDocument::fromJson(v.toString().toUtf8()).object();
                         if (o.value(QStringLiteral("moved")).toBool()) {
                           QVariantMap st = o.toVariantMap();
                           st.insert(QStringLiteral("frac"), o.value(QStringLiteral("pages")).toInt() > 1
                                                                 ? double(o.value(QStringLiteral("page")).toInt()) /
                                                                       (o.value(QStringLiteral("pages")).toInt() - 1)
                                                                 : 0.0);
                           st.insert(QStringLiteral("atBottom"),
                                     o.value(QStringLiteral("page")).toInt() >= o.value(QStringLiteral("pages")).toInt() - 1);
                           w->handleState(st);
                         } else if (o.value(QStringLiteral("paged")).toBool()) {
                           // At the edge of the chapter: carry on into the neighbouring one.
                           if (direction > 0) {
                             w->nextChapter();
                           } else {
                             const int n = w->nextLinear(w->spineIndex_, -1);
                             if (n >= 0) {
                               w->navigateToSpine(n, 0, QString(), QString(), true);
                             } else {
                               emit w->statusMessage(tr("This is the start of the book."));
                             }
                           }
                         }
                       });
}

void ReaderWidget::goToPageEdge(bool end) {
  if (!book_ || loading_) {
    return;
  }
  if (!settings_.paged) {
    page_->runJavaScript(end ? QStringLiteral("window.__zr && window.__zr.toEnd();") : QStringLiteral("window.scrollTo(0,0);"),
                         QWebEngineScript::ApplicationWorld);
    return;
  }
  page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.gotoPage(%1);").arg(end ? 1000000 : 0),
                       QWebEngineScript::ApplicationWorld);
}

bool ReaderWidget::handleReaderKey(QKeyEvent* e) {
  if (!book_ || e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
    return false;
  }
  const bool shift = e->modifiers() & Qt::ShiftModifier;
  if (!settings_.paged) {
    // Continuous scroll: the arrows move between chapters, everything else is the browser's.
    if (!shift && e->key() == Qt::Key_Right) {
      nextChapter();
      return true;
    }
    if (!shift && e->key() == Qt::Key_Left) {
      previousChapter();
      return true;
    }
    return false;
  }
  switch (e->key()) {
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_PageDown:
      turnPage(+1);
      return true;
    case Qt::Key_Space:
      turnPage(shift ? -1 : +1);
      return true;
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_PageUp:
      turnPage(-1);
      return true;
    case Qt::Key_Home:
      goToPageEdge(false);
      return true;
    case Qt::Key_End:
      goToPageEdge(true);
      return true;
    default:
      return false;
  }
}

bool ReaderWidget::eventFilter(QObject* watched, QEvent* event) {
  switch (event->type()) {
    case QEvent::ChildAdded:
      if (watched == view_) {
        if (QObject* c = static_cast<QChildEvent*>(event)->child(); c && c->isWidgetType()) {
          c->installEventFilter(this);
        }
      }
      break;
    case QEvent::KeyPress:
      if (watched->isWidgetType() && (watched == view_ || view_->isAncestorOf(static_cast<QWidget*>(watched)))) {
        if (handleReaderKey(static_cast<QKeyEvent*>(event))) {
          return true;
        }
      }
      break;
    case QEvent::Wheel:
      if (settings_.paged && book_ && watched->isWidgetType() && view_->isAncestorOf(static_cast<QWidget*>(watched))) {
        auto* we = static_cast<QWheelEvent*>(event);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (we->angleDelta().y() != 0 && now - lastWheelMs_ > 220) {
          lastWheelMs_ = now;
          turnPage(we->angleDelta().y() < 0 ? +1 : -1);
        }
        return true;
      }
      break;
    default:
      break;
  }
  return QWidget::eventFilter(watched, event);
}

bool ReaderWidget::goToHref(const QString& zipHref) {
  if (!book_) {
    return false;
  }
  const QString path = pathOfHref(zipHref);
  const int idx = book_->spineIndexForHref(path);
  if (idx < 0) {
    emit statusMessage(tr("That entry is not part of the reading order."));
    return false;
  }
  lastTocPath_ = QUrl(zipHref).toString();
  navigateToSpine(idx, 0, QString(), fragmentOfHref(zipHref));
  return true;
}

void ReaderWidget::jumpTo(const QString& spineHref, qint64 charOffset, const QString& findTerm) {
  if (!book_) {
    return;
  }
  const int idx = book_->spineIndexForHref(spineHref);
  if (idx < 0) {
    return;
  }
  navigateToSpine(idx, charOffset, findTerm);
}

// ---- panels ----

QString ReaderWidget::chapterTitle(int spineIndex) const {
  if (book_ && spineIndex >= 0 && spineIndex < book_->spine().size()) {
    const QString href = book_->spine().at(spineIndex).href;
    for (const TocEntry& e : book_->toc()) {
      if (pathOfHref(e.href) == href) {
        return e.title;
      }
    }
  }
  return tr("Chapter %1").arg(spineIndex + 1);
}

void ReaderWidget::rebuildToc() {
  toc_->clear();
  if (!book_) {
    return;
  }
  QList<QTreeWidgetItem*> stack;  // stack[level] = last item of that level
  for (const TocEntry& e : book_->toc()) {
    QTreeWidgetItem* parent = nullptr;
    const int level = std::max(0, e.level);
    while (stack.size() > level) {
      stack.removeLast();
    }
    if (!stack.isEmpty()) {
      parent = stack.last();
    }
    auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(toc_);
    item->setText(0, e.title);
    item->setToolTip(0, e.title);
    item->setData(0, kHrefRole, e.href);
    stack.append(item);
  }
  if (toc_->topLevelItemCount() == 0) {
    // No nav/NCX: list the reading order.
    for (int i = 0; i < book_->spine().size(); ++i) {
      if (!book_->spine().at(i).linear) {
        continue;
      }
      auto* item = new QTreeWidgetItem(toc_);
      item->setText(0, tr("Section %1").arg(i + 1));
      item->setData(0, kHrefRole, book_->spine().at(i).href);
    }
  }
  toc_->expandToDepth(0);
}

void ReaderWidget::highlightTocFor(const QString& zipPath) {
  QTreeWidgetItemIterator it(toc_);
  while (*it) {
    if (pathOfHref((*it)->data(0, kHrefRole).toString()) == zipPath) {
      QSignalBlocker block(toc_);
      toc_->setCurrentItem(*it);
      toc_->scrollToItem(*it);
      return;
    }
    ++it;
  }
}

void ReaderWidget::refreshBookmarks() {
  bookmarks_->clear();
  if (bookId_ <= 0) {
    return;
  }
  for (const Bookmark& b : library_->bookmarks(bookId_)) {
    auto* item = new QListWidgetItem(bookmarks_);
    QString text = b.label.isEmpty() ? b.snippet : b.label;
    if (!b.label.isEmpty() && !b.snippet.isEmpty()) {
      text += QStringLiteral("\n") + b.snippet;
    }
    item->setText(text);
    item->setData(kHrefRole, b.spineHref);
    item->setData(kOffsetRole, b.charOffset);
    item->setData(kIdRole, b.id);
  }
}

void ReaderWidget::addBookmark() {
  if (!book_ || bookId_ <= 0) {
    return;
  }
  const qint64 offset = lastOffset_;
  const int idx = spineIndex_;
  const QString href = book_->spine().at(idx).href;
  const QString label = QStringLiteral("%1 · %2%").arg(chapterTitle(idx)).arg(int(currentProgress() * 100.0 + 0.5));
  const QPointer<ReaderWidget> self(this);
  page_->runJavaScript(QStringLiteral("window.__zr ? window.__zr.snippetAt(%1) : ''").arg(offset),
                       QWebEngineScript::ApplicationWorld, [self, offset, href, label](const QVariant& v) {
                         ReaderWidget* w = self.data();
                         if (!w || w->bookId_ <= 0) {
                           return;
                         }
                         Bookmark b;
                         b.bookId = w->bookId_;
                         b.spineHref = href;
                         b.charOffset = offset;
                         b.snippet = v.toString();
                         b.label = label;
                         if (w->library_->addBookmark(b) > 0) {
                           w->refreshBookmarks();
                           emit w->statusMessage(tr("Bookmark added."));
                         }
                       });
}

void ReaderWidget::showPanel(int tab) {
  if (tab < 0) {
    tabs_->setVisible(false);
    contentsAction_->setChecked(false);
    return;
  }
  tabs_->setCurrentIndex(std::clamp(tab, 0, 2));
  tabs_->setVisible(true);
  contentsAction_->setChecked(tab == 0);
  const auto sizes = split_->sizes();
  if (sizes.size() == 2 && sizes.at(1) < 200) {
    split_->setSizes({std::max(300, width() - 320), 320});
  }
}

bool ReaderWidget::panelVisible() const { return !tabs_->isHidden(); }

void ReaderWidget::runSearch(const QString& query) {
  results_->clear();
  searchTerm_.clear();
  if (!book_ || bookId_ <= 0) {
    return;
  }
  const QString q = query.trimmed();
  if (q.isEmpty()) {
    searchStatus_->clear();
    return;
  }
  const QList<TextHit> hits = library_->searchInBook(bookId_, q, 300);
  const QStringList words = q.split(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]+")), Qt::SkipEmptyParts);
  searchTerm_ = words.isEmpty() ? q : words.first();
  const QString hl = QStringLiteral("<span style=\"background-color:%1;color:%2;font-weight:bold\">")
                         .arg(cssColor(theme_.accent), cssColor(theme_.accentText));
  for (const TextHit& h : hits) {
    QString snippet = h.snippet.toHtmlEscaped();
    snippet.replace(kHitStart, hl);
    snippet.replace(kHitEnd, QStringLiteral("</span>"));
    snippet.replace(QLatin1Char('\n'), QLatin1Char(' '));
    auto* item = new QListWidgetItem(results_);
    item->setText(QStringLiteral("<b>%1</b><br>%2").arg(chapterTitle(h.spineIndex).toHtmlEscaped(), snippet));
    item->setData(kHrefRole, h.spineHref);
    item->setData(kOffsetRole, h.charOffset);
  }
  searchStatus_->setText(hits.isEmpty() ? tr("No matches.")
                                        : (hits.size() >= 300 ? tr("300+ matches (showing the first 300)")
                                                              : tr("%n match(es)", nullptr, int(hits.size()))));
  results_->update();
}

void ReaderWidget::activateHit(QListWidgetItem* item) {
  if (!item) {
    return;
  }
  jumpTo(item->data(kHrefRole).toString(), item->data(kOffsetRole).toLongLong(), searchTerm_);
}

void ReaderWidget::stepHit(int step) {
  const int n = results_->count();
  if (n == 0) {
    return;
  }
  int row = results_->currentRow();
  row = row < 0 ? (step > 0 ? 0 : n - 1) : (row + step + n) % n;
  results_->setCurrentRow(row);
  activateHit(results_->item(row));
}

}  // namespace zreader

#include "ReaderWidget.moc"
