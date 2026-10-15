#include "WatchFoldersDialog.hpp"

#include "BookListModel.hpp"
#include "LibraryService.hpp"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace zreader {

namespace {
constexpr int kIdRole = Qt::UserRole + 1;
}

WatchFoldersDialog::WatchFoldersDialog(Library* library, LibraryService* service, QWidget* parent)
    : QDialog(parent), library_(library), service_(service) {
  setWindowTitle(tr("Watch folders"));
  resize(760, 360);
  auto* layout = new QVBoxLayout(this);
  note_ = new QLabel(tr("New .epub files in these folders are imported automatically (a scan every few minutes). "
                        "Folders are only read, never written to. Use “Only when mounted” for NAS shares so an "
                        "unmounted share is skipped."),
                     this);
  note_->setWordWrap(true);
  layout->addWidget(note_);

  table_ = new QTableWidget(0, ColumnCount, this);
  table_->setHorizontalHeaderLabels({tr("On"), tr("Folder"), tr("Subfolders"), tr("Only when mounted"), tr("Last scan")});
  table_->horizontalHeader()->setSectionResizeMode(PathColumn, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(EnabledColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(RecursiveColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(RequireMountColumn, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(LastScanColumn, QHeaderView::ResizeToContents);
  table_->verticalHeader()->hide();
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  layout->addWidget(table_, 1);

  auto* row = new QHBoxLayout;
  auto* add = new QPushButton(tr("Add folder…"), this);
  auto* remove = new QPushButton(tr("Remove"), this);
  auto* scan = new QPushButton(tr("Scan now"), this);
  row->addWidget(add);
  row->addWidget(remove);
  row->addStretch(1);
  row->addWidget(scan);
  layout->addLayout(row);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  layout->addWidget(buttons);

  connect(add, &QPushButton::clicked, this, &WatchFoldersDialog::chooseFolder);
  connect(remove, &QPushButton::clicked, this, &WatchFoldersDialog::removeSelected);
  connect(scan, &QPushButton::clicked, this, [this] {
    if (service_) {
      service_->scanNow();
    }
  });
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
  connect(table_, &QTableWidget::itemChanged, this, &WatchFoldersDialog::onItemChanged);
  reload();
}

void WatchFoldersDialog::reload() {
  loading_ = true;
  table_->setRowCount(0);
  const QList<WatchFolder> folders = library_->watchFolders();
  table_->setRowCount(int(folders.size()));
  int r = 0;
  for (const WatchFolder& f : folders) {
    auto check = [&](bool on) {
      auto* it = new QTableWidgetItem;
      it->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
      it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
      it->setData(kIdRole, f.id);
      return it;
    };
    table_->setItem(r, EnabledColumn, check(f.enabled));
    auto* path = new QTableWidgetItem(f.path);
    path->setData(kIdRole, f.id);
    path->setToolTip(f.path);
    table_->setItem(r, PathColumn, path);
    table_->setItem(r, RecursiveColumn, check(f.recursive));
    table_->setItem(r, RequireMountColumn, check(f.requireMount));
    auto* last = new QTableWidgetItem(f.lastScan > 0 ? BookListModel::formatTimestamp(f.lastScan) : tr("never"));
    last->setData(kIdRole, f.id);
    table_->setItem(r, LastScanColumn, last);
    ++r;
  }
  loading_ = false;
}

bool WatchFoldersDialog::addFolder(const QString& path, bool recursive, bool requireMount) {
  if (path.isEmpty()) {
    return false;
  }
  const qint64 id = library_->addWatchFolder(path, recursive, requireMount);
  if (id <= 0) {
    note_->setText(tr("Could not add the folder: %1").arg(library_->lastError()));
    return false;
  }
  reload();
  emit foldersChanged();
  return true;
}

void WatchFoldersDialog::chooseFolder() {
  const QString dir = QFileDialog::getExistingDirectory(this, tr("Add watch folder"), QString(),
                                                        QFileDialog::ShowDirsOnly | QFileDialog::ReadOnly);
  if (!dir.isEmpty() && addFolder(dir) && service_) {
    service_->scanNow();
  }
}

void WatchFoldersDialog::removeSelected() {
  const int row = table_->currentRow();
  if (row < 0) {
    return;
  }
  const qint64 id = table_->item(row, PathColumn)->data(kIdRole).toLongLong();
  library_->removeWatchFolder(id);
  reload();
  emit foldersChanged();
}

void WatchFoldersDialog::onItemChanged(QTableWidgetItem* item) {
  if (loading_ || !item) {
    return;
  }
  const int row = item->row();
  const qint64 id = item->data(kIdRole).toLongLong();
  const bool enabled = table_->item(row, EnabledColumn)->checkState() == Qt::Checked;
  const bool recursive = table_->item(row, RecursiveColumn)->checkState() == Qt::Checked;
  const bool mount = table_->item(row, RequireMountColumn)->checkState() == Qt::Checked;
  if (item->column() == EnabledColumn) {
    library_->setWatchFolderEnabled(id, enabled);
  } else if (item->column() == RecursiveColumn || item->column() == RequireMountColumn) {
    library_->setWatchFolderOptions(id, recursive, mount);
  }
  emit foldersChanged();
}

}  // namespace zreader
