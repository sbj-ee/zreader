#include "EpubBook.hpp"

#include "HtmlText.hpp"

#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QXmlStreamEntityResolver>
#include <QXmlStreamReader>

namespace zreader {

namespace {

const char kOpsNs[] = "http://www.idpf.org/2007/ops";

// Lets QXmlStreamReader accept XHTML named entities (&nbsp; etc.) that are only
// declared by an external DTD it does not load.
class HtmlEntityResolver : public QXmlStreamEntityResolver {
 public:
  QString resolveUndeclaredEntity(const QString& name) override {
    bool ok = false;
    const QString v = htmlNamedEntity(name, &ok);
    return ok ? v : QString();
  }
};

QString dirOf(const QString& zipPath) {
  const qsizetype slash = zipPath.lastIndexOf(QLatin1Char('/'));
  return slash < 0 ? QString() : zipPath.left(slash);
}

bool hasToken(const QString& spaceSeparated, const QString& token) {
  const QStringList parts = spaceSeparated.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  return parts.contains(token);
}

QString cleanText(QString s) {
  return s.simplified();
}

}  // namespace

QString EpubBook::resolveHref(const QString& baseDir, const QString& href) {
  QString path = href;
  QString fragment;
  const qsizetype hash = path.indexOf(QLatin1Char('#'));
  if (hash >= 0) {
    fragment = path.mid(hash);
    path = path.left(hash);
  }
  path = QUrl::fromPercentEncoding(path.toUtf8());
  QString joined;
  if (path.startsWith(QLatin1Char('/'))) {
    joined = path.mid(1);
  } else if (baseDir.isEmpty()) {
    joined = path;
  } else {
    joined = baseDir + QLatin1Char('/') + path;
  }
  QString cleaned = QDir::cleanPath(joined);
  while (cleaned.startsWith(QLatin1String("../"))) {
    cleaned = cleaned.mid(3);
  }
  if (cleaned == QLatin1String(".")) {
    cleaned.clear();
  }
  return cleaned + fragment;
}

std::unique_ptr<EpubBook> EpubBook::open(const QString& path, QString* error) {
  std::unique_ptr<EpubBook> book(new EpubBook());
  book->path_ = path;
  book->zip_ = ZipArchive::open(path, error);
  if (!book->zip_) {
    return nullptr;
  }
  if (!book->parse(error)) {
    return nullptr;
  }
  return book;
}

QString EpubBook::resolveEntryName(const QString& zipPath) const {
  if (zip_->contains(zipPath)) {
    return zipPath;
  }
  // Tolerate case differences and unencoded/encoded mismatches.
  const QString lower = zipPath.toLower();
  for (const QString& name : zip_->entryNames()) {
    if (name.toLower() == lower) {
      return name;
    }
  }
  return QString();
}

bool EpubBook::readEntry(const QString& zipPath, QByteArray* out, QString* error) const {
  const QString name = resolveEntryName(zipPath);
  if (name.isEmpty()) {
    if (error) {
      *error = QStringLiteral("entry not found in ePub: %1").arg(zipPath);
    }
    return false;
  }
  return zip_->read(name, out, error);
}

bool EpubBook::parse(QString* error) {
  auto fail = [&](const QString& msg) {
    if (error) {
      *error = msg;
    }
    return false;
  };
  if (!parseContainer(error)) {
    return false;
  }
  QByteArray opf;
  if (!readEntry(opfPath_, &opf, error)) {
    return false;
  }
  if (!parseOpf(opf, error)) {
    return false;
  }
  if (spine_.isEmpty()) {
    return fail(QStringLiteral("ePub has an empty spine"));
  }

  // Table of contents: EPUB 3 nav document first, then the EPUB 2 NCX.
  for (const ManifestItem& m : std::as_const(manifest_)) {
    if (hasToken(m.properties, QStringLiteral("nav"))) {
      QByteArray data;
      if (readEntry(m.href, &data)) {
        parseNav(data, dirOf(m.href));
        if (!toc_.isEmpty()) {
          tocSource_ = TocSource::Nav;
          break;
        }
      }
    }
  }
  if (toc_.isEmpty()) {
    QString ncxHref;
    for (const ManifestItem& m : std::as_const(manifest_)) {
      if (!spineTocId_.isEmpty() && m.id == spineTocId_) {
        ncxHref = m.href;
        break;
      }
    }
    if (ncxHref.isEmpty()) {
      for (const ManifestItem& m : std::as_const(manifest_)) {
        if (m.mediaType == QLatin1String("application/x-dtbncx+xml")) {
          ncxHref = m.href;
          break;
        }
      }
    }
    if (!ncxHref.isEmpty()) {
      QByteArray data;
      if (readEntry(ncxHref, &data)) {
        parseNcx(data, dirOf(ncxHref));
        if (!toc_.isEmpty()) {
          tocSource_ = TocSource::Ncx;
        }
      }
    }
  }
  return true;
}

bool EpubBook::parseContainer(QString* error) {
  QByteArray data;
  QString readError;
  if (!zip_->read(QStringLiteral("META-INF/container.xml"), &data, &readError)) {
    if (error) {
      *error = zip_->contains(QStringLiteral("META-INF/container.xml"))
                   ? QStringLiteral("cannot read META-INF/container.xml: %1").arg(readError)
                   : QStringLiteral("not an ePub: META-INF/container.xml is missing");
    }
    return false;
  }
  QXmlStreamReader xml(data);
  QString fallback;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement() && xml.name() == QLatin1String("rootfile")) {
      const QString full = xml.attributes().value(QLatin1String("full-path")).toString();
      const QString type = xml.attributes().value(QLatin1String("media-type")).toString();
      if (full.isEmpty()) {
        continue;
      }
      if (type.isEmpty() || type == QLatin1String("application/oebps-package+xml")) {
        opfPath_ = resolveHref(QString(), full);
        break;
      }
      if (fallback.isEmpty()) {
        fallback = full;
      }
    }
  }
  if (opfPath_.isEmpty() && !fallback.isEmpty()) {
    opfPath_ = resolveHref(QString(), fallback);
  }
  if (opfPath_.isEmpty()) {
    if (error) {
      *error = xml.hasError()
                   ? QStringLiteral("bad container.xml: %1").arg(xml.errorString())
                   : QStringLiteral("container.xml names no package document");
    }
    return false;
  }
  return true;
}

