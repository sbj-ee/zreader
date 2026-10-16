// The version/commit label: the pure formatting helpers (dirty, tarball, bad input) and this build's baked-in value.
// The CMake side that produces the value is covered by build_info_script.cmake (ctest: buildinfo_script).
#include "BuildInfo.hpp"
#include "Version.hpp"

#include <QRegularExpression>
#include <QtTest>

using namespace zreader;

class TstBuildInfo : public QObject {
  Q_OBJECT
 private slots:
  void normalizeShortensAndLowercases_data() {
    QTest::addColumn<QString>("raw");
    QTest::addColumn<QString>("expected");
    QTest::newRow("short") << "abc1234" << "abc1234";
    QTest::newRow("full sha") << "0123456789ABCDEF0123456789abcdef01234567" << "0123456";
    QTest::newRow("eight") << "abc12345" << "abc1234";
    QTest::newRow("dirty") << "abc1234-dirty" << "abc1234-dirty";
    QTest::newRow("long dirty") << "ABC1234def-dirty" << "abc1234-dirty";
    QTest::newRow("spaces and newline") << "  abc1234\n" << "abc1234";
    QTest::newRow("tarball") << "tarball" << "tarball";
    QTest::newRow("TARBALL") << "Tarball" << "tarball";
    QTest::newRow("empty") << "" << "tarball";
    QTest::newRow("too short") << "abc123" << "tarball";
    QTest::newRow("too long") << QString(41, QLatin1Char('a')) << "tarball";
    QTest::newRow("not hex") << "abcdefg" << "tarball";
    QTest::newRow("unexpanded export-subst") << "$Format:%h$" << "tarball";
    QTest::newRow("unknown suffix") << "abc1234-wip" << "tarball";
  }
  void normalizeShortensAndLowercases() {
    QFETCH(QString, raw);
    QFETCH(QString, expected);
    QCOMPARE(normalizeCommitLabel(raw), expected);
    QVERIFY(isValidCommitLabel(normalizeCommitLabel(raw)));
  }

  void validLabels() {
    QVERIFY(isValidCommitLabel("abc1234"));
    QVERIFY(isValidCommitLabel("abc1234-dirty"));
    QVERIFY(isValidCommitLabel("tarball"));
    QVERIFY(!isValidCommitLabel(""));
    QVERIFY(!isValidCommitLabel("ABC1234"));
    QVERIFY(!isValidCommitLabel("abc12345"));
    QVERIFY(!isValidCommitLabel("abc1234-DIRTY"));
    QVERIFY(!isValidCommitLabel("tarball-dirty"));
  }

  void versionLabel() {
    QCOMPARE(formatVersionLabel("0.1.0", "abc1234"), QString("0.1.0 (abc1234)"));
    QCOMPARE(formatVersionLabel("0.1.0", "abc1234-dirty"), QString("0.1.0 (abc1234-dirty)"));
    QCOMPARE(formatVersionLabel("0.1.0", "tarball"), QString("0.1.0 (tarball)"));
    QCOMPARE(formatVersionLabel("1.2.3", "garbage"), QString("1.2.3 (tarball)"));
  }

  void windowTitle() {
    QCOMPARE(formatWindowTitle("0.1.0", "abc1234"), QString("zreader 0.1.0 (abc1234)"));
    QCOMPARE(formatWindowTitle("0.1.0", "abc1234-dirty"), QString("zreader 0.1.0 (abc1234-dirty)"));
    QCOMPARE(formatWindowTitle("0.1.0", "tarball"), QString("zreader 0.1.0 (tarball)"));
    QCOMPARE(formatWindowTitle("0.1.0", "abc1234", "Moby-Dick"), QString("Moby-Dick — zreader 0.1.0 (abc1234)"));
    QCOMPARE(formatWindowTitle("0.1.0", "tarball", ""), QString("zreader 0.1.0 (tarball)"));
  }

  void thisBuild() {
    QVERIFY2(isValidCommitLabel(buildCommitLabel()), qPrintable(buildCommitLabel()));
    QCOMPARE(buildVersionLabel(), QString("%1 (%2)").arg(versionString(), buildCommitLabel()));
    static const QRegularExpression re(QStringLiteral("^zreader \\d+\\.\\d+\\.\\d+ \\(([0-9a-f]{7}|[0-9a-f]{7}-dirty|tarball)\\)$"));
    QVERIFY2(re.match(buildWindowTitle()).hasMatch(), qPrintable(buildWindowTitle()));
    QVERIFY(buildWindowTitle("A Book").startsWith(QStringLiteral("A Book — zreader ")));
  }
};

QTEST_GUILESS_MAIN(TstBuildInfo)
#include "tst_buildinfo.moc"
