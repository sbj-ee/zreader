#include "AnnotationsDialog.hpp"

#include "AnnotationExport.hpp"
#include "EpubBook.hpp"
#include "ReturnActivates.hpp"
#include "RichTextDelegate.hpp"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTabWidget>
#include <QVBoxLayout>

namespace zreader {

namespace {
constexpr int kBookRole = Qt::UserRole + 1;
constexpr int kHrefRole = Qt::UserRole + 2;
constexpr int kOffsetRole = Qt::UserRole + 3;
constexpr int kIdRole = Qt::UserRole + 4;
bool dialogsOn() { return !qEnvironmentVariableIsSet("ZREADER_NO_DIALOGS"); }
QString shortDate(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd")); }
QString clip(const QString& s, int n) {
  const QString t = s.simplified();
  return t.size() > n ? t.left(n) + QStringLiteral("…") : t;
}
QString pathOf(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.left(h) : href;
}
}  // namespace

AnnotationsDialog::AnnotationsDialog(Library* library, const ReaderTheme& theme, QWidget* parent)
    : QDialog(parent), lib_(library), theme_(theme) {
  setObjectName(QStringLiteral("annotationsDialog"));
  setWindowTitle(tr("Bookmarks and Notes — all books"));
  auto* lay = new QVBoxLayout(this);
  filter_ = new QLineEdit(this);
  filter_->setObjectName(QStringLiteral("annotationFilter"));
  filter_->setPlaceholderText(tr("Filter by text, note or book title"));
  filter_->setClearButtonEnabled(true);
  lay->addWidget(filter_);
  tabs_ = new QTabWidget(this);
  auto makeList = [&](const QString& name) {
    auto* l = new QListWidget(tabs_);
    l->setObjectName(name);
    l->setItemDelegate(new RichTextDelegate(l));
    l->setUniformItemSizes(false);
    l->setResizeMode(QListView::Adjust);
    l->setWordWrap(true);
    l->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    l->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    return l;
  };
  bookmarks_ = makeList(QStringLiteral("allBookmarks"));
  highlights_ = makeList(QStringLiteral("allHighlights"));
  tabs_->addTab(bookmarks_, tr("Bookmarks"));
  tabs_->addTab(highlights_, tr("Highlights && Notes"));
  lay->addWidget(tabs_, 1);

  auto* row = new QHBoxLayout;
  auto* openBtn = new QPushButton(tr("Open"), this);
  auto* delBtn = new QPushButton(tr("Delete"), this);
  auto* expBtn = new QPushButton(tr("Export This Book…"), this);
  openBtn->setObjectName(QStringLiteral("annotationOpen"));
  delBtn->setObjectName(QStringLiteral("annotationDelete"));
  expBtn->setObjectName(QStringLiteral("annotationExport"));
  expBtn->setToolTip(tr("Save this book's highlights, notes and bookmarks as Markdown or HTML"));
  row->addWidget(openBtn);
  row->addWidget(delBtn);
  row->addWidget(expBtn);
  row->addStretch(1);
  auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
  row->addWidget(close);
  lay->addLayout(row);

  connect(filter_, &QLineEdit::textChanged, this, [this] { reload(); });
  connect(openBtn, &QPushButton::clicked, this, &AnnotationsDialog::openCurrent);
  connect(delBtn, &QPushButton::clicked, this, [this] { deleteCurrent(true); });
  connect(expBtn, &QPushButton::clicked, this, &AnnotationsDialog::exportCurrent);
  connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
  returnActivates(bookmarks_);
  returnActivates(highlights_);
  connect(bookmarks_, &QListWidget::itemActivated, this, [this] { openCurrent(); });
  connect(highlights_, &QListWidget::itemActivated, this, [this] { openCurrent(); });
  resize(720, 520);
  reload();
}

QString AnnotationsDialog::chapterTitle(qint64 bookId, const QString& href) {
  if (const int page = pdfPageFromHref(href); page >= 0) {
    return tr("Page %1 (PDF)").arg(page + 1);
  }
  std::shared_ptr<EpubBook> book = books_.value(bookId);
  if (!book) {
    if (const auto rec = lib_->book(bookId)) {
      book = std::shared_ptr<EpubBook>(EpubBook::open(rec->filePath).release());
    }
    books_.insert(bookId, book);
  }
  if (book) {
    for (const TocEntry& e : book->toc()) {
      if (pathOf(e.href) == pathOf(href)) {
        return e.title;
      }
    }
    const int idx = book->spineIndexForHref(pathOf(href));
    if (idx >= 0) {
      return tr("Chapter %1").arg(idx + 1);
    }
  }
  return pathOf(href);
}

void AnnotationsDialog::reload() {
  const QString f = filter_->text().trimmed();
  bookmarks_->clear();
  highlights_->clear();
  for (const Bookmark& b : lib_->allBookmarks(f)) {
    auto* it = new QListWidgetItem(bookmarks_);
    QString html = QStringLiteral("<b>%1</b> · %2 · <span style=\"color:%3\">%4</span>")
                       .arg(b.bookTitle.toHtmlEscaped(), chapterTitle(b.bookId, b.spineHref).toHtmlEscaped(),
                            cssColor(theme_.muted), shortDate(b.createdAt));
    if (!b.snippet.isEmpty()) {
      html += QStringLiteral("<br>“%1”").arg(clip(b.snippet, 160).toHtmlEscaped());
    }
    if (!b.note.isEmpty()) {
      html += QStringLiteral("<br><b>Note:</b> %1").arg(clip(b.note, 240).toHtmlEscaped());
    }
    it->setText(html);
    it->setData(kBookRole, b.bookId);
    it->setData(kHrefRole, b.spineHref);
    it->setData(kOffsetRole, b.charOffset);
    it->setData(kIdRole, b.id);
  }
  for (const Annotation& a : lib_->allAnnotations(f)) {
    auto* it = new QListWidgetItem(highlights_);
    QString html = QStringLiteral("<span style=\"color:%1\">■</span> <b>%2</b> · %3 · <span style=\"color:%4\">%5</span>"
                                  "<br><i>“%6”</i>")
                       .arg(cssColor(ReaderTheme::swatch(a.color)), a.bookTitle.toHtmlEscaped(),
                            chapterTitle(a.bookId, a.spineHref).toHtmlEscaped(), cssColor(theme_.muted),
                            shortDate(a.createdAt), clip(a.quote, 220).toHtmlEscaped());
    if (!a.note.isEmpty()) {
      html += QStringLiteral("<br><b>Note:</b> %1").arg(clip(a.note, 300).toHtmlEscaped());
    }
    it->setText(html);
    it->setData(kBookRole, a.bookId);
    it->setData(kHrefRole, a.spineHref);
    it->setData(kOffsetRole, a.start);
    it->setData(kIdRole, a.id);
  }
}

qint64 AnnotationsDialog::currentBookId() const {
  const QListWidget* l = tabs_->currentIndex() == Bookmarks ? bookmarks_ : highlights_;
  const QListWidgetItem* it = l->currentItem();
  return it ? it->data(kBookRole).toLongLong() : 0;
}

void AnnotationsDialog::openCurrent() {
  const QListWidget* l = tabs_->currentIndex() == Bookmarks ? bookmarks_ : highlights_;
  if (const QListWidgetItem* it = l->currentItem()) {
    // A PDF highlight's offset is a text position, not a place on the page: it is opened by its id.
    if (tabs_->currentIndex() == Highlights && pdfPageFromHref(it->data(kHrefRole).toString()) >= 0) {
      emit openPdfHighlightRequested(it->data(kBookRole).toLongLong(), it->data(kIdRole).toLongLong());
      return;
    }
    emit openRequested(it->data(kBookRole).toLongLong(), it->data(kHrefRole).toString(), it->data(kOffsetRole).toLongLong());
  }
}

void AnnotationsDialog::deleteCurrent(bool ask) {
  const bool marks = tabs_->currentIndex() == Bookmarks;
  QListWidget* l = marks ? bookmarks_ : highlights_;
  const QListWidgetItem* it = l->currentItem();
  if (!it) {
    return;
  }
  if (ask && dialogsOn()) {
    const auto a = QMessageBox::question(this, tr("Delete"),
                                         marks ? tr("Delete this bookmark?") : tr("Delete this highlight and its note?"),
                                         QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (a != QMessageBox::Yes) {
      return;
    }
  }
  const qint64 id = it->data(kIdRole).toLongLong();
  if (marks) {
    lib_->removeBookmark(id);
  } else {
    lib_->removeAnnotation(id);
  }
  reload();
}

bool AnnotationsDialog::exportBook(qint64 bookId, const QString& path, QString* error) {
  return exportBookAnnotationsToFile(*lib_, bookId, path, error);
}

void AnnotationsDialog::exportCurrent() {
  const qint64 id = currentBookId();
  if (id <= 0) {
    return;
  }
  const auto rec = lib_->book(id);
  QString base = rec ? rec->title : QStringLiteral("annotations");
  base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral("_"));
  QString selected;
  const QString path = QFileDialog::getSaveFileName(this, tr("Export annotations"), base + QStringLiteral(".md"),
                                                    tr("Markdown (*.md);;HTML (*.html)"), &selected);
  if (path.isEmpty()) {
    return;
  }
  QString err;
  if (!exportBook(id, path, &err) && dialogsOn()) {
    QMessageBox::warning(this, tr("Export"), tr("Could not export: %1").arg(err));
  }
}

}  // namespace zreader
