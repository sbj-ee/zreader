#include "ReaderWidget.hpp"

#include "Anchor.hpp"
#include "AnnotationExport.hpp"
#include "EpubResources.hpp"
#include "EpubSchemeHandler.hpp"
#include "MathJaxAssets.hpp"
#include "NoteDialog.hpp"
#include "ReaderScript.hpp"
#include "SpeechEngine.hpp"
#include "ReturnActivates.hpp"
#include "RichTextDelegate.hpp"
#include "TocMatch.hpp"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QEvent>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QImage>
#include <QMouseEvent>
#include <QElapsedTimer>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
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
constexpr int kTocIndexRole = Qt::UserRole + 9;  // index into EpubBook::toc() (0.4.1)
constexpr int kIdRole = Qt::UserRole + 3;
constexpr int kPlainRole = Qt::UserRole + 4;  // lower-case text the panel filters search

bool dialogsOn() { return !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS"); }
QString shortDate(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd")); }
QString clipText(const QString& s, int n) {
  const QString t = s.simplified();
  return t.size() > n ? t.left(n) + QStringLiteral("…") : t;
}
QIcon swatchIcon(const QString& color) {
  QPixmap pm(14, 14);
  pm.fill(ReaderTheme::swatch(color));
  return QIcon(pm);
}
QString colorTitle(const QString& color) { return color.left(1).toUpper() + color.mid(1); }
void filterList(QListWidget* list, const QString& text) {
  const QString f = text.trimmed().toLower();
  for (int i = 0; i < list->count(); ++i) {
    list->item(i)->setHidden(!f.isEmpty() && !list->item(i)->data(kPlainRole).toString().contains(f));
  }
}
QListWidget* makeRichList(QWidget* parent) {
  auto* l = new QListWidget(parent);
  l->setItemDelegate(new RichTextDelegate(l));
  l->setUniformItemSizes(false);
  l->setResizeMode(QListView::Adjust);  // rows re-wrap (and re-size) when the panel changes width
  l->setWordWrap(true);
  l->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  l->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  l->setContextMenuPolicy(Qt::CustomContextMenu);
  return l;
}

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
  buildSpeechActions();
  installScripts();
  applyThemeToPage();

  connect(&loadWatcher_, &QFutureWatcher<LoadResult>::finished, this, &ReaderWidget::onBookLoaded);
  pollTimer_.setInterval(400);
  connect(&pollTimer_, &QTimer::timeout, this, &ReaderWidget::poll);
  queuePump_.setInterval(60);
  connect(&queuePump_, &QTimer::timeout, this, &ReaderWidget::pumpQueuedTurns);
  saveTimer_.setSingleShot(true);
  saveTimer_.setInterval(1200);
  connect(&saveTimer_, &QTimer::timeout, this, &ReaderWidget::saveNow);
}

ReaderWidget::~ReaderWidget() {
  if (speech_) {
    stopReading();
    speech_->disconnect(this);
    if (speech_->parent() == this) {
      delete speech_;  // stops Piper while the widget is whole
    }
  }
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
  view_->setContextMenuPolicy(Qt::CustomContextMenu);  // our own menu (see requestContextMenu)
  split_->addWidget(view_);
  // The page-turn picture lies over the view (a sibling, so grabbing the view never captures it).
  overlay_ = new PageTurnOverlay(this);
  overlay_->setThemeId(theme_.id);
  connect(overlay_, &PageTurnOverlay::settled, this, &ReaderWidget::onTurnSettled);

  connect(page_, &QWebEnginePage::loadFinished, this, &ReaderWidget::onLoadFinished);
  connect(page_, &QWebEnginePage::urlChanged, this, &ReaderWidget::onUrlChanged);
  connect(static_cast<ReaderPage*>(page_), &ReaderPage::externalLinkBlocked, this, [this](const QUrl& u) {
    emit statusMessage(tr("External links are disabled (%1).").arg(u.toString().left(80)));
  });

  // Side panel.
  tabs_ = new QTabWidget(split_);
  tabs_->setMinimumWidth(300);  // room for the four tab titles
  split_->addWidget(tabs_);
  split_->setStretchFactor(0, 1);
  split_->setStretchFactor(1, 0);
  split_->setSizes({900, 380});
  split_->setCollapsible(0, false);

  toc_ = new QTreeWidget(tabs_);
  toc_->setHeaderHidden(true);
  toc_->setIndentation(14);
  toc_->setUniformRowHeights(true);
  toc_->setExpandsOnDoubleClick(false);
  tabs_->addTab(toc_, tr("Contents"));

  auto* bmPage = new QWidget(tabs_);
  auto* bl = new QVBoxLayout(bmPage);
  bl->setContentsMargins(4, 4, 4, 4);
  bookmarkFilter_ = new QLineEdit(bmPage);
  bookmarkFilter_->setObjectName(QStringLiteral("bookmarkFilter"));
  bookmarkFilter_->setPlaceholderText(tr("Filter bookmarks"));
  bookmarkFilter_->setClearButtonEnabled(true);
  bl->addWidget(bookmarkFilter_);
  bookmarks_ = makeRichList(bmPage);
  bookmarks_->setObjectName(QStringLiteral("bookmarkList"));
  bl->addWidget(bookmarks_, 1);
  auto* bmAll = new QPushButton(tr("All Books…"), bmPage);
  bmAll->setToolTip(tr("Bookmarks, highlights and notes of every book"));
  bl->addWidget(bmAll);
  tabs_->addTab(bmPage, tr("Bookmarks"));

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

  auto* hlPage = new QWidget(tabs_);
  auto* hl = new QVBoxLayout(hlPage);
  hl->setContentsMargins(4, 4, 4, 4);
  highlightFilter_ = new QLineEdit(hlPage);
  highlightFilter_->setObjectName(QStringLiteral("highlightFilter"));
  highlightFilter_->setPlaceholderText(tr("Filter highlights and notes"));
  highlightFilter_->setClearButtonEnabled(true);
  hl->addWidget(highlightFilter_);
  highlights_ = makeRichList(hlPage);
  highlights_->setObjectName(QStringLiteral("highlightList"));
  hl->addWidget(highlights_, 1);
  auto* hlRow = new QHBoxLayout;
  auto* hlExport = new QPushButton(tr("Export…"), hlPage);
  hlExport->setToolTip(tr("Save this book's highlights, notes and bookmarks as Markdown or HTML"));
  auto* hlAll = new QPushButton(tr("All Books…"), hlPage);
  hlAll->setToolTip(tr("Bookmarks, highlights and notes of every book"));
  hlRow->addWidget(hlExport);
  hlRow->addWidget(hlAll);
  hl->addLayout(hlRow);
  tabs_->addTab(hlPage, tr("Highlights"));
  connect(hlExport, &QPushButton::clicked, this, &ReaderWidget::exportAnnotations);
  connect(hlAll, &QPushButton::clicked, this, &ReaderWidget::allAnnotationsRequested);
  connect(bmAll, &QPushButton::clicked, this, &ReaderWidget::allAnnotationsRequested);
  connect(bookmarkFilter_, &QLineEdit::textChanged, this, [this](const QString& t) { filterList(bookmarks_, t); });
  connect(highlightFilter_, &QLineEdit::textChanged, this, [this](const QString& t) { filterList(highlights_, t); });
  connect(view_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& p) { requestContextMenu(p, view_->mapToGlobal(p)); });

  tabs_->setVisible(false);

  connect(toc_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
    const QString href = it->data(0, kHrefRole).toString();
    if (!href.isEmpty()) {
      goToHref(href);
    }
  });
  for (QAbstractItemView* view : std::initializer_list<QAbstractItemView*>{toc_, bookmarks_, highlights_, results_}) {
    returnActivates(view);
  }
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
  connect(bookmarks_, &QWidget::customContextMenuRequested, this, &ReaderWidget::bookmarkMenu);
  auto* delAction = new QAction(tr("Delete bookmark"), bookmarks_);
  delAction->setShortcut(QKeySequence::Delete);
  delAction->setShortcutContext(Qt::WidgetShortcut);
  connect(delAction, &QAction::triggered, this, [this] {
    if (auto* it = bookmarks_->currentItem()) {
      library_->removeBookmark(it->data(kIdRole).toLongLong());
      refreshBookmarks();
      emit annotationsChanged();
    }
  });
  bookmarks_->addAction(delAction);
  connect(highlights_, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
    jumpTo(it->data(kHrefRole).toString(), it->data(kOffsetRole).toLongLong());
  });
  connect(highlights_, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
    jumpTo(it->data(kHrefRole).toString(), it->data(kOffsetRole).toLongLong());
  });
  connect(highlights_, &QWidget::customContextMenuRequested, this, &ReaderWidget::highlightMenuAt);
  auto* delHl = new QAction(tr("Delete highlight"), highlights_);
  delHl->setShortcut(QKeySequence::Delete);
  delHl->setShortcutContext(Qt::WidgetShortcut);
  connect(delHl, &QAction::triggered, this, [this] {
    if (auto* it = highlights_->currentItem()) {
      removeAnnotation(it->data(kIdRole).toLongLong());
    }
  });
  highlights_->addAction(delHl);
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

  bookmarkAction_ = new QAction(tr("Add bookmark"), this);  // reads "Remove bookmark" where one is set
  bookmarkAction_->setProperty("shortcutLabel", tr("Add or remove bookmark"));
  bookmarkAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
  connect(bookmarkAction_, &QAction::triggered, this, &ReaderWidget::toggleBookmark);

  highlightAction_ = new QAction(tr("Highlight selection"), this);
  highlightAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
  highlightAction_->setStatusTip(tr("Highlight the selected text in the colour last used"));
  connect(highlightAction_, &QAction::triggered, this, [this] { highlightSelection(); });
  addNoteAction_ = new QAction(tr("Add note to selection…"), this);
  addNoteAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
  connect(addNoteAction_, &QAction::triggered, this, &ReaderWidget::addNoteToSelection);
  highlightMenu_ = new QMenu(tr("Highlight as"), this);
  highlightMenu_->setObjectName(QStringLiteral("highlightMenu"));
  for (const QString& color : annotationColors()) {
    QAction* a = highlightMenu_->addAction(swatchIcon(color), colorTitle(color));
    a->setObjectName(QStringLiteral("highlight.") + color);
    connect(a, &QAction::triggered, this, [this, color] { highlightSelection(color); });
  }
  exportAction_ = new QAction(tr("Export annotations…"), this);
  exportAction_->setStatusTip(tr("Save this book's highlights, notes and bookmarks as Markdown or HTML"));
  connect(exportAction_, &QAction::triggered, this, &ReaderWidget::exportAnnotations);
  bookmarksPanelAction_ = new QAction(tr("Bookmarks"), this);
  bookmarksPanelAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_B));
  connect(bookmarksPanelAction_, &QAction::triggered, this, [this] { showPanel(1); });
  highlightsPanelAction_ = new QAction(tr("Highlights and notes"), this);
  highlightsPanelAction_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H));
  connect(highlightsPanelAction_, &QAction::triggered, this, [this] { showPanel(3); });
  allAnnotationsAction_ = new QAction(tr("Bookmarks and notes, all books…"), this);
  connect(allAnnotationsAction_, &QAction::triggered, this, &ReaderWidget::allAnnotationsRequested);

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
                               highlightAction_, addNoteAction_, exportAction_, bookmarksPanelAction_,
                               highlightsPanelAction_, appearanceAction_, biggerAction_, smallerAction_, resetSizeAction_};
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
  endTurnAnimation();
  {
    ReaderSettings same = s;  // only the page-turn choices changed: the page itself needs nothing
    same.turnStyle = settings_.turnStyle;
    same.turnSpeed = settings_.turnSpeed;
    same.reduceMotion = settings_.reduceMotion;
    if (same == settings_) {
      settings_ = s;
      return;
    }
  }
  settings_ = s;
  theme_ = readerThemeById(s.themeId);
  overlay_->setThemeId(theme_.id);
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
  refreshHighlightList();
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
  stopReading();
  endTurnAnimation();
  chapterTurn_ = ChapterTurn();
  queuedTurns_.clear();
  queuePump_.stop();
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
  highlights_->clear();
  orphans_.clear();
  ++highlightGeneration_;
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
  ++navSerial_;
  if (!speechNavigating_) {
    stopReading();  // the reader went somewhere else
  }
  if (!keepOverlayOnNavigate_) {
    endTurnAnimation();
    chapterTurn_ = ChapterTurn();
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
    stopReading();
    spineIndex_ = idx;
    pending_ = Pending{};
    restoring_ = true;
    lastOffset_ = 0;
    lastFrac_ = 0.0;
  }
  highlightTocFor(zipPath, url.fragment());
  if (!url.fragment().isEmpty()) {
    // A same-document link (#id): Chromium's own jump ignores our pagination; land on the target (0.4.1).
    scrollToFragment(url.fragment());
  }
}

