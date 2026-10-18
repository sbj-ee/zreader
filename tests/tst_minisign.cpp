// Minisign verification (core/Minisign.cpp): real `minisign` output, signatures made at run time, and the ways a
// signature, a key or the file can be wrong. No display needed.
#include "Minisign.hpp"
#include "MinisignTestSigner.hpp"

#include <QFile>
#include <QtTest>

using namespace zreader;

namespace {
QByteArray readData(const QString& name) {
  QFile f(QStringLiteral(ZREADER_TEST_DATA_DIR "/minisign/") + name);
  return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
}  // namespace

class TstMinisign : public QObject {
  Q_OBJECT
 private slots:
  void fixturesExist() {
    QVERIFY(!readData("SHA256SUMS").isEmpty());
    QVERIFY(!readData("test.pub").isEmpty());
  }

  void realMinisignSignatureVerifies() {
    QString err;
    const auto key = MinisignPublicKey::parse(QString::fromUtf8(readData("test.pub")), &err);
    QVERIFY2(key.has_value(), qPrintable(err));
    QCOMPARE(key->keyIdHex(), QStringLiteral("11E11E5F4B428A45"));
    const MinisignResult r = verifyMinisign(readData("SHA256SUMS"), readData("SHA256SUMS.minisig"), *key);
    QVERIFY2(r.ok, qPrintable(r.error));
    QCOMPARE(r.trustedComment, QStringLiteral("timestamp:0 file:SHA256SUMS hashed"));
  }

  void realLegacySignatureVerifies() {
    const auto key = MinisignPublicKey::parse(QString::fromUtf8(readData("test.pub")));
    QVERIFY(key.has_value());
    const MinisignResult r = verifyMinisign(readData("SHA256SUMS.legacy"), readData("SHA256SUMS.legacy.minisig"), *key);
    QVERIFY2(r.ok, qPrintable(r.error));
    QCOMPARE(r.trustedComment, QStringLiteral("legacy test"));
  }

  void keyAsBareBase64LineParses() {
    const auto key = MinisignPublicKey::parse(QStringLiteral("RWRFikJLXx7hERgkV0yAnzIXyBKfYFh8EPIuOArtIBUyNrBXbn6b/xIa"));
    QVERIFY(key.has_value());
  }

  void badKeysAreRejected_data() {
    QTest::addColumn<QString>("text");
    QTest::newRow("empty") << QString();
    QTest::newRow("text") << QStringLiteral("not a key");
    QTest::newRow("short") << QStringLiteral("RWRFikJL");
    QTest::newRow("wrong magic") << QString::fromLatin1(QByteArray(42, 'x').toBase64());
    QTest::newRow("comment only") << QStringLiteral("untrusted comment: nothing here\n");
  }
  void badKeysAreRejected() {
    QFETCH(QString, text);
    QString err;
    QVERIFY(!MinisignPublicKey::parse(text, &err).has_value());
    QVERIFY(!err.isEmpty());
  }

  void signaturesMadeAtRunTimeVerify() {
    const MinisignTestKey k;
    const auto key = MinisignPublicKey::parse(k.publicKeyBase64());
    QVERIFY(key.has_value());
    const QByteArray sums = readData("SHA256SUMS");
    QVERIFY(verifyMinisign(sums, k.sign(sums), *key).ok);
    QVERIFY(verifyMinisign(sums, k.sign(sums, "legacy", false), *key).ok);
    QVERIFY(verifyMinisign(QByteArray(), k.sign(QByteArray()), *key).ok);  // empty message
    QVERIFY(verifyMinisign(QByteArray(100000, 'z'), k.sign(QByteArray(100000, 'z')), *key).ok);
    const QByteArray crlf = k.sign(sums).replace("\n", "\r\n");  // a signature file that went through a Windows editor
    QVERIFY(verifyMinisign(sums, crlf, *key).ok);
  }

