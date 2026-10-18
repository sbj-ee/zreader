// The public key that release SHA256SUMS files are signed with (minisign). Not secret. The app installs an update only
// if SHA256SUMS.minisig verifies against this key.
//
// PLACEHOLDER: no release key has been chosen yet, so this is empty and the app refuses to install any update
// ("This build has no update-signing key"). To set it up, see docs/RELEASING.md, "Signing key": Stephen generates the
// key pair on his own machine (`minisign -G`) and puts the second line of the .pub file (it starts with "RW") here.
// The secret key is never put in the repository, the app or a build machine.
#include "Update.hpp"

namespace zreader {

namespace {
constexpr char kUpdateSigningPublicKey[] = "";  // <release public key>, see docs/RELEASING.md

QString& testKey() {
  static QString k;
  return k;
}
}  // namespace

QString updateSigningPublicKey() {
  if (!testKey().isEmpty()) {
    return testKey();
  }
  return QString::fromLatin1(kUpdateSigningPublicKey);
}

void setUpdateSigningPublicKeyForTests(const QString& base64) {
  testKey() = base64;
}

}  // namespace zreader