bool EpubBook::parseOpf(const QByteArray& data, QString* error) {
  const QString baseDir = dirOf(opfPath_);
  QXmlStreamReader xml(data);
  HtmlEntityResolver resolver;
  xml.setEntityResolver(&resolver);

  QString uniqueId;
  QString coverMetaId;
  QString calibreSeries;
  std::optional<double> calibreIndex;
  struct Collection {
    QString id, name, type;
    std::optional<double> position;
  };
  struct Refinement {
    QString target, property, value;
  };
  QList<Collection> collections;
  QList<Refinement> refinements;
  QString firstIdentifier;
  QString matchedIdentifier;
  QStringList guideCoverHrefs;
  bool sawPackage = false;

  while (!xml.atEnd()) {
    xml.readNext();
    if (!xml.isStartElement()) {
      continue;
    }
    const QStringView name = xml.name();
    if (name == QLatin1String("package")) {
      sawPackage = true;
      version_ = xml.attributes().value(QLatin1String("version")).toString();
      uniqueId = xml.attributes().value(QLatin1String("unique-identifier")).toString();
    } else if (name == QLatin1String("metadata")) {
      // Walk the children of <metadata>.
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == QLatin1String("metadata")) {
          break;
        }
        if (!xml.isStartElement()) {
          continue;
        }
        const QStringView mn = xml.name();
        if (mn == QLatin1String("meta")) {
          const auto a = xml.attributes();
          const QString metaName = a.value(QLatin1String("name")).toString();
          const QString property = a.value(QLatin1String("property")).toString();
          if (metaName == QLatin1String("cover")) {
            coverMetaId = a.value(QLatin1String("content")).toString();
          } else if (metaName == QLatin1String("calibre:series")) {
            calibreSeries = cleanText(a.value(QLatin1String("content")).toString());
          } else if (metaName == QLatin1String("calibre:series_index")) {
            bool ok = false;
            const double v = a.value(QLatin1String("content")).toString().toDouble(&ok);
            if (ok) {
              calibreIndex = v;
            }
          } else if (!property.isEmpty()) {
            // EPUB 3: <meta property="belongs-to-collection" id="c1">Name</meta>, refined by
            // <meta refines="#c1" property="collection-type">series</meta> and "group-position".
            const QString id = a.value(QLatin1String("id")).toString();
            QString refines = a.value(QLatin1String("refines")).toString();
            if (refines.startsWith(QLatin1Char('#'))) {
              refines.remove(0, 1);
            }
            const QString value = cleanText(xml.readElementText(QXmlStreamReader::IncludeChildElements));
            if (property == QLatin1String("belongs-to-collection") && !value.isEmpty()) {
              collections.append({id, value, QString(), std::nullopt});
            } else if (property == QLatin1String("collection-type") || property == QLatin1String("group-position")) {
              refinements.append({refines, property, value});
            }
            continue;  // readElementText consumed the end tag
          }
          xml.skipCurrentElement();
          continue;
        }
        const QString idAttr = xml.attributes().value(QLatin1String("id")).toString();
        const QString text = cleanText(xml.readElementText(QXmlStreamReader::IncludeChildElements));
        if (text.isEmpty()) {
          continue;
        }
        if (mn == QLatin1String("title")) {
          if (metadata_.title.isEmpty()) {
            metadata_.title = text;
          }
        } else if (mn == QLatin1String("creator")) {
          if (!metadata_.authors.contains(text)) {
            metadata_.authors.append(text);
          }
        } else if (mn == QLatin1String("language")) {
          if (metadata_.language.isEmpty()) {
            metadata_.language = text;
          }
        } else if (mn == QLatin1String("publisher")) {
          if (metadata_.publisher.isEmpty()) {
            metadata_.publisher = text;
          }
        } else if (mn == QLatin1String("description")) {
          if (metadata_.description.isEmpty()) {
            metadata_.description = text.contains(QLatin1Char('<')) || text.contains(QLatin1Char('&'))
                                        ? htmlToText(text).simplified()
                                        : text;
          }
        } else if (mn == QLatin1String("date")) {
          if (metadata_.date.isEmpty()) {
            metadata_.date = text;
          }
        } else if (mn == QLatin1String("identifier")) {
          if (firstIdentifier.isEmpty()) {
            firstIdentifier = text;
          }
          if (matchedIdentifier.isEmpty() && !uniqueId.isEmpty() && idAttr == uniqueId) {
            matchedIdentifier = text;
          }
        }
      }
    } else if (name == QLatin1String("manifest")) {
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == QLatin1String("manifest")) {
          break;
        }
        if (xml.isStartElement() && xml.name() == QLatin1String("item")) {
          const auto a = xml.attributes();
          ManifestItem item;
          item.id = a.value(QLatin1String("id")).toString();
          item.href = resolveHref(baseDir, a.value(QLatin1String("href")).toString());
          item.mediaType = a.value(QLatin1String("media-type")).toString();
          item.properties = a.value(QLatin1String("properties")).toString();
          if (!item.id.isEmpty() && !item.href.isEmpty()) {
            manifest_.append(item);
          }
          xml.skipCurrentElement();
        }
      }
    } else if (name == QLatin1String("spine")) {
      spineTocId_ = xml.attributes().value(QLatin1String("toc")).toString();
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == QLatin1String("spine")) {
          break;
        }
        if (xml.isStartElement() && xml.name() == QLatin1String("itemref")) {
          const auto a = xml.attributes();
          SpineItem si;
          si.idref = a.value(QLatin1String("idref")).toString();
          si.linear = a.value(QLatin1String("linear")) != QLatin1String("no");
          spine_.append(si);
          xml.skipCurrentElement();
        }
      }
    } else if (name == QLatin1String("reference")) {
      if (xml.attributes().value(QLatin1String("type")) == QLatin1String("cover")) {
        guideCoverHrefs.append(resolveHref(baseDir, xml.attributes().value(QLatin1String("href")).toString()));
      }
    }
  }
  if (xml.hasError() && !sawPackage) {
    if (error) {
      *error = QStringLiteral("bad package document: %1").arg(xml.errorString());
    }
    return false;
  }
  if (!sawPackage) {
    if (error) {
      *error = QStringLiteral("package document has no <package> element");
    }
    return false;
  }
  metadata_.identifier = matchedIdentifier.isEmpty() ? firstIdentifier : matchedIdentifier;
  // Series: calibre's meta first, else the first EPUB 3 collection that is a series (or has no type).
  if (!calibreSeries.isEmpty()) {
    metadata_.series = calibreSeries;
    metadata_.seriesIndex = calibreIndex;
  } else {
    for (Collection& c : collections) {
      for (const Refinement& r : std::as_const(refinements)) {
        if (!c.id.isEmpty() && r.target == c.id) {
          if (r.property == QLatin1String("collection-type")) {
            c.type = r.value;
          } else {
            bool ok = false;
            const double v = r.value.toDouble(&ok);
            if (ok) {
              c.position = v;
            }
          }
        }
      }
    }
    for (const Collection& c : std::as_const(collections)) {
      if (c.type.isEmpty() || c.type == QLatin1String("series")) {
        metadata_.series = c.name;
        metadata_.seriesIndex = c.position;
        break;
      }
    }
  }

  // Resolve spine idrefs against the manifest; drop dangling ones.
  QList<SpineItem> resolved;
  for (SpineItem si : std::as_const(spine_)) {
    for (const ManifestItem& m : std::as_const(manifest_)) {
      if (m.id == si.idref) {
        si.href = m.href;
        si.mediaType = m.mediaType;
        resolved.append(si);
        break;
      }
    }
  }
  spine_ = resolved;
  findCover(coverMetaId);
  if (coverHref_.isEmpty()) {
    for (const QString& g : std::as_const(guideCoverHrefs)) {
      const QString path = g.left(g.indexOf(QLatin1Char('#')) < 0 ? g.size() : g.indexOf(QLatin1Char('#')));
      for (const ManifestItem& m : std::as_const(manifest_)) {
        if (m.href == path && m.mediaType.startsWith(QLatin1String("image/"))) {
          coverHref_ = m.href;
          coverMediaType_ = m.mediaType;
        }
      }
      if (!coverHref_.isEmpty()) {
        break;
      }
    }
  }
  return true;
}