  void aChangedFileFails() {
    const MinisignTestKey k;
    const auto key = *MinisignPublicKey::parse(k.publicKeyBase64());
    QByteArray sums = readData("SHA256SUMS");
    const QByteArray sig = k.sign(sums);
    sums[10] = sums.at(10) == 'a' ? 'b' : 'a';
    const MinisignResult r = verifyMinisign(sums, sig, key);
    QVERIFY(!r.ok);
    QVERIFY(r.error.contains(QStringLiteral("does not match")));
  }

  void aDifferentKeyFails() {
    const MinisignTestKey signer;
    const MinisignTestKey other;
    const auto key = *MinisignPublicKey::parse(other.publicKeyBase64());
    const QByteArray sums = readData("SHA256SUMS");
    QVERIFY(verifyMinisign(sums, signer.sign(sums), key).error.contains(QStringLiteral("different key")));
    // Same key id, different key: the maths fails.
    MinisignTestKey impostor;
    std::memcpy(impostor.keyId, signer.keyId, 8);
    const auto signerKey = *MinisignPublicKey::parse(signer.publicKeyBase64());
    const MinisignResult r = verifyMinisign(sums, impostor.sign(sums), signerKey);
    QVERIFY(!r.ok);
    QVERIFY(r.error.contains(QStringLiteral("does not match")));
  }

  void anAlteredTrustedCommentFails() {
    const MinisignTestKey k;
    const auto key = *MinisignPublicKey::parse(k.publicKeyBase64());
    const QByteArray sums = readData("SHA256SUMS");
    QByteArray sig = k.sign(sums, "timestamp:1 file:SHA256SUMS hashed");
    sig.replace("timestamp:1", "timestamp:2");
    const MinisignResult r = verifyMinisign(sums, sig, key);
    QVERIFY(!r.ok);
    QVERIFY(r.error.contains(QStringLiteral("trusted comment")));
  }

  void malformedSignatureFilesFail_data() {
    QTest::addColumn<QByteArray>("file");
    const MinisignTestKey k;
    const QByteArray good = k.sign(readData("SHA256SUMS"));
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("three lines") << good.left(good.lastIndexOf("\ntrusted comment") + 1);
    QTest::newRow("no untrusted comment") << good.mid(good.indexOf('\n') + 1);
    QTest::newRow("garbage") << QByteArray("a\nb\nc\nd\n");
    QByteArray badBase64 = good;
    badBase64.replace(good.split('\n').at(1), QByteArray("!!!!"));
    QTest::newRow("bad base64") << badBase64;
  }
  void malformedSignatureFilesFail() {
    QFETCH(QByteArray, file);
    const MinisignTestKey k;
    const auto key = *MinisignPublicKey::parse(k.publicKeyBase64());
    QVERIFY(!verifyMinisign(readData("SHA256SUMS"), file, key).ok);
  }

  // TweetNaCl alone would accept S + L; the verifier must not (minisign and libsodium refuse it).
  void aNonCanonicalScalarIsRefused() {
    const MinisignTestKey k;
    const auto key = *MinisignPublicKey::parse(k.publicKeyBase64());
    const QByteArray sums = readData("SHA256SUMS");
    QByteArray file = k.sign(sums, "t", false);
    QList<QByteArray> lines = file.split('\n');
    QByteArray raw = QByteArray::fromBase64(lines.at(1));
    QByteArray s = raw.mid(2 + 8 + 32, 32);  // sig = R (32) | S (32)
    // S' = S + L (little endian)
    static const unsigned char kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                         0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                                         0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};
    int carry = 0;
    for (int i = 0; i < 32; ++i) {
      const int v = static_cast<unsigned char>(s.at(i)) + kL[i] + carry;
      s[i] = static_cast<char>(v & 0xff);
      carry = v >> 8;
    }
    raw.replace(2 + 8 + 32, 32, s);
    lines[1] = raw.toBase64();
    // The global signature would no longer match either way; only the S check is under test here, so confirm the
    // modified file fails at the first (file) signature.
    const MinisignResult r = verifyMinisign(sums, lines.join('\n'), key);
    QVERIFY(!r.ok);
    QVERIFY(r.error.contains(QStringLiteral("does not match")));
  }
};

QTEST_GUILESS_MAIN(TstMinisign)
#include "tst_minisign.moc"
