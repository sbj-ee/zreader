#include "Version.hpp"

#include <QtTest>

class TstVersion : public QObject {
  Q_OBJECT
 private slots:
  void versionLooksLikeSemver() {
    const QStringList parts = zreader::versionString().split('.');
    QCOMPARE(parts.size(), 3);
    for (const QString& p : parts) {
      bool ok = false;
      p.toInt(&ok);
      QVERIFY(ok);
    }
  }
};

QTEST_GUILESS_MAIN(TstVersion)
#include "tst_version.moc"
