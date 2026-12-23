#include "LibraryWidget.hpp"

#include "CoverDelegate.hpp"
#include "MetadataDialog.hpp"
#include "ReturnActivates.hpp"
#include "ShelfView.hpp"

#include <QAction>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHeaderView>
#include <QItemSelection>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QTableView>
#include <QUrl>
#include <QVBoxLayout>
#include <memory>

namespace zreader {

namespace {

QList<qint64> idsFromMime(const QMimeData* mime) {
  QList<qint64> ids;
  if (!mime || !mime->hasFormat(QString::fromLatin1(BookListModel::kMimeType))) {
    return ids;
  }
  const QString text = QString::fromUtf8(mime->data(QString::fromLatin1(BookListModel::kMimeType)));
  for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
    bool ok = false;
    const qint64 id = part.toLongLong(&ok);
    if (ok) {
      ids.append(id);
    }
  }
  return ids;
}

}  // namespace

// ---- SidebarTree ----

SidebarTree::SidebarTree(QWidget* parent) : QTreeWidget(parent) {
  setHeaderHidden(true);
  setRootIsDecorated(false);
  setIndentation(14);
  setAcceptDrops(true);
  setDropIndicatorShown(true);
  setDragDropMode(QAbstractItemView::DropOnly);
  setContextMenuPolicy(Qt::CustomContextMenu);
  setUniformRowHeights(true);
  setMinimumWidth(150);
}

