#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

namespace zreader {

// Read-only wrapper over a libzip archive. Opens the file with ZIP_RDONLY, so it
// can never modify the source (important for ePubs on the NAS).
class ZipArchive {
 public:
  ~ZipArchive();
  ZipArchive(ZipArchive&&) noexcept;
  ZipArchive& operator=(ZipArchive&&) noexcept;
  ZipArchive(const ZipArchive&) = delete;
  ZipArchive& operator=(const ZipArchive&) = delete;

  // Returns nullptr and fills *error when the file is missing or not a zip.
  static std::unique_ptr<ZipArchive> open(const QString& path, QString* error = nullptr);

  bool contains(const QString& name) const;
  // All entry names (files only, directories skipped), in archive order.
  QStringList entryNames() const;
  // Reads one entry fully. Returns false (and fills *error) if it is missing or
  // unreadable. Entries larger than maxBytes are refused (zip-bomb guard).
  bool read(const QString& name, QByteArray* out, QString* error = nullptr,
            qint64 maxBytes = 512LL * 1024 * 1024) const;

 private:
  struct Impl;
  explicit ZipArchive(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> d_;
};

}  // namespace zreader
