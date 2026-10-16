#pragma once

#include "BookListModel.hpp"
#include "Library.hpp"

#include <QTreeWidget>
#include <QWidget>

#include <memory>

class QLabel;
class QMenu;
class QListView;
class QStackedWidget;
class QTableView;

namespace zreader {

// The sidebar: All Books, Continue Reading and the collections (tags/shelves).
// Accepts books dragged from the views onto a collection.
class SidebarTree : public QTreeWidget {
  Q_OBJECT
 public:
  enum ItemKind { AllBooks = 1, ContinueReading, CollectionsHeader, CollectionItem };
  static constexpr int KindRole = Qt::UserRole;
  static constexpr int CollectionIdRole = Qt::UserRole + 1;
  explicit SidebarTree(QWidget* parent = nullptr);
 signals:
  void booksDropped(qint64 collectionId, const QList<qint64>& bookIds);

 protected:
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dropEvent(QDropEvent* event) override;
};

// The library page: sidebar, a "Continue reading" shelf, and the book views
// (cover grid or list table) over one BookListModel. Edits to collections and
// "remove from library" go straight to the Library on this thread.
class LibraryWidget : public QWidget {
  Q_OBJECT
 public:
  enum class ViewMode { Grid, List };

  explicit LibraryWidget(Library* library, QWidget* parent = nullptr);

  void setViewMode(ViewMode mode);
  ViewMode viewMode() const { return mode_; }
  void setSearchText(const QString& text);
  void setSort(SortField field, Qt::SortOrder order);
  SortField sortField() const { return model_->sortField(); }
  Qt::SortOrder sortOrder() const { return model_->sortOrder(); }

  // Re-reads books, shelf and sidebar from the library.
  void reload();

  BookListModel* model() { return model_; }
  BookListModel* shelfModel() { return shelfModel_; }
  QListView* gridView() { return grid_; }
  QTableView* tableView() { return table_; }
  QListView* shelfView() { return shelf_; }
  SidebarTree* sidebar() { return sidebar_; }
  QList<qint64> selectedBookIds() const;
  qint64 currentBookId() const;
  bool shelfVisible() const;

  // The same operations the context menus run (public for tests).
  bool addBooksToCollection(const QList<qint64>& bookIds, qint64 collectionId);
  qint64 createCollection(const QString& name, CollectionKind kind);
  bool removeFromLibrary(const QList<qint64>& bookIds, bool askConfirmation = true);
  // The right-click menu for these books (public so tests and screenshots can look at it). `inMainView` is
  // false for the Continue Reading shelf.
  std::unique_ptr<QMenu> bookContextMenu(const QList<qint64>& bookIds, bool inMainView = true);
  // Opens the folder holding the book's file in the file manager.
  void showFileInFolder(qint64 bookId);
  // The right-click menu for a sidebar entry (null item = empty area).
  std::unique_ptr<QMenu> sidebarContextMenu(QTreeWidgetItem* item);
  // Selects a sidebar entry.
  void showAllBooks();
  void showContinueReading();
  void showCollection(qint64 collectionId);

 signals:
  void openBookRequested(qint64 bookId);
  void statusMessage(const QString& message);
  void libraryEdited();  // books or collections changed (not just the view)

 private:
  void buildUi();
  void rebuildSidebar();
  void applySidebarSelection();
  void updateShelfAndEmptyState();
  void showBookContextMenu(const QPoint& viewPos, QAbstractItemView* view);
  void showSidebarContextMenu(const QPoint& pos);
  void promptNewCollection(CollectionKind kind);
  void selectionSync(const QModelIndex& index);

  Library* library_;
  BookListModel* model_;
  BookListModel* shelfModel_;
  SidebarTree* sidebar_;
  QWidget* shelfBox_;
  QListView* shelf_;
  QStackedWidget* viewStack_;
  QListView* grid_;
  QTableView* table_;
  QLabel* emptyLabel_;
  QStackedWidget* contentStack_;
  ViewMode mode_ = ViewMode::Grid;
  bool rebuildingSidebar_ = false;
};

}  // namespace zreader