void SidebarTree::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasFormat(QString::fromLatin1(BookListModel::kMimeType))) {
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void SidebarTree::dragMoveEvent(QDragMoveEvent* event) {
  QTreeWidgetItem* item = itemAt(event->position().toPoint());
  if (item && item->data(0, KindRole).toInt() == CollectionItem &&
      event->mimeData()->hasFormat(QString::fromLatin1(BookListModel::kMimeType))) {
    setCurrentItem(nullptr);
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void SidebarTree::dropEvent(QDropEvent* event) {
  QTreeWidgetItem* item = itemAt(event->position().toPoint());
  if (!item || item->data(0, KindRole).toInt() != CollectionItem) {
    event->ignore();
    return;
  }
  const QList<qint64> ids = idsFromMime(event->mimeData());
  if (ids.isEmpty()) {
    event->ignore();
    return;
  }
  event->acceptProposedAction();
  emit booksDropped(item->data(0, CollectionIdRole).toLongLong(), ids);
}

// ---- LibraryWidget ----

LibraryWidget::LibraryWidget(Library* library, QWidget* parent)
    : QWidget(parent), library_(library), model_(new BookListModel(library, this)),
      shelfModel_(new BookListModel(library, this)) {
  shelfModel_->setContinueReadingMode(true);
  buildUi();
  reload();
}

void LibraryWidget::buildUi() {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* splitter = new QSplitter(Qt::Horizontal, this);
  outer->addWidget(splitter);

  sidebar_ = new SidebarTree(splitter);
  splitter->addWidget(sidebar_);

  auto* right = new QWidget(splitter);
  auto* rightLayout = new QVBoxLayout(right);
  rightLayout->setContentsMargins(0, 0, 0, 0);
  rightLayout->setSpacing(0);
  splitter->addWidget(right);
  splitter->setStretchFactor(0, 0);
  splitter->setStretchFactor(1, 1);
  splitter->setSizes({200, 900});

  // Continue reading shelf.
  shelfBox_ = new QWidget(right);
  auto* shelfLayout = new QVBoxLayout(shelfBox_);
  shelfLayout->setContentsMargins(10, 8, 10, 4);
  shelfLayout->setSpacing(2);
  auto* shelfTitle = new QLabel(tr("Continue reading"), shelfBox_);
  QFont tf = shelfTitle->font();
  tf.setBold(true);
  shelfTitle->setFont(tf);
  shelfLayout->addWidget(shelfTitle);
  shelf_ = new QListView(shelfBox_);
  shelf_->setModel(shelfModel_);
  shelf_->setItemDelegate(new CoverDelegate(true, shelf_));
  shelf_->setViewMode(QListView::IconMode);
  shelf_->setFlow(QListView::LeftToRight);
  shelf_->setWrapping(false);
  shelf_->setMovement(QListView::Static);
  shelf_->setResizeMode(QListView::Adjust);
  shelf_->setSelectionMode(QAbstractItemView::SingleSelection);
  shelf_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  shelf_->setSpacing(0);
  shelf_->setUniformItemSizes(true);
  shelf_->setFrameShape(QFrame::NoFrame);
  shelf_->setMouseTracking(true);
  shelf_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  shelf_->setFixedHeight(CoverDelegate::tileSize(true).height() + 22);
  shelfLayout->addWidget(shelf_);
  rightLayout->addWidget(shelfBox_);

  // Main views.
  contentStack_ = new QStackedWidget(right);
  rightLayout->addWidget(contentStack_, 1);

  viewStack_ = new QStackedWidget(contentStack_);
  contentStack_->addWidget(viewStack_);

  grid_ = new QListView(viewStack_);
  grid_->setModel(model_);
  grid_->setItemDelegate(new CoverDelegate(false, grid_));
  grid_->setViewMode(QListView::IconMode);
  grid_->setResizeMode(QListView::Adjust);
  grid_->setMovement(QListView::Static);
  grid_->setWrapping(true);
  grid_->setUniformItemSizes(true);
  grid_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  grid_->setSpacing(2);
  grid_->setFrameShape(QFrame::NoFrame);
  grid_->setMouseTracking(true);
  grid_->setDragEnabled(true);
  grid_->setDragDropMode(QAbstractItemView::DragOnly);
  grid_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  grid_->setContextMenuPolicy(Qt::CustomContextMenu);
  grid_->setModelColumn(BookListModel::TitleColumn);
  // No inline editing in the cover grid (metadata is edited in the list or the dialog). The default DoubleClicked edit
  // trigger would open a title editor on the editable title column and swallow the double-click, so books never opened.
  grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  viewStack_->addWidget(grid_);

  table_ = new QTableView(viewStack_);
  table_->setModel(model_);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table_->setSortingEnabled(true);
  table_->setAlternatingRowColors(true);
  table_->setShowGrid(false);
  table_->setFrameShape(QFrame::NoFrame);
  table_->verticalHeader()->hide();
  table_->horizontalHeader()->setStretchLastSection(false);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::TitleColumn, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::AuthorColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::SeriesColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::AddedColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::LastOpenedColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(BookListModel::ProgressColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSortIndicator(BookListModel::TitleColumn, Qt::AscendingOrder);
  table_->setDragEnabled(true);
  table_->setDragDropMode(QAbstractItemView::DragOnly);
  table_->setContextMenuPolicy(Qt::CustomContextMenu);
  // Inline editing of title / author / series in the list: F2, or click an already selected cell. A double click and
  // Return/Enter must open the book. Do NOT use EditKeyPressed here: on macOS Qt maps it to Return, so Return would start
  // an editor instead of emitting activated(). F2 is an explicit shortcut so it behaves the same on every platform.
  model_->setEditable(true);
  table_->setEditTriggers(QAbstractItemView::SelectedClicked);
  {
    auto* f2 = new QShortcut(QKeySequence(Qt::Key_F2), table_);
    f2->setContext(Qt::WidgetShortcut);
    connect(f2, &QShortcut::activated, this, [this] {
      const QModelIndex cur = table_->currentIndex();
      if (cur.isValid() && (model_->flags(cur) & Qt::ItemIsEditable)) {
        table_->edit(cur);
      }
    });
  }
  viewStack_->addWidget(table_);

  spines_ = new SpineShelfView(viewStack_);
  spines_->setModel(model_);
  spines_->setContextMenuPolicy(Qt::CustomContextMenu);
  viewStack_->addWidget(spines_);

  emptyLabel_ = new QLabel(contentStack_);
  emptyLabel_->setAlignment(Qt::AlignCenter);
  emptyLabel_->setWordWrap(true);
  emptyLabel_->setForegroundRole(QPalette::PlaceholderText);
  contentStack_->addWidget(emptyLabel_);

  // Opening a book: double-click or Enter.
  for (QAbstractItemView* view : std::initializer_list<QAbstractItemView*>{grid_, table_, spines_, shelf_}) {
    returnActivates(view);
  }
  connect(grid_, &QAbstractItemView::activated, this, [this](const QModelIndex& i) {
    const qint64 id = model_->bookIdAt(i);
    if (id > 0) {
      emit openBookRequested(id);
    }
  });
  connect(table_, &QAbstractItemView::activated, this, [this](const QModelIndex& i) {
    const qint64 id = model_->bookIdAt(i);
    if (id > 0) {
      emit openBookRequested(id);
    }
  });
  connect(spines_, &QAbstractItemView::activated, this, [this](const QModelIndex& i) {
    const qint64 id = model_->bookIdAt(i);
    if (id > 0) {
      emit openBookRequested(id);
    }
  });
  connect(shelf_, &QAbstractItemView::activated, this, [this](const QModelIndex& i) {
    const qint64 id = shelfModel_->bookIdAt(i);
    if (id > 0) {
      emit openBookRequested(id);
    }
  });
  connect(grid_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& p) { showBookContextMenu(p, grid_); });
  connect(table_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& p) { showBookContextMenu(p, table_); });
  connect(spines_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& p) { showBookContextMenu(p, spines_); });
  connect(shelf_, &QWidget::customContextMenuRequested, this,
          [this](const QPoint& p) { showBookContextMenu(p, shelf_); });
  shelf_->setContextMenuPolicy(Qt::CustomContextMenu);

  connect(sidebar_, &QTreeWidget::currentItemChanged, this, [this] {
    if (!rebuildingSidebar_) {
      applySidebarSelection();
    }
  });
  connect(sidebar_, &QWidget::customContextMenuRequested, this, &LibraryWidget::showSidebarContextMenu);
  connect(sidebar_, &SidebarTree::booksDropped, this, [this](qint64 collectionId, const QList<qint64>& ids) {
    addBooksToCollection(ids, collectionId);
  });

  connect(model_, &QAbstractItemModel::modelReset, this, [this] { updateShelfAndEmptyState(); });
  // An inline edit: the order, sidebar groups and Continue Reading shelf may change, so refresh once the
  // editor has closed.
  connect(model_, &BookListModel::bookEdited, this, [this](qint64) {
    QTimer::singleShot(0, this, [this] { afterMetadataEdited(); });
  });
  // Keep the sort indicator in step when the sort is changed from the toolbar.
  connect(table_->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this, [this](int, Qt::SortOrder) {});
  setViewMode(ViewMode::Grid);
}

QAbstractItemView* LibraryWidget::currentView() const {
  switch (mode_) {
    case ViewMode::List:
      return table_;
    case ViewMode::Shelf:
      return spines_;
    case ViewMode::Grid:
      break;
  }
  return grid_;
}

void LibraryWidget::setThemeId(const QString& themeId) {
  spines_->setThemeId(themeId);
  // bright (white) covers are dimmed on the dark and sepia themes only
  const bool dim = CoverDelegate::dimsOnTheme(themeId);
  for (QListView* v : {grid_, shelf_}) {
    if (auto* d = qobject_cast<CoverDelegate*>(v->itemDelegate())) {
      d->setDimBrightCovers(dim);
    }
    v->viewport()->update();
  }
}

void LibraryWidget::setShelfProps(bool on) { spines_->setPropsEnabled(on); }

bool LibraryWidget::shelfProps() const { return spines_->propsEnabled(); }

void LibraryWidget::setViewMode(ViewMode mode) {
  mode_ = mode;
  viewStack_->setCurrentWidget(currentView());
  updateShelfAndEmptyState();
}

void LibraryWidget::setSearchText(const QString& text) {
  model_->setSearch(text);
  shelfModel_->setSearch(text);
  updateShelfAndEmptyState();
}

void LibraryWidget::setSort(SortField field, Qt::SortOrder order) {
  model_->setSort(field, order);
  const auto section = [&]() -> int {
    switch (field) {
      case SortField::Title:
        return BookListModel::TitleColumn;
      case SortField::Author:
        return BookListModel::AuthorColumn;
      case SortField::Series:
        return BookListModel::SeriesColumn;
      case SortField::DateAdded:
        return BookListModel::AddedColumn;
      case SortField::LastOpened:
        return BookListModel::LastOpenedColumn;
      default:
        return -1;
    }
  }();
  if (section >= 0) {
    QSignalBlocker block(table_->horizontalHeader());
    table_->horizontalHeader()->setSortIndicator(section, order);
  }
}

void LibraryWidget::reload() {
  // A reload resets the model, which drops the selection: keep the same books selected (an edit should not
  // make you pick them again).
  const QList<qint64> keep = selectedBookIds();
  model_->reload();
  shelfModel_->reload();
  rebuildSidebar();
  updateShelfAndEmptyState();
  if (!keep.isEmpty()) {
    QAbstractItemView* view = currentView();
    QItemSelection sel;
    for (int r = 0; r < model_->rowCount(); ++r) {
      if (keep.contains(model_->bookIdAt(model_->index(r, 0)))) {
        sel.select(model_->index(r, 0), model_->index(r, model_->columnCount() - 1));
      }
    }
    view->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
  }
}

bool LibraryWidget::shelfVisible() const { return !shelfBox_->isHidden(); }

void LibraryWidget::updateShelfAndEmptyState() {
  const auto* cur = sidebar_->currentItem();
  const int kind = cur ? cur->data(0, SidebarTree::KindRole).toInt() : SidebarTree::AllBooks;
  const bool onAll = kind == SidebarTree::AllBooks;
  shelfBox_->setVisible(onAll && model_->search().trimmed().isEmpty() && shelfModel_->bookCount() > 0);

  // An empty library on the Shelf shows the empty wall itself ("No books yet", with the Atlas statue).
  const bool emptyShelf = mode_ == ViewMode::Shelf && onAll && model_->bookCount() == 0 && library_->bookCount() == 0 &&
                          model_->search().trimmed().isEmpty();
  if (model_->bookCount() == 0 && !emptyShelf) {
    QString text;
    if (!model_->search().trimmed().isEmpty()) {
      text = tr("No books match “%1”.").arg(model_->search().trimmed());
    } else if (library_->bookCount() == 0) {
      text = tr("Your library is empty.\n\nDrop .epub files here, or use File ▸ Import ePubs…\nor add a watch folder.");
    } else if (kind == SidebarTree::ContinueReading) {
      text = tr("Nothing to continue yet. Books you have started reading appear here.");
    } else {
      text = tr("No books here yet. Drag books onto this collection, or right-click a book ▸ Add to collection.");
    }
    emptyLabel_->setText(text);
    contentStack_->setCurrentWidget(emptyLabel_);
  } else {
    contentStack_->setCurrentWidget(viewStack_);
  }
}

void LibraryWidget::rebuildSidebar() {
  rebuildingSidebar_ = true;
  // Remember the selection.
  int keepKind = SidebarTree::AllBooks;
  qint64 keepId = -1;
  QString keepName;
  if (auto* cur = sidebar_->currentItem()) {
    keepKind = cur->data(0, SidebarTree::KindRole).toInt();
    keepId = cur->data(0, SidebarTree::CollectionIdRole).toLongLong();
    keepName = cur->data(0, SidebarTree::NameRole).toString();
  }
  bool authorsOpen = false;
  bool seriesOpen = false;
  for (int i = 0; i < sidebar_->topLevelItemCount(); ++i) {
    const auto* top = sidebar_->topLevelItem(i);
    const int k = top->data(0, SidebarTree::KindRole).toInt();
    authorsOpen = authorsOpen || (k == SidebarTree::AuthorsHeader && top->isExpanded());
    seriesOpen = seriesOpen || (k == SidebarTree::SeriesHeader && top->isExpanded());
  }
  sidebar_->clear();
  QTreeWidgetItem* selectItem = nullptr;

  auto* all = new QTreeWidgetItem(sidebar_, QStringList{tr("All Books  (%1)").arg(library_->bookCount())});
  all->setData(0, SidebarTree::KindRole, SidebarTree::AllBooks);
  if (keepKind == SidebarTree::AllBooks) {
    selectItem = all;
  }
  auto* cont = new QTreeWidgetItem(sidebar_, QStringList{tr("Continue Reading  (%1)").arg(library_->continueReading(500).size())});
  cont->setData(0, SidebarTree::KindRole, SidebarTree::ContinueReading);
  if (keepKind == SidebarTree::ContinueReading) {
    selectItem = cont;
  }
  auto* header = new QTreeWidgetItem(sidebar_, QStringList{tr("Collections")});
  header->setData(0, SidebarTree::KindRole, SidebarTree::CollectionsHeader);
  QFont hf = header->font(0);
  hf.setBold(true);
  header->setFont(0, hf);
  header->setFlags(Qt::ItemIsEnabled);
  const QList<Collection> cols = library_->collections();
  for (const Collection& c : cols) {
    const QString prefix = c.kind == CollectionKind::Tag ? QStringLiteral("# ") : QStringLiteral("▤ ");
    auto* item = new QTreeWidgetItem(header, QStringList{QStringLiteral("%1%2  (%3)").arg(prefix, c.name).arg(c.bookCount)});
    item->setData(0, SidebarTree::KindRole, SidebarTree::CollectionItem);
    item->setData(0, SidebarTree::CollectionIdRole, c.id);
    item->setToolTip(0, c.kind == CollectionKind::Tag ? tr("Tag: %1").arg(c.name) : tr("Shelf: %1").arg(c.name));
    if (keepKind == SidebarTree::CollectionItem && keepId == c.id) {
      selectItem = item;
    }
  }
  header->setExpanded(true);

  // Authors and Series: groups of the books' own (possibly edited) metadata. Collapsed until opened.
  auto groupHeader = [&](const QString& title, int headerKind, const QString& key) {
    auto* h = new QTreeWidgetItem(sidebar_, QStringList{title});
    h->setData(0, SidebarTree::KindRole, headerKind);
    QFont f = h->font(0);
    f.setBold(true);
    h->setFont(0, f);
    h->setFlags(Qt::ItemIsEnabled);
    h->setData(0, SidebarTree::NameRole, key);
    return h;
  };
  auto* authorsHeader = groupHeader(tr("Authors"), SidebarTree::AuthorsHeader, QStringLiteral("authors"));
  for (const NameCount& a : library_->authors()) {
    auto* item = new QTreeWidgetItem(authorsHeader, QStringList{QStringLiteral("%1  (%2)").arg(a.name).arg(a.count)});
    item->setData(0, SidebarTree::KindRole, SidebarTree::AuthorItem);
    item->setData(0, SidebarTree::NameRole, a.name);
    item->setToolTip(0, tr("Books by %1").arg(a.name));
    if (keepKind == SidebarTree::AuthorItem && keepName == a.name) {
      selectItem = item;
    }
  }
  auto* seriesHeader = groupHeader(tr("Series"), SidebarTree::SeriesHeader, QStringLiteral("series"));
  for (const NameCount& a : library_->seriesList()) {
    auto* item = new QTreeWidgetItem(seriesHeader, QStringList{QStringLiteral("%1  (%2)").arg(a.name).arg(a.count)});
    item->setData(0, SidebarTree::KindRole, SidebarTree::SeriesItem);
    item->setData(0, SidebarTree::NameRole, a.name);
    item->setToolTip(0, tr("Series: %1").arg(a.name));
    if (keepKind == SidebarTree::SeriesItem && keepName == a.name) {
      selectItem = item;
    }
  }
  authorsHeader->setExpanded(authorsOpen || keepKind == SidebarTree::AuthorItem);
  seriesHeader->setExpanded(seriesOpen || keepKind == SidebarTree::SeriesItem);
  if (!selectItem) {
    selectItem = all;  // the selected collection was deleted
  }
  sidebar_->setCurrentItem(selectItem);
  rebuildingSidebar_ = false;
  // The collection filter might have changed (deleted collection): re-apply it.
  applySidebarSelection();
}

void LibraryWidget::applySidebarSelection() {
  const auto* cur = sidebar_->currentItem();
  const int kind = cur ? cur->data(0, SidebarTree::KindRole).toInt() : SidebarTree::AllBooks;
  switch (kind) {
    case SidebarTree::ContinueReading:
      model_->setCollection(std::nullopt);
      model_->setAuthorFilter(QString());
      model_->setSeriesFilter(QString());
      model_->setContinueReadingMode(true);
      break;
    case SidebarTree::CollectionItem:
      model_->setContinueReadingMode(false);
      model_->setCollection(cur->data(0, SidebarTree::CollectionIdRole).toLongLong());
      break;
    case SidebarTree::AuthorItem:
      model_->setContinueReadingMode(false);
      model_->setAuthorFilter(cur->data(0, SidebarTree::NameRole).toString());
      break;
    case SidebarTree::SeriesItem:
      model_->setContinueReadingMode(false);
      model_->setSeriesFilter(cur->data(0, SidebarTree::NameRole).toString());
      break;
    default:
      model_->setContinueReadingMode(false);
      model_->setCollection(std::nullopt);
      model_->setAuthorFilter(QString());
      model_->setSeriesFilter(QString());
      break;
  }
  updateShelfAndEmptyState();
}

void LibraryWidget::showAllBooks() {
  for (int i = 0; i < sidebar_->topLevelItemCount(); ++i) {
    auto* it = sidebar_->topLevelItem(i);
    if (it->data(0, SidebarTree::KindRole).toInt() == SidebarTree::AllBooks) {
      sidebar_->setCurrentItem(it);
    }
  }
}

void LibraryWidget::showContinueReading() {
  for (int i = 0; i < sidebar_->topLevelItemCount(); ++i) {
    auto* it = sidebar_->topLevelItem(i);
    if (it->data(0, SidebarTree::KindRole).toInt() == SidebarTree::ContinueReading) {
      sidebar_->setCurrentItem(it);
    }
  }
}

void LibraryWidget::showCollection(qint64 collectionId) {
  QTreeWidgetItemIterator it(sidebar_);
  while (*it) {
    if ((*it)->data(0, SidebarTree::KindRole).toInt() == SidebarTree::CollectionItem &&
        (*it)->data(0, SidebarTree::CollectionIdRole).toLongLong() == collectionId) {
      sidebar_->setCurrentItem(*it);
      return;
    }
    ++it;
  }
}

void LibraryWidget::selectSidebarItem(int kind, const QString& name) {
  QTreeWidgetItemIterator it(sidebar_);
  while (*it) {
    if ((*it)->data(0, SidebarTree::KindRole).toInt() == kind &&
        (*it)->data(0, SidebarTree::NameRole).toString() == name) {
      if ((*it)->parent()) {
        (*it)->parent()->setExpanded(true);
      }
      sidebar_->setCurrentItem(*it);
      return;
    }
    ++it;
  }
}

void LibraryWidget::showAuthor(const QString& author) { selectSidebarItem(SidebarTree::AuthorItem, author); }
void LibraryWidget::showSeries(const QString& series) { selectSidebarItem(SidebarTree::SeriesItem, series); }

void LibraryWidget::afterMetadataEdited() {
  reload();
  emit libraryEdited();
}

bool LibraryWidget::editMetadata(const QList<qint64>& bookIds) {
  if (bookIds.isEmpty()) {
    return false;
  }
  MetadataDialog dlg(library_, bookIds, this);
  if (dlg.exec() != QDialog::Accepted) {
    return false;
  }
  afterMetadataEdited();
  emit statusMessage(bookIds.size() == 1 ? tr("Metadata saved.") : tr("Metadata changed for %n books.", nullptr, int(dlg.changedCount())));
  return true;
}

bool LibraryWidget::resetMetadata(const QList<qint64>& bookIds, bool askConfirmation) {
  QList<qint64> edited;
  for (qint64 id : bookIds) {
    const auto b = library_->book(id);
    if (b && b->edited) {
      edited << id;
    }
  }
  if (edited.isEmpty()) {
    return false;
  }
  if (askConfirmation && !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS")) {
    const auto a = QMessageBox::question(
        this, tr("Reset metadata"),
        tr("Put back the title, authors, series, language, description and cover the book itself has for %n book(s)? "
           "Tags and shelves are kept.", nullptr, int(edited.size())),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (a != QMessageBox::Yes) {
      return false;
    }
  }
  bool ok = true;
  for (qint64 id : std::as_const(edited)) {
    ok = library_->resetMetadata(id) && ok;
  }
  afterMetadataEdited();
  return ok;
}

bool LibraryWidget::editCell(qint64 bookId, int column) {
  setViewMode(ViewMode::List);
  for (int r = 0; r < model_->rowCount(); ++r) {
    const QModelIndex idx = model_->index(r, column);
    if (model_->bookIdAt(idx) == bookId) {
      table_->setCurrentIndex(idx);
      table_->edit(idx);
      return table_->indexWidget(idx) != nullptr;
    }
  }
  return false;
}

QList<qint64> LibraryWidget::selectedBookIds() const {
  QAbstractItemView* view = currentView();
  QList<qint64> ids;
  const QModelIndexList rows = view->selectionModel()->selectedRows();
  QModelIndexList idx = rows;
  if (mode_ != ViewMode::List || idx.isEmpty()) {
    idx = view->selectionModel()->selectedIndexes();
  }
  for (const QModelIndex& i : std::as_const(idx)) {
    const qint64 id = model_->bookIdAt(i);
    if (id > 0 && !ids.contains(id)) {
      ids.append(id);
    }
  }
  return ids;
}

qint64 LibraryWidget::currentBookId() const {
  QAbstractItemView* view = currentView();
  return model_->bookIdAt(view->currentIndex());
}

qint64 LibraryWidget::createCollection(const QString& name, CollectionKind kind) {
  const qint64 id = library_->createCollection(name.trimmed(), kind);
  if (id > 0) {
    reload();
    emit libraryEdited();
  } else {
    emit statusMessage(tr("Could not create “%1” (the name may already be in use).").arg(name.trimmed()));
  }
  return id;
}

bool LibraryWidget::addBooksToCollection(const QList<qint64>& bookIds, qint64 collectionId) {
  bool ok = true;
  for (qint64 id : bookIds) {
    ok = library_->addToCollection(id, collectionId) && ok;
  }
  reload();
  emit libraryEdited();
  emit statusMessage(ok ? tr("Added %n book(s) to the collection.", nullptr, int(bookIds.size()))
                        : tr("Could not add to the collection."));
  return ok;
}

bool LibraryWidget::removeFromLibrary(const QList<qint64>& bookIds, bool askConfirmation) {
  if (bookIds.isEmpty()) {
    return false;
  }
  if (askConfirmation) {
    QString what;
    if (bookIds.size() == 1) {
      const auto b = library_->book(bookIds.first());
      what = b ? QStringLiteral("“%1”").arg(b->title) : tr("this book");
    } else {
      what = tr("%1 books").arg(bookIds.size());
    }
    const auto answer = QMessageBox::question(
        this, tr("Remove from library"),
        tr("Remove %1 from your library?\n\nThe copy zreader keeps is deleted. The original file you imported "
           "from is not touched.")
            .arg(what),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) {
      return false;
    }
  }
  bool ok = true;
  for (qint64 id : bookIds) {
    ok = library_->removeBook(id, true) && ok;
  }
  reload();
  emit libraryEdited();
  emit statusMessage(tr("Removed %n book(s) from the library.", nullptr, int(bookIds.size())));
  return ok;
}

void LibraryWidget::promptNewCollection(CollectionKind kind) {
  bool ok = false;
  const QString name = QInputDialog::getText(
      this, kind == CollectionKind::Tag ? tr("New tag") : tr("New shelf"), tr("Name:"), QLineEdit::Normal,
      QString(), &ok);
  if (ok && !name.trimmed().isEmpty()) {
    createCollection(name, kind);
  }
}

void LibraryWidget::showBookContextMenu(const QPoint& viewPos, QAbstractItemView* view) {
  const QModelIndex under = view->indexAt(viewPos);
  BookListModel* m = view == shelf_ ? shelfModel_ : model_;
  QList<qint64> ids;
  if (under.isValid()) {
    if (!view->selectionModel()->isSelected(under)) {
      view->setCurrentIndex(under);
    }
    if (view == shelf_) {
      ids.append(m->bookIdAt(under));
    } else {
      ids = selectedBookIds();
    }
  }
  if (ids.isEmpty()) {
    return;
  }

  auto menu = bookContextMenu(ids, view != shelf_);
  menu->exec(view->viewport()->mapToGlobal(viewPos));
}

std::unique_ptr<QMenu> LibraryWidget::bookContextMenu(const QList<qint64>& ids, bool inMainView) {
  auto menu = std::make_unique<QMenu>(this);
  menu->setObjectName(QStringLiteral("bookContextMenu"));
  QAction* open = menu->addAction(tr("Open"));
  open->setEnabled(ids.size() == 1);
  connect(open, &QAction::triggered, this, [this, ids] { emit openBookRequested(ids.first()); });
  QAction* showFile = menu->addAction(tr("Show File in Folder"));
  showFile->setEnabled(ids.size() == 1);
  connect(showFile, &QAction::triggered, this, [this, ids] { showFileInFolder(ids.first()); });
  menu->addSeparator();
  QAction* editMeta = menu->addAction(ids.size() == 1 ? tr("Edit Metadata…")
                                                      : tr("Edit Metadata for %n Books…", nullptr, int(ids.size())));
  editMeta->setObjectName(QStringLiteral("editMetadataAction"));
  connect(editMeta, &QAction::triggered, this, [this, ids] { editMetadata(ids); });
  bool anyEdited = false;
  for (qint64 id : ids) {
    const auto b = library_->book(id);
    anyEdited = anyEdited || (b && b->edited);
  }
  if (anyEdited) {
    QAction* resetMeta = menu->addAction(tr("Reset to Book's Own Metadata…"));
    resetMeta->setObjectName(QStringLiteral("resetMetadataAction"));
    connect(resetMeta, &QAction::triggered, this, [this, ids] { resetMetadata(ids, true); });
  }
  menu->addSeparator();

  QMenu* addMenu = menu->addMenu(tr("Add to collection"));
  const QList<Collection> cols = library_->collections();
  for (const Collection& c : cols) {
    bool all = true;
    for (qint64 id : ids) {
      bool in = false;
      for (const Collection& bc : library_->collectionsForBook(id)) {
        if (bc.id == c.id) {
          in = true;
        }
      }
      all = all && in;
    }
    QAction* a = addMenu->addAction((c.kind == CollectionKind::Tag ? QStringLiteral("# ") : QStringLiteral("▤ ")) + c.name);
    a->setCheckable(true);
    a->setChecked(all);
    connect(a, &QAction::triggered, this, [this, ids, c, all] {
      if (all) {
        for (qint64 id : ids) {
          library_->removeFromCollection(id, c.id);
        }
        reload();
        emit libraryEdited();
      } else {
        addBooksToCollection(ids, c.id);
      }
    });
  }
  if (!cols.isEmpty()) {
    addMenu->addSeparator();
  }
  QAction* newTag = addMenu->addAction(tr("New tag…"));
  connect(newTag, &QAction::triggered, this, [this, ids] {
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New tag"), tr("Name:"), QLineEdit::Normal, QString(), &ok);
    if (ok && !name.trimmed().isEmpty()) {
      const qint64 cid = createCollection(name, CollectionKind::Tag);
      if (cid > 0) {
        addBooksToCollection(ids, cid);
      }
    }
  });
  QAction* newShelf = addMenu->addAction(tr("New shelf…"));
  connect(newShelf, &QAction::triggered, this, [this, ids] {
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New shelf"), tr("Name:"), QLineEdit::Normal, QString(), &ok);
    if (ok && !name.trimmed().isEmpty()) {
      const qint64 cid = createCollection(name, CollectionKind::Shelf);
      if (cid > 0) {
        addBooksToCollection(ids, cid);
      }
    }
  });

  // Remove from the collection being viewed.
  if (inMainView && model_->collection()) {
    const qint64 cid = *model_->collection();
    QAction* rm = menu->addAction(tr("Remove from this collection"));
    connect(rm, &QAction::triggered, this, [this, ids, cid] {
      for (qint64 id : ids) {
        library_->removeFromCollection(id, cid);
      }
      reload();
      emit libraryEdited();
    });
  }
  menu->addSeparator();
  QAction* remove = menu->addAction(tr("Remove from library…"));
  connect(remove, &QAction::triggered, this, [this, ids] { removeFromLibrary(ids, true); });
  return menu;
}

void LibraryWidget::showFileInFolder(qint64 bookId) {
  const auto b = library_->book(bookId);
  if (!b) {
    return;
  }
  if (qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS")) {
    emit statusMessage(tr("File: %1").arg(b->filePath));
    return;
  }
  QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(b->filePath).absolutePath()));
}

