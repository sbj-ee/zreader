// The public key that release SHA256SUMS files are signed with (minisign). Not secret. The app installs an update only
// if SHA256SUMS.minisig verifies against this key.
//
// Key ID E6FF6C6C95786F70 ("zreader release key", generated 2026-10-25, 0.3.1). The secret key and its password stay
// on the owner's machine (~/.minisign/zreader-release.key); they are never put in the repository or the app. See
// docs/RELEASING.md, "Signing key", for how to sign a release and how to rotate the key.
#include "Update.hpp"

namespace zreader {

namespace {
constexpr char kUpdateSigningPublicKey[] = "RWRwb3iVbGz/5m5UK9x+0Ny1t9cjMc1coYpXAExDuyMwkoVIb09Ixouz";

struct TestOverride {
  bool active = false;
  QString key;
};

TestOverride& testOverride() {
  static TestOverride o;
  return o;
}
}  // namespace

QString updateSigningPublicKey() {
  if (testOverride().active) {
    return testOverride().key;
  }
  return QString::fromLatin1(kUpdateSigningPublicKey);
}

QString builtInUpdateSigningPublicKey() {
  return QString::fromLatin1(kUpdateSigningPublicKey);
}

void setUpdateSigningPublicKeyForTests(const QString& base64) {
  testOverride().active = true;
  testOverride().key = base64;
}

void resetUpdateSigningPublicKeyForTests() {
  testOverride() = TestOverride{};
}

}  // namespace zreader