void EpubBook::findCover(const QString& coverMetaId) {
  auto isImage = [](const ManifestItem& m) { return m.mediaType.startsWith(QLatin1String("image/")); };
  // EPUB 3: manifest item with properties="cover-image".
  for (const ManifestItem& m : std::as_const(manifest_)) {
    if (hasToken(m.properties, QStringLiteral("cover-image"))) {
      coverHref_ = m.href;
      coverMediaType_ = m.mediaType;
      return;
    }
  }
  // EPUB 2: <meta name="cover" content="manifest-id"/>.
  if (!coverMetaId.isEmpty()) {
    for (const ManifestItem& m : std::as_const(manifest_)) {
      if (m.id == coverMetaId && isImage(m)) {
        coverHref_ = m.href;
        coverMediaType_ = m.mediaType;
        return;
      }
    }
  }
  // Common convention: an image item whose id is "cover" / "cover-image".
  for (const ManifestItem& m : std::as_const(manifest_)) {
    const QString id = m.id.toLower();
    if ((id == QLatin1String("cover") || id == QLatin1String("cover-image") ||
         id == QLatin1String("coverimage")) && isImage(m)) {
      coverHref_ = m.href;
      coverMediaType_ = m.mediaType;
      return;
    }
  }
}

QByteArray EpubBook::coverData() const {
  if (coverHref_.isEmpty()) {
    return {};
  }
  QByteArray data;
  if (!readEntry(coverHref_, &data)) {
    return {};
  }
  return data;
}