// 0.4.1: show the element a #fragment names (for a figure: the figure itself, not only its caption), and once more
// after late layout (images, fonts, MathJax). The page script keeps re-resolving it on re-pagination until the reader
// turns, scrolls or clicks.
void ReaderWidget::scrollToFragment(const QString& fragment) {
  if (fragment.isEmpty()) {
    return;
  }
  const QString js = QStringLiteral("window.__zr && window.__zr.scrollToFragment(%1);")
                         .arg(QString::fromUtf8(QJsonDocument(QJsonArray{fragment}).toJson(QJsonDocument::Compact)).mid(1).chopped(1));
  page_->runJavaScript(js, QWebEngineScript::ApplicationWorld);
  const QPointer<ReaderWidget> self(this);
  const quint64 serial = navSerial_;
  for (int ms : {350, 1100}) {
    QTimer::singleShot(ms, this, [self, serial, js] {
      ReaderWidget* w = self.data();
      if (w && w->navSerial_ == serial && w->page_) {
        // The script itself drops the target once the reader has moved, so this never yanks the page back.
        w->page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.fragmentPending && window.__zr.fragmentPending() && ") +
                                    js,
                                QWebEngineScript::ApplicationWorld);
      }
    });
  }
}

void ReaderWidget::onLoadFinished(bool ok) {
  if (!book_) {
    setLoading(false);
    return;
  }
  if (!ok) {
    setLoading(false);
    restoring_ = false;
    endTurnAnimation();
    chapterTurn_ = ChapterTurn();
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
        w->refreshHighlights();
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
        } else if (const QString frag = w->page_->url().fragment(); !frag.isEmpty()) {
          w->scrollToFragment(frag);
        }
        w->pending_ = Pending{};
        w->setLoading(false);
        emit w->chapterLoaded(w->spineIndex_);
        w->onChapterLoadedForTurn();
        if (w->speechAdvancing_) {
          w->startReading(true);
        }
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
    updateBookmarkAction();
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

bool ReaderWidget::reducedMotion() const {
  return settings_.reduceMotion || qEnvironmentVariableIntValue("ZREADER_REDUCE_MOTION") != 0;
}

TurnPlan ReaderWidget::turnPlan() const {
  return planTurn(turnStyleFromId(settings_.turnStyle), turnSpeedFromId(settings_.turnSpeed), reducedMotion(),
                  pageTurnTokens(theme_.id));
}

int ReaderWidget::edgeZoneWidth() const {
  return view_ ? std::clamp(int(view_->width() * 0.12), 24, 160) : 0;
}

void ReaderWidget::placeOverlay() {
  overlay_->setThemeId(theme_.id);
  overlay_->setGeometry(QRect(view_->mapTo(this, QPoint(0, 0)), view_->size()));
}

void ReaderWidget::endTurnAnimation() {
  ++turnToken_;
  chapterTurn_.animate = false;  // a chapter that is still loading just arrives, unanimated
  if (overlay_) {
    overlay_->abort();
  }
  edge_.dragging = false;
}

void ReaderWidget::runTurnScript(int direction, std::function<void(const QJsonObject&)> done) {
  turnInFlight_ = true;
  const QPointer<ReaderWidget> self(this);
  const quint64 gen = loadGeneration_;
  const quint64 nav = navSerial_;
  page_->runJavaScript(QStringLiteral("JSON.stringify(window.__zr ? window.__zr.turn(%1) : {})").arg(direction),
                       QWebEngineScript::ApplicationWorld, [self, gen, nav, done = std::move(done)](const QVariant& v) {
                         ReaderWidget* w = self.data();
                         if (!w) {
                           return;
                         }
                         w->turnInFlight_ = false;
                         if (gen != w->loadGeneration_ || nav != w->navSerial_ || !w->book_) {
                           done(QJsonObject());
                           return;
                         }
                         done(QJsonDocument::fromJson(v.toString().toUtf8()).object());
                       });
}

bool ReaderWidget::applyTurnResult(const QJsonObject& o, int direction) {
  if (o.value(QStringLiteral("moved")).toBool()) {
    QVariantMap st = o.toVariantMap();
    st.insert(QStringLiteral("frac"), o.value(QStringLiteral("pages")).toInt() > 1
                                          ? double(o.value(QStringLiteral("page")).toInt()) /
                                                (o.value(QStringLiteral("pages")).toInt() - 1)
                                          : 0.0);
    st.insert(QStringLiteral("atBottom"), o.value(QStringLiteral("page")).toInt() >= o.value(QStringLiteral("pages")).toInt() - 1);
    handleState(st);
    return true;
  }
  if (o.value(QStringLiteral("paged")).toBool()) {
    // At the edge of the chapter: carry on into the neighbouring one.
    if (direction > 0) {
      nextChapter();
    } else {
      const int n = nextLinear(spineIndex_, -1);
      if (n >= 0) {
        navigateToSpine(n, 0, QString(), QString(), true);
      } else {
        emit statusMessage(tr("This is the start of the book."));
      }
    }
  }
  return false;
}

void ReaderWidget::turnPage(int direction) {
  if (!book_ || loading_ || edge_.dragging) {
    return;
  }
  if (chapterTurn_.pending) {
    // The next chapter is still loading: finish the picture now and keep the key press for when it is there.
    endTurnAnimation();
    if (queuedTurns_.size() < 4) {
      queuedTurns_.append(direction);
      queuePump_.start();
    }
    return;
  }
  if (overlay_->isActive()) {
    endTurnAnimation();  // a quick second turn finishes the first at once
  }
  if (turnInFlight_) {
    return;
  }
  if (!settings_.paged) {
    page_->runJavaScript(QStringLiteral("window.scrollBy(0, %1 * window.innerHeight * 0.9);").arg(direction),
                         QWebEngineScript::ApplicationWorld);
    return;
  }
  // Turning inside a chapter is animated: a picture of the page now, the turn, a picture of the page after.
  const TurnPlan plan = turnPlan();
  QPixmap before;
  if (plan.style != TurnStyle::None && view_->isVisible() && view_->width() >= 100 && view_->height() >= 100) {
    before = view_->grab();
  }
  const bool animate = !before.isNull();
  const quint64 token = ++turnToken_;
  if (animate) {
    placeOverlay();
    overlay_->begin(before, direction, plan, settings_.columns == 2, false);
  }
  const QPointer<ReaderWidget> self(this);
  runTurnScript(direction, [self, direction, animate, token, before](const QJsonObject& o) {
    ReaderWidget* w = self.data();
    if (!w) {
      return;
    }
    const bool current = token == w->turnToken_;
    if (animate && current && !o.isEmpty() && !o.value(QStringLiteral("moved")).toBool() &&
        o.value(QStringLiteral("paged")).toBool()) {
      // The edge of the chapter: if there is a neighbour, keep the picture up and turn into it.
      const int n = w->nextLinear(w->spineIndex_, direction);
      if (n >= 0) {
        w->startChapterTurn(direction, n, before.toImage());
        return;
      }
    }
    const bool moved = o.isEmpty() ? false : w->applyTurnResult(o, direction);
    if (animate && current) {
      if (moved) {
        w->captureTurnTarget(token, before.toImage(), 0);
      } else {
        w->overlay_->abort();
      }
    }
  });
}

void ReaderWidget::captureTurnTarget(quint64 token, const QImage& before, int attempt) {
  QTimer::singleShot(attempt == 0 ? 70 : 40, this, [this, token, before, attempt] {
    if (token != turnToken_ || !overlay_ || overlay_->state() != PageTurnOverlay::State::Waiting) {
      return;
    }
    const QPixmap now = view_->grab();
    if (now.toImage() == before && attempt < 8) {
      captureTurnTarget(token, before, attempt + 1);  // the page has not been repainted yet
      return;
    }
    overlay_->setTarget(now);
  });
}

// Starts a turn that follows the pointer. False when it cannot (nothing to animate, or a turn is running).
bool ReaderWidget::beginDragTurn(int direction) {
  if (turnInFlight_) {
    return false;
  }
  const TurnPlan plan = turnPlan();
  if (plan.style == TurnStyle::None || plan.reduced || !view_->isVisible() || view_->width() < 100) {
    return false;
  }
  const QPixmap before = view_->grab();
  if (before.isNull()) {
    return false;
  }
  const quint64 token = ++turnToken_;
  placeOverlay();
  overlay_->begin(before, direction, plan, settings_.columns == 2, true);
  const QPointer<ReaderWidget> self(this);
  runTurnScript(direction, [self, direction, token, before](const QJsonObject& o) {
    ReaderWidget* w = self.data();
    if (!w) {
      return;
    }
    const bool current = token == w->turnToken_;
    if (current && !o.isEmpty() && !o.value(QStringLiteral("moved")).toBool() && o.value(QStringLiteral("paged")).toBool()) {
      const int n = w->nextLinear(w->spineIndex_, direction);
      if (n >= 0) {
        // Dragged at the edge of the chapter: there is nothing to follow, so it becomes an animated turn.
        w->overlay_->begin(before, direction, w->turnPlan(), w->settings_.columns == 2, false);
        w->edge_.dragging = false;
        w->edge_.canDrag = true;
        w->startChapterTurn(direction, n, before.toImage());
        return;
      }
    }
    const bool moved = o.isEmpty() ? false : w->applyTurnResult(o, direction);
    if (!current) {
      return;
    }
    if (moved) {
      w->captureTurnTarget(token, before.toImage(), 0);
    } else {
      w->overlay_->abort();  // the edge of the chapter: nothing to follow
      w->edge_.dragging = false;
      w->edge_.canDrag = true;  // the chapter change was already made; the release must not turn again
    }
  });
  return true;
}

int ReaderWidget::chapterTurnTimeoutMs() const {
  const int env = qEnvironmentVariableIntValue("ZREADER_CHAPTER_TURN_TIMEOUT_MS");
  return env > 0 ? env : 2500;
}

void ReaderWidget::startChapterTurn(int direction, int spine, const QImage& before) {
  const quint64 token = turnToken_;
  chapterTurn_ = ChapterTurn();
  chapterTurn_.pending = true;
  chapterTurn_.animate = true;
  chapterTurn_.direction = direction;
  chapterTurn_.spine = spine;
  chapterTurn_.token = token;
  chapterTurn_.before = before;
  keepOverlayOnNavigate_ = true;
  if (direction > 0) {
    nextChapter();
  } else {
    navigateToSpine(spine, 0, QString(), QString(), true);  // arrive on the last page
  }
  keepOverlayOnNavigate_ = false;
  // A slow load must never leave the picture up: after the timeout the chapter simply arrives, as it always did.
  QTimer::singleShot(chapterTurnTimeoutMs(), this, [this, token] {
    if (token == turnToken_ && overlay_ && overlay_->state() == PageTurnOverlay::State::Waiting) {
      endTurnAnimation();
    }
  });
}

void ReaderWidget::onChapterLoadedForTurn() {
  if (!chapterTurn_.pending) {
    return;
  }
  if (spineIndex_ != chapterTurn_.spine) {  // some other navigation (a link) got there first
    chapterTurn_ = ChapterTurn();
    endTurnAnimation();
    return;
  }
  const ChapterTurn t = chapterTurn_;
  chapterTurn_.pending = false;
  if (t.animate && t.token == turnToken_ && overlay_->state() == PageTurnOverlay::State::Waiting) {
    settleChapterTurn(t.token, t.direction, t.before, QDateTime::currentMSecsSinceEpoch() + 1500);
  }
}

// Waits until the new chapter shows the page to turn to (its last page when going back; MathJax finished), then
// takes the picture of it and lets the animation start.
void ReaderWidget::settleChapterTurn(quint64 token, int direction, const QImage& before, qint64 deadlineMs) {
  const QPointer<ReaderWidget> self(this);
  page_->runJavaScript(
      QStringLiteral("JSON.stringify({s: window.__zr ? window.__zr.state() : {}, m: window.__zr ? window.__zr.mathState() : ''})"),
      QWebEngineScript::ApplicationWorld, [self, token, direction, before, deadlineMs](const QVariant& v) {
        ReaderWidget* w = self.data();
        if (!w || token != w->turnToken_ || w->overlay_->state() != PageTurnOverlay::State::Waiting) {
          return;
        }
        const QJsonObject o = QJsonDocument::fromJson(v.toString().toUtf8()).object();
        const bool atEnd = o.value(QStringLiteral("s")).toObject().value(QStringLiteral("atBottom")).toBool();
        const bool mathBusy = o.value(QStringLiteral("m")).toString() == QLatin1String("loading");
        const bool ready = (direction >= 0 || atEnd) && !mathBusy;
        if (!ready && QDateTime::currentMSecsSinceEpoch() < deadlineMs) {
          QTimer::singleShot(60, w, [self, token, direction, before, deadlineMs] {
            if (ReaderWidget* ww = self.data()) {
              ww->settleChapterTurn(token, direction, before, deadlineMs);
            }
          });
          return;
        }
        w->captureTurnTarget(token, before, 0);
      });
}

void ReaderWidget::pumpQueuedTurns() {
  if (queuedTurns_.isEmpty() || !book_) {
    queuedTurns_.clear();
    queuePump_.stop();
    return;
  }
  if (chapterTurn_.pending || restoring_ || turnInFlight_ || loading_) {
    return;
  }
  turnPage(queuedTurns_.takeFirst());  // a turn in progress is finished at once, as for any quick second turn
}

void ReaderWidget::onTurnSettled(bool committed) {
  edge_.dragging = false;
  if (committed || !book_) {
    return;
  }
  // The drag was let go too early: it snapped back. Put the page back underneath, then drop the picture.
  const int back = -overlay_->direction();
  const quint64 token = turnToken_;
  const QPointer<ReaderWidget> self(this);
  runTurnScript(back, [self, back, token](const QJsonObject& o) {
    ReaderWidget* w = self.data();
    if (!w) {
      return;
    }
    if (!o.isEmpty()) {
      w->applyTurnResult(o, back);
    }
    QTimer::singleShot(90, w, [self, token] {
      ReaderWidget* ww = self.data();
      if (ww && token == ww->turnToken_) {
        ww->overlay_->dismiss();
      }
    });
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
    case QEvent::Resize:
      if (watched == view_ && overlay_ && overlay_->isActive()) {
        endTurnAnimation();
      }
      break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease:
      if (handleEdgeMouse(watched, static_cast<QMouseEvent*>(event))) {
        return true;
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

// Paged reading: a click in the outer margin turns the page (right margin forward, left margin back), a drag from
// there makes the page follow the pointer, and the mouse's back/forward buttons turn too.
bool ReaderWidget::handleEdgeMouse(QObject* watched, QMouseEvent* me) {
  if (!settings_.paged || !book_ || loading_ || !view_ || !watched->isWidgetType()) {
    return false;
  }
  auto* w = static_cast<QWidget*>(watched);
  if (watched != view_ && !view_->isAncestorOf(w)) {
    return false;
  }
  const QPoint p = w->mapTo(view_, me->position().toPoint());
  switch (me->type()) {
    case QEvent::MouseButtonPress: {
      if (me->button() == Qt::BackButton || me->button() == Qt::ForwardButton) {
        return true;  // handled on release
      }
      if (me->button() != Qt::LeftButton || (me->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier))) {
        return false;
      }
      const int zone = edgeZoneWidth();
      int side = 0;
      if (p.x() < zone) {
        side = -1;
      } else if (p.x() >= view_->width() - zone) {
        side = +1;
      } else {
        return false;
      }
      edge_ = EdgePress();
      edge_.pressed = true;
      edge_.side = side;
      edge_.start = p;
      return true;
    }
    case QEvent::MouseMove: {
      if (!edge_.pressed) {
        return false;
      }
      if (!(me->buttons() & Qt::LeftButton)) {
        if (edge_.dragging) {
          overlay_->release();  // the release was missed: settle the turn, or its picture would stay over the page
        }
        edge_ = EdgePress();
        return false;
      }
      const int dx = p.x() - edge_.start.x();
      if (!edge_.moved && std::abs(dx) < 8) {
        return true;
      }
      edge_.moved = true;
      if (dx * edge_.side > 0) {
        return true;  // dragged toward the window edge: not a turn
      }
      if (!edge_.dragging && !edge_.canDrag) {
        edge_.canDrag = beginDragTurn(edge_.side);
        edge_.dragging = edge_.canDrag;
      }
      if (edge_.dragging) {
        const double pageW = settings_.columns == 2 ? view_->width() / 2.0 : double(view_->width());
        overlay_->setDragProgress(std::abs(dx) / (pageW * 1.1));
      }
      return true;
    }
    case QEvent::MouseButtonRelease: {
      if (me->button() == Qt::BackButton || me->button() == Qt::ForwardButton) {
        turnPage(me->button() == Qt::ForwardButton ? +1 : -1);
        return true;
      }
      if (!edge_.pressed || me->button() != Qt::LeftButton) {
        return false;
      }
      const EdgePress e = edge_;
      edge_.pressed = false;
      if (e.dragging) {
        overlay_->release();
        edge_.dragging = false;
        return true;
      }
      const int dx = p.x() - e.start.x();
      const bool wrongWay = e.moved && dx * e.side > 0;
      if (!wrongWay && !e.canDrag) {
        turnPage(e.side);  // a click, or a drag that could not follow (no animation, reduced motion)
      }
      return true;
    }
    default:
      return false;
  }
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
  int tocIndex = 0;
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
    item->setData(0, kTocIndexRole, tocIndex++);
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

void ReaderWidget::highlightTocFor(const QString& zipPath, const QString& fragment) {
  // 0.4.1: the deepest entry that matches the document AND its fragment, keeping the entry the user clicked while it
  // still matches. Before, the first entry whose path matched won, so clicking "10.5" (ch10.xhtml#s10-5) moved the
  // highlight back to "Chapter 10" (ch10.xhtml) as soon as the page loaded.
  if (!book_) {
    return;
  }
  QTreeWidgetItem* current = toc_->currentItem();
  const QVariant currentIndex = current ? current->data(0, kTocIndexRole) : QVariant();
  const int preferred = currentIndex.isValid() ? currentIndex.toInt() : -1;
  const int best = bestEpubTocIndex(book_->toc(), zipPath, fragment, preferred);
  QTreeWidgetItem* target = nullptr;
  for (QTreeWidgetItemIterator it(toc_); *it; ++it) {
    const QVariant idx = (*it)->data(0, kTocIndexRole);
    if (best >= 0 ? (idx.isValid() && idx.toInt() == best)
                  : (!idx.isValid() && pathOfHref((*it)->data(0, kHrefRole).toString()) == zipPath)) {
      target = *it;  // best < 0: the spine list shown when the book has no TOC
      break;
    }
  }
  if (target && target != current) {
    QSignalBlocker block(toc_);
    toc_->setCurrentItem(target);
  }
  if (target) {
    toc_->scrollToItem(target);
  }
}

void ReaderWidget::refreshBookmarks() {
  bookmarks_->clear();
  if (bookId_ <= 0) {
    updateBookmarkAction();
    return;
  }
  for (const Bookmark& b : library_->bookmarks(bookId_)) {
    auto* item = new QListWidgetItem(bookmarks_);
    const int idx = book_ ? book_->spineIndexForHref(pathOfHref(b.spineHref)) : -1;
    const QString chapter = idx >= 0 ? chapterTitle(idx) : QString();
    const QString title = b.label.isEmpty() ? chapter : b.label;
    QString html = QStringLiteral("<b>%1</b> · <span style=\"color:%2\">%3</span>")
                       .arg(title.toHtmlEscaped(), cssColor(theme_.muted), shortDate(b.createdAt));
    if (!b.snippet.isEmpty()) {
      html += QStringLiteral("<br>“%1”").arg(clipText(b.snippet, 140).toHtmlEscaped());
    }
    if (!b.note.isEmpty()) {
      html += QStringLiteral("<br><b>Note:</b> %1").arg(clipText(b.note, 240).toHtmlEscaped());
    }
    item->setText(html);
    item->setData(kHrefRole, b.spineHref);
    item->setData(kOffsetRole, b.charOffset);
    item->setData(kIdRole, b.id);
    item->setData(kPlainRole, (title + QLatin1Char(' ') + chapter + QLatin1Char(' ') + b.snippet + QLatin1Char(' ') + b.note).toLower());
  }
  filterList(bookmarks_, bookmarkFilter_->text());
  updateBookmarkAction();
}

void ReaderWidget::refreshHighlightList() {
  highlights_->clear();
  if (bookId_ <= 0) {
    return;
  }
  for (const Annotation& a : library_->annotations(bookId_)) {
    auto* item = new QListWidgetItem(highlights_);
    const QString chapter = chapterTitle(a.spineIndex);
    QString html = QStringLiteral("<span style=\"color:%1\">■</span> <b>%2</b> · <span style=\"color:%3\">%4</span>"
                                  "<br><i>“%5”</i>")
                       .arg(cssColor(ReaderTheme::swatch(a.color)), chapter.toHtmlEscaped(), cssColor(theme_.muted),
                            shortDate(a.createdAt), clipText(a.quote, 200).toHtmlEscaped());
    if (!a.note.isEmpty()) {
      html += QStringLiteral("<br><b>Note:</b> %1").arg(clipText(a.note, 300).toHtmlEscaped());
    }
    if (orphans_.contains(a.id)) {
      html += QStringLiteral("<br><span style=\"color:%1\">(this passage is no longer in the text)</span>")
                  .arg(cssColor(theme_.muted));
    }
    item->setText(html);
    item->setData(kHrefRole, a.spineHref);
    item->setData(kOffsetRole, a.start);
    item->setData(kIdRole, a.id);
    item->setData(kPlainRole, (chapter + QLatin1Char(' ') + a.quote + QLatin1Char(' ') + a.note).toLower());
  }
  filterList(highlights_, highlightFilter_->text());
}

bool ReaderWidget::hasBookmarkHere() const {
  if (!book_ || bookId_ <= 0 || spineIndex_ < 0 || spineIndex_ >= book_->spine().size()) {
    return false;
  }
  return library_->bookmarkNear(bookId_, book_->spine().at(spineIndex_).href, lastOffset_, 400).has_value();
}

void ReaderWidget::updateBookmarkAction() {
  bookmarkAction_->setText(hasBookmarkHere() ? tr("Remove bookmark") : tr("Add bookmark"));
}

void ReaderWidget::toggleBookmark() {
  if (!book_ || bookId_ <= 0) {
    return;
  }
  if (const auto near = library_->bookmarkNear(bookId_, currentSpineHref(), lastOffset_, 400)) {
    if (library_->removeBookmark(near->id)) {
      refreshBookmarks();
      emit annotationsChanged();
      emit statusMessage(tr("Bookmark removed."));
    }
    return;
  }
  addBookmark();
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
                           emit w->annotationsChanged();
                           emit w->statusMessage(tr("Bookmark added."));
                         }
                       });
}

void ReaderWidget::editBookmark(qint64 id, bool rename) {
  Bookmark cur;
  bool found = false;
  for (const Bookmark& b : library_->bookmarks(bookId_)) {
    if (b.id == id) {
      cur = b;
      found = true;
    }
  }
  if (!found || !dialogsOn()) {
    return;
  }
  QString label = cur.label, note = cur.note;
  if (rename) {
    bool ok = false;
    label = QInputDialog::getText(this, tr("Rename bookmark"), tr("Name"), QLineEdit::Normal, cur.label, &ok).trimmed();
    if (!ok) {
      return;
    }
  } else {
    NoteDialog dlg(tr("Bookmark note"), cur.snippet, cur.note, QString(), this);
    if (dlg.exec() != QDialog::Accepted) {
      return;
    }
    note = dlg.note();
  }
  if (library_->updateBookmark(id, label, note)) {
    refreshBookmarks();
    emit annotationsChanged();
  }
}

void ReaderWidget::bookmarkMenu(const QPoint& pos) {
  QListWidgetItem* it = bookmarks_->itemAt(pos);
  if (!it) {
    return;
  }
  const qint64 id = it->data(kIdRole).toLongLong();
  const QString href = it->data(kHrefRole).toString();
  const qint64 offset = it->data(kOffsetRole).toLongLong();
  QMenu menu(this);
  menu.addAction(tr("Go to bookmark"), this, [this, href, offset] { jumpTo(href, offset); });
  menu.addAction(tr("Rename…"), this, [this, id] { editBookmark(id, true); });
  menu.addAction(tr("Edit note…"), this, [this, id] { editBookmark(id, false); });
  menu.addSeparator();
  menu.addAction(tr("Delete bookmark"), this, [this, id] {
    library_->removeBookmark(id);
    refreshBookmarks();
    emit annotationsChanged();
  });
  menu.exec(bookmarks_->viewport()->mapToGlobal(pos));
}

void ReaderWidget::highlightMenuAt(const QPoint& pos) {
  QListWidgetItem* it = highlights_->itemAt(pos);
  if (!it) {
    return;
  }
  const qint64 id = it->data(kIdRole).toLongLong();
  const QString href = it->data(kHrefRole).toString();
  const qint64 offset = it->data(kOffsetRole).toLongLong();
  QMenu menu(this);
  menu.addAction(tr("Go to highlight"), this, [this, href, offset] { jumpTo(href, offset); });
  menu.addAction(tr("Edit note…"), this, [this, id] { editAnnotationNote(id); });
  QMenu* colors = menu.addMenu(tr("Colour"));
  for (const QString& c : annotationColors()) {
    colors->addAction(swatchIcon(c), colorTitle(c), this, [this, id, c] { setAnnotationColor(id, c); });
  }
  menu.addSeparator();
  menu.addAction(tr("Delete highlight"), this, [this, id] { removeAnnotation(id); });
  menu.exec(highlights_->viewport()->mapToGlobal(pos));
}

// ---- highlights and notes ----

void ReaderWidget::selectionInfo(std::function<void(const QVariantMap&)> callback) {
  const QPointer<ReaderWidget> self(this);
  page_->runJavaScript(QStringLiteral("window.__zr ? JSON.stringify(window.__zr.selectionInfo()) : ''"),
                       QWebEngineScript::ApplicationWorld, [self, cb = std::move(callback)](const QVariant& v) {
                         if (!self) {
                           return;
                         }
                         QVariantMap m = QJsonDocument::fromJson(v.toString().toUtf8()).object().toVariantMap();
                         if (m.isEmpty()) {
                           m.insert(QStringLiteral("ok"), false);
                           m.insert(QStringLiteral("reason"), QStringLiteral("empty"));
                         }
                         cb(m);
                       });
}

qint64 ReaderWidget::createAnnotation(const QVariantMap& sel, const QString& colorIn, const QString& note) {
  if (!book_ || bookId_ <= 0 || !sel.value(QStringLiteral("ok")).toBool()) {
    return 0;
  }
  const QString color = annotationColors().contains(colorIn) ? colorIn : lastColor_;
  Annotation a;
  a.bookId = bookId_;
  a.spineHref = currentSpineHref();
  a.spineIndex = spineIndex_;
  a.start = sel.value(QStringLiteral("start")).toLongLong();
  a.end = sel.value(QStringLiteral("end")).toLongLong();
  a.quote = sel.value(QStringLiteral("quote")).toString();
  a.prefix = sel.value(QStringLiteral("prefix")).toString();
  a.suffix = sel.value(QStringLiteral("suffix")).toString();
  a.color = color;
  a.note = note;
  if (a.end <= a.start || a.quote.isEmpty()) {
    return 0;
  }
  lastColor_ = color;
  // The same passage again: change the colour (and note) rather than stacking a duplicate.
  for (const Annotation& ex : library_->annotations(bookId_, a.spineHref)) {
    if (ex.start == a.start && ex.end == a.end) {
      library_->updateAnnotation(ex.id, color, note.isEmpty() ? ex.note : note);
      refreshHighlights();
      emit annotationsChanged();
      return ex.id;
    }
  }
  const qint64 id = library_->addAnnotation(a);
  if (id > 0) {
    refreshHighlights();
    emit annotationsChanged();
  }
  return id;
}

void ReaderWidget::highlightSelection(const QString& color, const QString& note, std::function<void(qint64)> done) {
  const QPointer<ReaderWidget> self(this);
  selectionInfo([self, color, note, done = std::move(done)](const QVariantMap& sel) {
    ReaderWidget* w = self.data();
    qint64 id = 0;
    if (!w) {
      return;
    }
    if (sel.value(QStringLiteral("ok")).toBool()) {
      id = w->createAnnotation(sel, color, note);
      if (id > 0) {
        w->page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.clearSelection();"),
                                QWebEngineScript::ApplicationWorld);
        emit w->statusMessage(sel.value(QStringLiteral("touchesMath")).toBool()
                                  ? tr("Highlighted. Equations inside the selection are not tinted.")
                                  : tr("Highlighted."));
      }
    } else if (sel.value(QStringLiteral("reason")).toString() == QLatin1String("math")) {
      emit w->statusMessage(tr("That selection is inside an equation. Select the text around it to highlight."));
    } else {
      emit w->statusMessage(tr("Select some text first."));
    }
    if (done) {
      done(id);
    }
  });
}

void ReaderWidget::addNoteToSelection() {
  const QPointer<ReaderWidget> self(this);
  selectionInfo([self](const QVariantMap& sel) {
    ReaderWidget* w = self.data();
    if (!w) {
      return;
    }
    if (!sel.value(QStringLiteral("ok")).toBool()) {
      emit w->statusMessage(sel.value(QStringLiteral("reason")).toString() == QLatin1String("math")
                                ? tr("That selection is inside an equation. Select the text around it to add a note.")
                                : tr("Select some text first."));
      return;
    }
    if (!dialogsOn()) {
      return;
    }
    NoteDialog dlg(tr("Add note"), sel.value(QStringLiteral("quote")).toString(), QString(), w->lastColor_, w);
    if (dlg.exec() != QDialog::Accepted) {
      return;
    }
    if (w->createAnnotation(sel, dlg.color(), dlg.note()) > 0) {
      w->page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.clearSelection();"),
                              QWebEngineScript::ApplicationWorld);
      emit w->statusMessage(tr("Note added."));
    }
  });
}

