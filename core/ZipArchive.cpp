#include "ZipArchive.hpp"

#include <zip.h>

namespace zreader {

struct ZipArchive::Impl {
  zip_t* zip = nullptr;
  ~Impl() {
    if (zip) {
      zip_discard(zip);  // read-only: nothing to write back
    }
  }
};

ZipArchive::ZipArchive(std::unique_ptr<Impl> impl) : d_(std::move(impl)) {}
ZipArchive::~ZipArchive() = default;
ZipArchive::ZipArchive(ZipArchive&&) noexcept = default;
ZipArchive& ZipArchive::operator=(ZipArchive&&) noexcept = default;

std::unique_ptr<ZipArchive> ZipArchive::open(const QString& path, QString* error) {
  int err = 0;
  zip_t* z = zip_open(path.toUtf8().constData(), ZIP_RDONLY, &err);
  if (!z) {
    if (error) {
      zip_error_t ze;
      zip_error_init_with_code(&ze, err);
      *error = QStringLiteral("cannot open %1 as a zip archive: %2")
                   .arg(path, QString::fromUtf8(zip_error_strerror(&ze)));
      zip_error_fini(&ze);
    }
    return nullptr;
  }
  auto impl = std::make_unique<Impl>();
  impl->zip = z;
  return std::unique_ptr<ZipArchive>(new ZipArchive(std::move(impl)));
}

bool ZipArchive::contains(const QString& name) const {
  return zip_name_locate(d_->zip, name.toUtf8().constData(), ZIP_FL_ENC_UTF_8) >= 0;
}

QStringList ZipArchive::entryNames() const {
  QStringList names;
  const zip_int64_t n = zip_get_num_entries(d_->zip, 0);
  for (zip_int64_t i = 0; i < n; ++i) {
    const char* nm = zip_get_name(d_->zip, static_cast<zip_uint64_t>(i), ZIP_FL_ENC_GUESS);
    if (!nm) {
      continue;
    }
    const QString s = QString::fromUtf8(nm);
    if (!s.endsWith(QLatin1Char('/'))) {
      names.append(s);
    }
  }
  return names;
}

bool ZipArchive::read(const QString& name, QByteArray* out, QString* error,
                      qint64 maxBytes) const {
  auto fail = [&](const QString& msg) {
    if (error) {
      *error = msg;
    }
    return false;
  };
  const QByteArray nameUtf8 = name.toUtf8();
  zip_stat_t st;
  zip_stat_init(&st);
  if (zip_stat(d_->zip, nameUtf8.constData(), ZIP_FL_ENC_UTF_8, &st) != 0) {
    return fail(QStringLiteral("zip entry not found: %1").arg(name));
  }
  if ((st.valid & ZIP_STAT_SIZE) && static_cast<qint64>(st.size) > maxBytes) {
    return fail(QStringLiteral("zip entry too large: %1").arg(name));
  }
  if ((st.valid & ZIP_STAT_ENCRYPTION_METHOD) && st.encryption_method != ZIP_EM_NONE) {
    return fail(QStringLiteral("zip entry is password-protected (encrypted): %1").arg(name));
  }
  zip_file_t* f = zip_fopen(d_->zip, nameUtf8.constData(), ZIP_FL_ENC_UTF_8);
  if (!f) {
    return fail(QStringLiteral("cannot open zip entry: %1 (%2)")
                    .arg(name, QString::fromUtf8(zip_strerror(d_->zip))));
  }
  QByteArray data;
  data.resize(static_cast<qsizetype>(st.size));
  qint64 total = 0;
  while (total < static_cast<qint64>(st.size)) {
    const zip_int64_t n = zip_fread(f, data.data() + total,
                                    static_cast<zip_uint64_t>(static_cast<qint64>(st.size) - total));
    if (n < 0) {
      zip_fclose(f);
      return fail(QStringLiteral("read error in zip entry: %1").arg(name));
    }
    if (n == 0) {
      break;
    }
    total += n;
  }
  zip_fclose(f);
  if (total != static_cast<qint64>(st.size)) {
    return fail(QStringLiteral("truncated zip entry: %1").arg(name));
  }
  *out = std::move(data);
  return true;
}

}  // namespace zreader
