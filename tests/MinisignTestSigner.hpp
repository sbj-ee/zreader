#pragma once
// Test-only minisign signer, so tests can sign fixtures with a key pair generated at run time (TweetNaCl, the same
// code the app verifies with). The app itself only verifies and never holds a secret key.
#include <QByteArray>
#include <QCryptographicHash>
#include <QString>

#include <cstdlib>
#include <cstring>

extern "C" {
#include "tweetnacl.h"
void randombytes(unsigned char* buffer, unsigned long long length);  // core/Randombytes.cpp
}

struct MinisignTestKey {
  unsigned char pk[32];
  unsigned char sk[64];
  unsigned char keyId[8];

  MinisignTestKey() {
    crypto_sign_keypair(pk, sk);
    randombytes(keyId, sizeof keyId);
  }
  ~MinisignTestKey() { std::memset(sk, 0, sizeof sk); }

  QString publicKeyBase64() const {
    QByteArray b("Ed");
    b += QByteArray(reinterpret_cast<const char*>(keyId), 8);
    b += QByteArray(reinterpret_cast<const char*>(pk), 32);
    return QString::fromLatin1(b.toBase64());
  }

  // The 64-byte detached signature of `message`.
  static QByteArray detached(const unsigned char* secret, const QByteArray& message) {
    QByteArray sm(message.size() + 64, '\0');
    unsigned long long smlen = 0;
    crypto_sign(reinterpret_cast<unsigned char*>(sm.data()), &smlen, reinterpret_cast<const unsigned char*>(message.constData()),
                static_cast<unsigned long long>(message.size()), secret);
    return sm.left(64);
  }

  QByteArray sign(const QByteArray& message, const QByteArray& trusted = "timestamp:0 file:SHA256SUMS hashed",
                  bool prehash = true) const {
    const QByteArray sig = detached(sk, prehash ? QCryptographicHash::hash(message, QCryptographicHash::Blake2b_512) : message);
    QByteArray line(prehash ? "ED" : "Ed");
    line += QByteArray(reinterpret_cast<const char*>(keyId), 8);
    line += sig;
    const QByteArray global = detached(sk, sig + trusted);
    return "untrusted comment: signature from minisign secret key\n" + line.toBase64() + "\ntrusted comment: " + trusted +
           "\n" + global.toBase64() + "\n";
  }
};