void ReaderWidget::editAnnotationNote(qint64 id) {
  const auto a = library_->annotation(id);
  if (!a || !dialogsOn()) {
    return;
  }
  NoteDialog dlg(a->note.isEmpty() ? tr("Add note") : tr("Edit note"), a->quote, a->note, a->color, this);
  if (dlg.exec() != QDialog::Accepted) {
    return;
  }
  if (library_->updateAnnotation(id, dlg.color().isEmpty() ? a->color : dlg.color(), dlg.note())) {
    refreshHighlights();
    emit annotationsChanged();
  }
}

void ReaderWidget::setAnnotationColor(qint64 id, const QString& color) {
  const auto a = library_->annotation(id);
  if (!a || !annotationColors().contains(color)) {
    return;
  }
  if (library_->updateAnnotation(id, color, a->note)) {
    lastColor_ = color;
    refreshHighlights();
    emit annotationsChanged();
  }
}

void ReaderWidget::removeAnnotation(qint64 id) {
  if (library_->removeAnnotation(id)) {
    orphans_.remove(id);
    refreshHighlights();
    emit annotationsChanged();
    emit statusMessage(tr("Highlight removed."));
  }
}

// Reads this chapter's annotations, re-anchors them against the text the page really has (the stored offsets
// are tried first; a passage whose offsets no longer fit is found again by its quote and the corrected range
// saved) and has the page draw them.
void ReaderWidget::refreshHighlights() {
  refreshHighlightList();
  if (!book_ || bookId_ <= 0) {
    return;
  }
  const QString href = currentSpineHref();
  const quint64 gen = ++highlightGeneration_;
  const QList<Annotation> list = library_->annotations(bookId_, href);
  const QPointer<ReaderWidget> self(this);
  if (list.isEmpty()) {
    page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.applyHighlights([]);"),
                         QWebEngineScript::ApplicationWorld);
    emit highlightsApplied(0, 0);
    return;
  }
  page_->runJavaScript(
      QStringLiteral("window.__zr ? window.__zr.text() : ''"), QWebEngineScript::ApplicationWorld,
      [self, list, gen, href](const QVariant& v) {
        ReaderWidget* w = self.data();
        if (!w || gen != w->highlightGeneration_ || !w->book_) {
          return;
        }
        const QString text = v.toString();
        QJsonArray arr;
        QSet<qint64> orphans;
        for (const Annotation& a : list) {
          TextAnchor anchor{a.start, a.end, a.quote, a.prefix, a.suffix};
          const AnchorResult r = reanchor(text, anchor);
          if (r.fit == AnchorFit::Orphaned) {
            orphans.insert(a.id);
            continue;
          }
          if (r.fit == AnchorFit::Moved) {
            const TextAnchor fresh = makeAnchor(text, r.start, r.end);
            w->library_->moveAnnotation(a.id, r.start, r.end, fresh.quote, fresh.prefix, fresh.suffix);
          }
          QJsonObject o;
          o.insert(QStringLiteral("id"), double(a.id));
          o.insert(QStringLiteral("start"), double(r.start));
          o.insert(QStringLiteral("end"), double(r.end));
          o.insert(QStringLiteral("color"), a.color);
          o.insert(QStringLiteral("note"), a.note);
          arr.append(o);
        }
        // Orphans of other chapters stay flagged; this chapter's are recomputed.
        for (const Annotation& a : list) {
          w->orphans_.remove(a.id);
        }
        w->orphans_.unite(orphans);
        const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        const int total = int(list.size());
        w->page_->runJavaScript(
            QStringLiteral("JSON.stringify(window.__zr.applyHighlights(%1))").arg(json),
            QWebEngineScript::ApplicationWorld, [self, gen, total](const QVariant& r) {
              ReaderWidget* ww = self.data();
              if (!ww || gen != ww->highlightGeneration_) {
                return;
              }
              const QJsonObject o = QJsonDocument::fromJson(r.toString().toUtf8()).object();
              const int drawn = o.value(QStringLiteral("count")).toInt();
              emit ww->highlightsApplied(drawn, total - drawn);
            });
        w->refreshHighlightList();
      });
}