void EpubBook::parseNav(const QByteArray& data, const QString& baseDir) {
  struct Candidate {
    QList<TocEntry> entries;
    bool isToc = false;
    bool typed = false;  // has an epub:type (toc, landmarks, page-list, ...)
  };
  QList<Candidate> navs;
  QXmlStreamReader xml(data);
  HtmlEntityResolver resolver;
  xml.setEntityResolver(&resolver);

  while (!xml.atEnd()) {
    xml.readNext();
    if (!(xml.isStartElement() && xml.name() == QLatin1String("nav"))) {
      continue;
    }
    Candidate cand;
    for (const QXmlStreamAttribute& a : xml.attributes()) {
      if (a.name() == QLatin1String("type") &&
          (a.namespaceUri() == QLatin1String(kOpsNs) || a.qualifiedName() == QLatin1String("epub:type"))) {
        cand.isToc = hasToken(a.value().toString(), QStringLiteral("toc"));
        cand.typed = !a.value().trimmed().isEmpty();
      }
    }
    int olDepth = 0;
    int navDepth = 1;
    while (!xml.atEnd() && navDepth > 0) {
      xml.readNext();
      if (xml.isStartElement()) {
        const QStringView n = xml.name();
        if (n == QLatin1String("nav")) {
          ++navDepth;
        } else if (n == QLatin1String("ol") || n == QLatin1String("ul")) {
          ++olDepth;
        } else if (n == QLatin1String("a")) {
          const QString href = xml.attributes().value(QLatin1String("href")).toString();
          const QString title = cleanText(xml.readElementText(QXmlStreamReader::IncludeChildElements));
          if (!href.isEmpty() && !title.isEmpty()) {
            TocEntry e;
            e.title = title;
            e.href = resolveHref(baseDir, href);
            e.level = qMax(0, olDepth - 1);
            cand.entries.append(e);
          }
        }
      } else if (xml.isEndElement()) {
        const QStringView n = xml.name();
        if (n == QLatin1String("nav")) {
          --navDepth;
        } else if (n == QLatin1String("ol") || n == QLatin1String("ul")) {
          --olDepth;
        }
      }
    }
    navs.append(cand);
  }
  for (const Candidate& c : std::as_const(navs)) {
    if (c.isToc && !c.entries.isEmpty()) {
      toc_ = c.entries;
      return;
    }
  }
  // No nav typed "toc": use the first non-empty untyped one. Navs with another epub:type
  // (landmarks, page-list, loi, ...) are not a table of contents; using a landmarks list as
  // the TOC would also hide a perfectly good NCX fallback.
  for (const Candidate& c : std::as_const(navs)) {
    if (!c.typed && !c.entries.isEmpty()) {
      toc_ = c.entries;
      return;
    }
  }
}

