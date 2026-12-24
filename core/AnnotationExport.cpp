#include "AnnotationExport.hpp"

#include "EpubBook.hpp"

#include <QLocale>
#include <QSaveFile>
#include <QMap>

#include <algorithm>

namespace zreader {

QStringList annotationColors() {
  return {QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("blue"), QStringLiteral("pink"),
          QStringLiteral("orange")};
}

namespace {

QString pathOf(const QString& href) {
  const qsizetype h = href.indexOf(QLatin1Char('#'));
  return h >= 0 ? href.left(h) : href;
}

QString colorLabel(const QString& c) {
  return c.isEmpty() ? QString() : c.left(1).toUpper() + c.mid(1);
}

QString dateText(qint64 ms) {
  return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd"));
}

struct Chapter {
  ChapterInfo info;
  QList<const Annotation*> notes;
  QList<const Bookmark*> marks;
};

QMap<QString, Chapter> groupByChapter(const QList<Annotation>& annotations, const QList<Bookmark>& bookmarks,
                                      const ChapterLookup& chapters) {
  QMap<QString, Chapter> out;
  auto chapter = [&](const QString& href) -> Chapter& {
    auto it = out.find(href);
    if (it == out.end()) {
      Chapter c;
      c.info = chapters ? chapters(href) : ChapterInfo{href, 0};
      it = out.insert(href, c);
    }
    return it.value();
  };
  for (const Annotation& a : annotations) {
    chapter(a.spineHref).notes.append(&a);
  }
  for (const Bookmark& b : bookmarks) {
    chapter(b.spineHref).marks.append(&b);
  }
  return out;
}

QList<const Chapter*> orderedChapters(const QMap<QString, Chapter>& map) {
  QList<const Chapter*> list;
  for (auto it = map.cbegin(); it != map.cend(); ++it) {
    list.append(&it.value());
  }
  std::stable_sort(list.begin(), list.end(),
                   [](const Chapter* a, const Chapter* b) { return a->info.order < b->info.order; });
  return list;
}

QString quoteBlock(const QString& text) {
  QStringList lines;
  for (const QString& l : text.split(QLatin1Char('\n'))) {
    lines << (l.trimmed().isEmpty() ? QStringLiteral(">") : QStringLiteral("> ") + l);
  }
  return lines.join(QLatin1Char('\n'));
}

QString summary(int highlights, int notes, int bookmarks) {
  return QStringLiteral("%1 highlight%2 · %3 note%4 · %5 bookmark%6")
      .arg(highlights).arg(highlights == 1 ? "" : "s")
      .arg(notes).arg(notes == 1 ? "" : "s")
      .arg(bookmarks).arg(bookmarks == 1 ? "" : "s");
}

}  // namespace

QString annotationsAsMarkdown(const ExportBook& book, const QList<Annotation>& annotations,
                              const QList<Bookmark>& bookmarks, const ChapterLookup& chapters,
                              const QDateTime& exportedAt) {
  int notes = 0;
  for (const Annotation& a : annotations) {
    notes += a.note.isEmpty() ? 0 : 1;
  }
  QString md;
  md += QStringLiteral("# %1\n\n").arg(book.title);
  if (!book.author.isEmpty()) {
    md += QStringLiteral("*%1*\n\n").arg(book.author);
  }
  md += QStringLiteral("Exported from zreader on %1 · %2\n\n")
            .arg(exportedAt.toString(QStringLiteral("yyyy-MM-dd")),
                 summary(int(annotations.size()), notes, int(bookmarks.size())));
  const auto map = groupByChapter(annotations, bookmarks, chapters);
  bool anyBookmark = false;
  for (const Chapter* c : orderedChapters(map)) {
    if (!c->notes.isEmpty()) {
      md += QStringLiteral("## %1\n\n").arg(c->info.title);
      for (const Annotation* a : c->notes) {
        md += quoteBlock(a->quote) + QStringLiteral("\n\n");
        if (!a->note.isEmpty()) {
          md += QStringLiteral("**Note:** %1\n\n").arg(a->note.trimmed());
        }
        md += QStringLiteral("<sub>%1 highlight · %2</sub>\n\n").arg(colorLabel(a->color), dateText(a->createdAt));
      }
    }
    anyBookmark = anyBookmark || !c->marks.isEmpty();
  }
  if (anyBookmark) {
    md += QStringLiteral("## Bookmarks\n\n");
    for (const Chapter* c : orderedChapters(map)) {
      for (const Bookmark* b : c->marks) {
        QString line = QStringLiteral("- **%1**").arg(c->info.title);
        if (!b->label.isEmpty() && !b->label.startsWith(c->info.title)) {
          line += QStringLiteral(" — %1").arg(b->label);
        }
        if (!b->snippet.isEmpty()) {
          line += QStringLiteral(": “%1”").arg(b->snippet);
        }
        line += QStringLiteral(" (%1)").arg(dateText(b->createdAt));
        if (!b->note.isEmpty()) {
          line += QStringLiteral("\n  - Note: %1").arg(b->note.trimmed());
        }
        md += line + QLatin1Char('\n');
      }
    }
    md += QLatin1Char('\n');
  }
  if (annotations.isEmpty() && bookmarks.isEmpty()) {
    md += QStringLiteral("*No highlights, notes or bookmarks.*\n");
  }
  return md;
}

QString annotationsAsHtml(const ExportBook& book, const QList<Annotation>& annotations,
                          const QList<Bookmark>& bookmarks, const ChapterLookup& chapters,
                          const QDateTime& exportedAt) {
  int notes = 0;
  for (const Annotation& a : annotations) {
    notes += a.note.isEmpty() ? 0 : 1;
  }
  auto esc = [](const QString& s) { return s.toHtmlEscaped(); };
  QString h;
  h += QStringLiteral("<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>%1 — highlights and notes</title>\n"
                      "<style>body{font-family:serif;max-width:42em;margin:2em auto;padding:0 1em;line-height:1.5}"
                      "blockquote{margin:1em 0 .3em;padding:.2em 1em;border-left:.4em solid #ccc}"
                      "blockquote.yellow{border-color:#e8c800}blockquote.green{border-color:#3fae5d}"
                      "blockquote.blue{border-color:#3c8cdc}blockquote.pink{border-color:#e05a9a}"
                      "blockquote.orange{border-color:#e8862a}.note{margin:.2em 0 .2em 1.4em}"
                      ".meta{color:#777;font-size:.85em;margin:0 0 1em 1.4em}</style></head><body>\n")
           .arg(esc(book.title));
  h += QStringLiteral("<h1>%1</h1>\n").arg(esc(book.title));
  if (!book.author.isEmpty()) {
    h += QStringLiteral("<p><em>%1</em></p>\n").arg(esc(book.author));
  }
  h += QStringLiteral("<p class=\"meta\">Exported from zreader on %1 · %2</p>\n")
           .arg(exportedAt.toString(QStringLiteral("yyyy-MM-dd")),
                esc(summary(int(annotations.size()), notes, int(bookmarks.size()))));
  const auto map = groupByChapter(annotations, bookmarks, chapters);
  bool anyBookmark = false;
  for (const Chapter* c : orderedChapters(map)) {
    if (!c->notes.isEmpty()) {
      h += QStringLiteral("<h2>%1</h2>\n").arg(esc(c->info.title));
      for (const Annotation* a : c->notes) {
        h += QStringLiteral("<blockquote class=\"%1\">%2</blockquote>\n")
                 .arg(esc(a->color), esc(a->quote).replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        if (!a->note.isEmpty()) {
          h += QStringLiteral("<p class=\"note\"><strong>Note:</strong> %1</p>\n").arg(esc(a->note.trimmed()));
        }
        h += QStringLiteral("<p class=\"meta\">%1 highlight · %2</p>\n").arg(esc(colorLabel(a->color)), dateText(a->createdAt));
      }
    }
    anyBookmark = anyBookmark || !c->marks.isEmpty();
  }
  if (anyBookmark) {
    h += QStringLiteral("<h2>Bookmarks</h2>\n<ul>\n");
    for (const Chapter* c : orderedChapters(map)) {
      for (const Bookmark* b : c->marks) {
        h += QStringLiteral("<li><strong>%1</strong>").arg(esc(c->info.title));
        if (!b->snippet.isEmpty()) {
          h += QStringLiteral(": “%1”").arg(esc(b->snippet));
        }
        h += QStringLiteral(" (%1)").arg(dateText(b->createdAt));
        if (!b->note.isEmpty()) {
          h += QStringLiteral("<br>Note: %1").arg(esc(b->note.trimmed()));
        }
        h += QStringLiteral("</li>\n");
      }
    }
    h += QStringLiteral("</ul>\n");
  }
  h += QStringLiteral("</body></html>\n");
  return h;
}

QString exportBookAnnotations(const Library& library, qint64 bookId, ExportFormat format, QString* error) {
  const auto rec = library.book(bookId);
  if (!rec) {
    if (error) {
      *error = QStringLiteral("no such book");
    }
    return {};
  }
  const QList<Annotation> annotations = library.annotations(bookId) + library.pdfAnnotations(bookId);
  const QList<Bookmark> bookmarks = library.bookmarks(bookId) + library.pdfBookmarks(bookId);
  std::unique_ptr<EpubBook> epub = EpubBook::open(rec->filePath);
  ChapterLookup lookup = [&](const QString& href) {
    ChapterInfo ci{href, 1 << 20};
    const int page = pdfPageFromHref(href);
    if (page >= 0) {  // the PDF's pages come after the ePub's chapters
      ci.title = QStringLiteral("Page %1").arg(page + 1);
      ci.order = (1 << 21) + page;
    } else if (epub) {
      const int idx = epub->spineIndexForHref(pathOf(href));
      if (idx >= 0) {
        ci.order = idx;
        ci.title = QStringLiteral("Chapter %1").arg(idx + 1);
        for (const TocEntry& e : epub->toc()) {
          if (pathOf(e.href) == pathOf(href)) {
            ci.title = e.title;
            break;
          }
        }
      }
    }
    return ci;
  };
  const ExportBook eb{rec->title, rec->author};
  return format == ExportFormat::Markdown ? annotationsAsMarkdown(eb, annotations, bookmarks, lookup)
                                          : annotationsAsHtml(eb, annotations, bookmarks, lookup);
}

bool exportBookAnnotationsToFile(const Library& library, qint64 bookId, const QString& path, QString* error) {
  const bool html = path.endsWith(QLatin1String(".html"), Qt::CaseInsensitive) ||
                    path.endsWith(QLatin1String(".htm"), Qt::CaseInsensitive);
  const QString doc = exportBookAnnotations(library, bookId, html ? ExportFormat::Html : ExportFormat::Markdown, error);
  if (doc.isEmpty()) {
    return false;
  }
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly) || f.write(doc.toUtf8()) < 0 || !f.commit()) {
    if (error) {
      *error = f.errorString();
    }
    return false;
  }
  return true;
}

}  // namespace zreader