void LibraryWidget::showSidebarContextMenu(const QPoint& pos) {
  auto menu = sidebarContextMenu(sidebar_->itemAt(pos));
  menu->exec(sidebar_->viewport()->mapToGlobal(pos));
}

std::unique_ptr<QMenu> LibraryWidget::sidebarContextMenu(QTreeWidgetItem* item) {
  auto menu = std::make_unique<QMenu>(this);
  menu->setObjectName(QStringLiteral("sidebarContextMenu"));
  const bool isCollection = item && item->data(0, SidebarTree::KindRole).toInt() == SidebarTree::CollectionItem;
  const qint64 cid = isCollection ? item->data(0, SidebarTree::CollectionIdRole).toLongLong() : -1;
  connect(menu->addAction(tr("New tag…")), &QAction::triggered, this, [this] { promptNewCollection(CollectionKind::Tag); });
  connect(menu->addAction(tr("New shelf…")), &QAction::triggered, this, [this] { promptNewCollection(CollectionKind::Shelf); });
  if (isCollection) {
    QAction* show = new QAction(tr("Show Books"), menu.get());
    connect(show, &QAction::triggered, this, [this, cid] { showCollection(cid); });
    menu->insertAction(menu->actions().first(), show);
    menu->insertSeparator(menu->actions().at(1));
    menu->addSeparator();
    connect(menu->addAction(tr("Rename…")), &QAction::triggered, this, [this, cid] {
      QString current;
      for (const Collection& c : library_->collections()) {
        if (c.id == cid) {
          current = c.name;
        }
      }
      bool ok = false;
      const QString name = QInputDialog::getText(this, tr("Rename"), tr("Name:"), QLineEdit::Normal, current, &ok);
      if (ok && !name.trimmed().isEmpty()) {
        if (library_->renameCollection(cid, name.trimmed())) {
          reload();
          emit libraryEdited();
        } else {
          emit statusMessage(tr("Could not rename (the name may already be in use)."));
        }
      }
    });
    connect(menu->addAction(tr("Delete…")), &QAction::triggered, this, [this, cid] {
      const auto a = QMessageBox::question(this, tr("Delete collection"),
                                           tr("Delete this collection? The books stay in your library."),
                                           QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
      if (a == QMessageBox::Yes) {
        library_->deleteCollection(cid);
        reload();
        emit libraryEdited();
      }
    });
  }
  return menu;
}

}  // namespace zreader