void EpubBook::parseNcx(const QByteArray& data, const QString& baseDir) {
  QXmlStreamReader xml(data);
  HtmlEntityResolver resolver;
  xml.setEntityResolver(&resolver);
  QList<TocEntry> entries;
  QList<qsizetype> stack;  // indices into entries for the open navPoints
  bool inNavMap = false;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QStringView n = xml.name();
      if (n == QLatin1String("navMap")) {
        inNavMap = true;
      } else if (inNavMap && n == QLatin1String("navPoint")) {
        TocEntry e;
        e.level = static_cast<int>(stack.size());
        entries.append(e);
        stack.append(entries.size() - 1);
      } else if (inNavMap && n == QLatin1String("text") && !stack.isEmpty()) {
        const QString t = cleanText(xml.readElementText(QXmlStreamReader::IncludeChildElements));
        TocEntry& e = entries[stack.last()];
        if (e.title.isEmpty()) {
          e.title = t;
        }
      } else if (inNavMap && n == QLatin1String("content") && !stack.isEmpty()) {
        TocEntry& e = entries[stack.last()];
        if (e.href.isEmpty()) {
          e.href = resolveHref(baseDir, xml.attributes().value(QLatin1String("src")).toString());
        }
      }
    } else if (xml.isEndElement()) {
      const QStringView n = xml.name();
      if (n == QLatin1String("navPoint") && !stack.isEmpty()) {
        stack.removeLast();
      } else if (n == QLatin1String("navMap")) {
        break;  // pageList / navList come after; not part of the TOC
      }
    }
  }
  for (const TocEntry& e : std::as_const(entries)) {
    if (!e.href.isEmpty() && !e.title.isEmpty()) {
      toc_.append(e);
    }
  }
}

QString EpubBook::chapterText(int spineIndex) const {
  if (spineIndex < 0 || spineIndex >= spine_.size()) {
    return {};
  }
  const SpineItem& si = spine_.at(spineIndex);
  const QString type = si.mediaType.toLower();
  if (!type.isEmpty() && type != QLatin1String("application/xhtml+xml") &&
      type != QLatin1String("text/html") && type != QLatin1String("application/xml") &&
      type != QLatin1String("text/xml")) {
    return {};
  }
  QByteArray data;
  if (!readEntry(si.href, &data)) {
    return {};
  }
  return htmlToText(data);
}

int EpubBook::spineIndexForHref(const QString& href) const {
  const qsizetype hash = href.indexOf(QLatin1Char('#'));
  const QString path = hash < 0 ? href : href.left(hash);
  for (qsizetype i = 0; i < spine_.size(); ++i) {
    if (spine_.at(i).href == path) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

}  // namespace zreader