bool ReaderWidget::exportAnnotationsTo(const QString& path, QString* error) {
  if (bookId_ <= 0) {
    if (error) {
      *error = tr("No book is open.");
    }
    return false;
  }
  return exportBookAnnotationsToFile(*library_, bookId_, path, error);
}

void ReaderWidget::exportAnnotations() {
  if (bookId_ <= 0 || !dialogsOn()) {
    return;
  }
  QString base = title_;
  base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));
  QString selected;
  const QString path = QFileDialog::getSaveFileName(this, tr("Export annotations"),
                                                    base + QStringLiteral(" - annotations.md"),
                                                    tr("Markdown (*.md);;HTML (*.html)"), &selected);
  if (path.isEmpty()) {
    return;
  }
  QString err;
  if (exportAnnotationsTo(path, &err)) {
    emit statusMessage(tr("Annotations exported to %1.").arg(QDir::toNativeSeparators(path)));
  } else {
    QMessageBox::warning(this, tr("Export"), tr("Could not export: %1").arg(err));
  }
}

QMenu* ReaderWidget::contextMenuFor(const QVariantMap& info) {
  auto* menu = new QMenu(this);
  menu->setObjectName(QStringLiteral("readerContextMenu"));
  const QVariantMap sel = info.value(QStringLiteral("sel")).toMap();
  const bool hasSel = sel.value(QStringLiteral("ok")).toBool();
  const qint64 mark = info.value(QStringLiteral("mark")).toLongLong();
  if (hasSel) {
    QMenu* sub = menu->addMenu(tr("Highlight as"));
    sub->setObjectName(QStringLiteral("ctxHighlightMenu"));
    for (const QString& c : annotationColors()) {
      QAction* a = sub->addAction(swatchIcon(c), colorTitle(c));
      a->setObjectName(QStringLiteral("ctx.highlight.") + c);
      connect(a, &QAction::triggered, this, [this, sel, c] {
        if (createAnnotation(sel, c, QString()) > 0) {
          page_->runJavaScript(QStringLiteral("window.__zr && window.__zr.clearSelection();"),
                               QWebEngineScript::ApplicationWorld);
        }
      });
    }
    QAction* note = menu->addAction(tr("Add note to selection…"));
    note->setObjectName(QStringLiteral("ctx.addNote"));
    connect(note, &QAction::triggered, this, [this] { addNoteToSelection(); });
    QAction* copy = menu->addAction(tr("Copy"));
    copy->setObjectName(QStringLiteral("ctx.copy"));
    connect(copy, &QAction::triggered, this, [this] { page_->triggerAction(QWebEnginePage::Copy); });
  }
  if (mark > 0) {
    if (!menu->isEmpty()) {
      menu->addSeparator();
    }
    const auto a = library_->annotation(mark);
    QAction* edit = menu->addAction(a && !a->note.isEmpty() ? tr("Edit note…") : tr("Add note…"));
    edit->setObjectName(QStringLiteral("ctx.editNote"));
    connect(edit, &QAction::triggered, this, [this, mark] { editAnnotationNote(mark); });
    QMenu* sub = menu->addMenu(tr("Change colour"));
    sub->setObjectName(QStringLiteral("ctxColorMenu"));
    for (const QString& c : annotationColors()) {
      QAction* ca = sub->addAction(swatchIcon(c), colorTitle(c));
      ca->setObjectName(QStringLiteral("ctx.color.") + c);
      ca->setCheckable(true);
      ca->setChecked(a && a->color == c);
      connect(ca, &QAction::triggered, this, [this, mark, c] { setAnnotationColor(mark, c); });
    }
    QAction* rm = menu->addAction(tr("Remove highlight"));
    rm->setObjectName(QStringLiteral("ctx.removeHighlight"));
    connect(rm, &QAction::triggered, this, [this, mark] { removeAnnotation(mark); });
  }
  if (!menu->isEmpty()) {
    menu->addSeparator();
  }
  updateBookmarkAction();
  QAction* bm = menu->addAction(bookmarkAction_->text());
  bm->setObjectName(QStringLiteral("ctx.bookmark"));
  connect(bm, &QAction::triggered, this, &ReaderWidget::toggleBookmark);
  QAction* hp = menu->addAction(tr("Highlights and notes"));
  hp->setObjectName(QStringLiteral("ctx.highlightsPanel"));
  connect(hp, &QAction::triggered, this, [this] { showPanel(3); });
  QAction* sr = menu->addAction(tr("Search in book"));
  sr->setObjectName(QStringLiteral("ctx.search"));
  connect(sr, &QAction::triggered, this, [this] { searchAction_->trigger(); });
  return menu;
}

