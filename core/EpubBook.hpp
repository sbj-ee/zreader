#pragma once

#include "ZipArchive.hpp"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace zreader {

struct EpubMetadata {
  QString title;
  QStringList authors;
  QString language;
  QString publisher;
  QString description;  // plain text (markup stripped)
  QString identifier;   // the package's unique-identifier, else the first dc:identifier
  QString date;
  QString series;                      // calibre:series, or an EPUB 3 belongs-to-collection of type series
  std::optional<double> seriesIndex;   // calibre:series_index / group-position

  QString author() const { return authors.join(QStringLiteral(", ")); }
};

struct ManifestItem {
  QString id;
  QString href;  // zip entry path, percent-decoded and resolved against the OPF directory
  QString mediaType;
  QString properties;  // space-separated EPUB 3 properties
};

struct SpineItem {
  QString idref;
  QString href;  // zip entry path
  QString mediaType;
  bool linear = true;
};

struct TocEntry {
  QString title;
  QString href;  // zip entry path, plus "#fragment" when the entry has one
  int level = 0;  // 0 = top level
};

// A parsed ePub (2 or 3): container.xml, OPF metadata/manifest/spine, cover, the
// EPUB 3 nav or EPUB 2 NCX table of contents, and per-chapter plain text.
// Read-only: the source file is never modified.
class EpubBook {
 public:
  enum class TocSource { None, Nav, Ncx };

  // Returns nullptr and fills *error if the file is not a usable ePub.
  static std::unique_ptr<EpubBook> open(const QString& path, QString* error = nullptr);

  QString path() const { return path_; }
  QString opfPath() const { return opfPath_; }
  QString version() const { return version_; }  // package version, e.g. "2.0" or "3.0"
  const EpubMetadata& metadata() const { return metadata_; }
  const QList<ManifestItem>& manifest() const { return manifest_; }
  const QList<SpineItem>& spine() const { return spine_; }
  const QList<TocEntry>& toc() const { return toc_; }
  TocSource tocSource() const { return tocSource_; }

  // Zip path of the cover image, or empty when the book declares none.
  QString coverHref() const { return coverHref_; }
  QString coverMediaType() const { return coverMediaType_; }
  // The cover image bytes (empty when there is no cover or it cannot be read).
  QByteArray coverData() const;

  // Raw bytes of any entry in the archive (zip path as in manifest()).
  bool readEntry(const QString& zipPath, QByteArray* out, QString* error = nullptr) const;
  // Plain text of a spine item (see htmlToText); empty for non-text or unreadable items.
  QString chapterText(int spineIndex) const;
  // Index in spine() of the item with this zip path (fragment ignored), or -1.
  int spineIndexForHref(const QString& href) const;

  // Joins a (possibly percent-encoded, possibly "#frag") href onto a base
  // directory inside the zip and normalises "..". Exposed for tests.
  static QString resolveHref(const QString& baseDir, const QString& href);

 private:
  EpubBook() = default;
  bool parse(QString* error);
  bool parseContainer(QString* error);
  bool parseOpf(const QByteArray& data, QString* error);
  void parseNav(const QByteArray& data, const QString& baseDir);
  void parseNcx(const QByteArray& data, const QString& baseDir);
  void findCover(const QString& coverMetaId);
  QString resolveEntryName(const QString& zipPath) const;

  QString path_;
  std::unique_ptr<ZipArchive> zip_;
  QString opfPath_;
  QString version_;
  EpubMetadata metadata_;
  QList<ManifestItem> manifest_;
  QList<SpineItem> spine_;
  QList<TocEntry> toc_;
  TocSource tocSource_ = TocSource::None;
  QString coverHref_;
  QString coverMediaType_;
  QString spineTocId_;
};

}  // namespace zreader
