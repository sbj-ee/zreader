#pragma once

#include "Library.hpp"

#include <QDialog>

class QTableWidget;
class QTableWidgetItem;
class QLabel;

namespace zreader {

class LibraryService;

// Lists the watch folders with enable / recursive / require-mount toggles, and
// can add, remove and scan them now. Watch folders are only ever read.
class WatchFoldersDialog : public QDialog {
  Q_OBJECT
 public:
  enum Column { EnabledColumn, PathColumn, RecursiveColumn, RequireMountColumn, LastScanColumn, ColumnCount };
  WatchFoldersDialog(Library* library, LibraryService* service, QWidget* parent = nullptr);

  QTableWidget* table() const { return table_; }
  // Adds a folder (also what the Add button does after the folder picker).
  bool addFolder(const QString& path, bool recursive = true, bool requireMount = false);
  void reload();

 signals:
  void foldersChanged();

 private:
  void onItemChanged(QTableWidgetItem* item);
  void removeSelected();
  void chooseFolder();

  Library* library_;
  LibraryService* service_;
  QTableWidget* table_;
  QLabel* note_;
  bool loading_ = false;
};

}  // namespace zreader
