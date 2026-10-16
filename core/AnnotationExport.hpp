#pragma once

#include "Library.hpp"

#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>

namespace zreader {

enum class ExportFormat { Markdown, Html };

struct ExportBook {
  QString title;
  QString author;
};

struct ChapterInfo {
  QString title;
  int order = 0;  // reading order of the chapter, to group and sort
};
using ChapterLookup = std::function<ChapterInfo(const QString& spineHref)>;

// One book's highlights, notes and bookmarks as a document: grouped by chapter in reading order, each highlight
// as a quotation with its note, then the bookmarks. `exportedAt` is shown in the header (UTC is not assumed:
// the local date of the timestamp is used).
QString annotationsAsMarkdown(const ExportBook& book, const QList<Annotation>& annotations,
                              const QList<Bookmark>& bookmarks, const ChapterLookup& chapters,
                              const QDateTime& exportedAt = QDateTime::currentDateTime());
QString annotationsAsHtml(const ExportBook& book, const QList<Annotation>& annotations,
                          const QList<Bookmark>& bookmarks, const ChapterLookup& chapters,
                          const QDateTime& exportedAt = QDateTime::currentDateTime());

// Opens the book's ePub for chapter titles (table of contents) and returns the whole export. Empty (with
// *error) when the book is unknown or has nothing to export.
QString exportBookAnnotations(const Library& library, qint64 bookId, ExportFormat format, QString* error = nullptr);

// Writes the export to `path` (HTML for a .html/.htm suffix, Markdown otherwise), atomically. False with *error
// on failure.
bool exportBookAnnotationsToFile(const Library& library, qint64 bookId, const QString& path, QString* error = nullptr);

// Colour names an annotation can have, in menu order.
QStringList annotationColors();

}  // namespace zreader