void ReaderWidget::requestContextMenu(const QPoint& viewPos, const QPoint& global, bool exec) {
  if (!book_) {
    return;
  }
  const double zoom = view_->zoomFactor() > 0 ? view_->zoomFactor() : 1.0;
  const QPointer<ReaderWidget> self(this);
  page_->runJavaScript(
      QStringLiteral("window.__zr ? JSON.stringify(window.__zr.contextInfo(%1, %2)) : ''")
          .arg(viewPos.x() / zoom, 0, 'f', 1)
          .arg(viewPos.y() / zoom, 0, 'f', 1),
      QWebEngineScript::ApplicationWorld, [self, global, exec](const QVariant& v) {
        ReaderWidget* w = self.data();
        if (!w) {
          return;
        }
        const QVariantMap info = QJsonDocument::fromJson(v.toString().toUtf8()).object().toVariantMap();
        QMenu* menu = w->contextMenuFor(info);
        if (exec && dialogsOn()) {
          menu->setAttribute(Qt::WA_DeleteOnClose);
          menu->popup(global);
        } else {
          menu->deleteLater();
        }
      });
}

void ReaderWidget::showPanel(int tab) {
  if (tab < 0) {
    tabs_->setVisible(false);
    contentsAction_->setChecked(false);
    return;
  }
  tabs_->setCurrentIndex(std::clamp(tab, 0, 3));
  tabs_->setVisible(true);
  contentsAction_->setChecked(tab == 0);
  const auto sizes = split_->sizes();
  if (sizes.size() == 2 && sizes.at(1) < 200) {
    split_->setSizes({std::max(300, width() - 380), 380});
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
