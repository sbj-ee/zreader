#include "Minisign.hpp"

#include <QCryptographicHash>
#include <QList>

#include <cstring>

extern "C" {
#include "tweetnacl.h"
}

namespace zreader {

namespace {

constexpr int kSigBytes = 64;
constexpr int kKeyBytes = 32;

QByteArray decodeBase64Strict(const QByteArray& text) {
  const auto r = QByteArray::fromBase64Encoding(text.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
  return r ? r.decoded : QByteArray();
}

// True when the scalar half S of an Ed25519 signature (32 bytes, little endian) is below the group order
// L = 2^252 + 27742317777372353535851937790883648493. TweetNaCl does not check this, so a signature with S + L would
// also pass; a strict verifier (libsodium, minisign) refuses it and so do we.
bool scalarBelowOrder(const unsigned char* s) {
  static const unsigned char kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                       0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                                       0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};
  for (int i = 31; i >= 0; --i) {
    if (s[i] != kL[i]) {
      return s[i] < kL[i];
    }
  }
  return false;  // equal to L
}

// Detached Ed25519 verification through TweetNaCl's combined-message API.
bool verifyDetached(const unsigned char* sig, const QByteArray& message, const unsigned char* publicKey) {
  if (!scalarBelowOrder(sig + 32)) {
    return false;
  }
  QByteArray signedMessage(reinterpret_cast<const char*>(sig), kSigBytes);
  signedMessage += message;
  QByteArray opened(signedMessage.size(), '\0');
  unsigned long long openedLength = 0;
  return crypto_sign_open(reinterpret_cast<unsigned char*>(opened.data()), &openedLength,
                          reinterpret_cast<const unsigned char*>(signedMessage.constData()),
                          static_cast<unsigned long long>(signedMessage.size()), publicKey) == 0;
}

}  // namespace

std::optional<MinisignPublicKey> MinisignPublicKey::parse(const QString& text, QString* error) {
  auto fail = [error](const QString& why) -> std::optional<MinisignPublicKey> {
    if (error) {
      *error = why;
    }
    return std::nullopt;
  };
  QByteArray b64;
  for (const QByteArray& raw : text.toUtf8().split('\n')) {
    const QByteArray line = raw.trimmed();
    if (line.isEmpty() || line.startsWith("untrusted comment:")) {
      continue;
    }
    b64 = line;
    break;
  }
  const QByteArray bin = decodeBase64Strict(b64);
  if (bin.size() != 42 || bin.at(0) != 'E' || bin.at(1) != 'd') {
    return fail(QStringLiteral("not a minisign Ed25519 public key"));
  }
  MinisignPublicKey k;
  std::memcpy(k.keyId.data(), bin.constData() + 2, 8);
  std::memcpy(k.key.data(), bin.constData() + 10, kKeyBytes);
  return k;
}

QString MinisignPublicKey::keyIdHex() const {
  QString s;
  for (int i = 7; i >= 0; --i) {
    s += QStringLiteral("%1").arg(keyId[static_cast<std::size_t>(i)], 2, 16, QLatin1Char('0')).toUpper();
  }
  return s;
}

MinisignResult verifyMinisign(const QByteArray& message, const QByteArray& signatureFile, const MinisignPublicKey& key) {
  MinisignResult r;
  QList<QByteArray> lines = signatureFile.split('\n');
  for (QByteArray& l : lines) {
    if (l.endsWith('\r')) {
      l.chop(1);
    }
  }
  while (!lines.isEmpty() && lines.back().isEmpty()) {
    lines.removeLast();
  }
  static const QByteArray kTrusted("trusted comment: ");
  if (lines.size() != 4 || !lines.at(0).startsWith("untrusted comment:") || !lines.at(2).startsWith(kTrusted)) {
    r.error = QStringLiteral("the signature file is not in minisign format");
    return r;
  }
  const QByteArray sig = decodeBase64Strict(lines.at(1));
  if (sig.size() != 74 || sig.at(0) != 'E' || (sig.at(1) != 'D' && sig.at(1) != 'd')) {
    r.error = QStringLiteral("the signature file is not in minisign format");
    return r;
  }
  if (std::memcmp(sig.constData() + 2, key.keyId.data(), 8) != 0) {
    r.error = QStringLiteral("the signature was made with a different key");
    return r;
  }
  const auto* sigBytes = reinterpret_cast<const unsigned char*>(sig.constData() + 10);
  bool good;
  if (sig.at(1) == 'D') {
    good = verifyDetached(sigBytes, QCryptographicHash::hash(message, QCryptographicHash::Blake2b_512), key.key.data());
  } else {
    good = verifyDetached(sigBytes, message, key.key.data());
  }
  if (!good) {
    r.error = QStringLiteral("the signature does not match the file");
    return r;
  }
  const QByteArray trusted = lines.at(2).mid(kTrusted.size());
  const QByteArray global = decodeBase64Strict(lines.at(3));
  if (global.size() != kSigBytes) {
    r.error = QStringLiteral("the signature file is not in minisign format");
    return r;
  }
  const QByteArray signedPart = QByteArray(reinterpret_cast<const char*>(sigBytes), kSigBytes) + trusted;
  if (!verifyDetached(reinterpret_cast<const unsigned char*>(global.constData()), signedPart, key.key.data())) {
    r.error = QStringLiteral("the signature's trusted comment was altered");
    return r;
  }
  r.ok = true;
  r.trustedComment = QString::fromUtf8(trusted);
  return r;
}

}  // namespace zreader
