#include "PdfSpeech.hpp"

#include <QTest>

using namespace zreader;

namespace {

struct Line {
  const char* text;
  double top;
};

PdfSpeechPage page(const QList<Line>& lines) {
  PdfSpeechPage out;
  for (const Line& line : lines) {
    if (!out.text.isEmpty()) {
      out.text += u'\n';
    }
    const qsizetype start = out.text.size();
    out.text += QString::fromUtf8(line.text);
    out.lines.append({start, out.text.size(), line.top, line.top + 0.015});
  }
  return out;
}

QStringList spoken(const PdfSpeechPage& p, const QList<PdfSpeechPage>& neighbours = {}) {
  QStringList out;
  for (const Sentence& s : splitPdfPage(p, neighbours)) {
    out << s.spoken;
  }
  return out;
}

const char* const kLong = "The quick brown fox jumps over the lazy dog and keeps on running far";

}  // namespace

class TstPdfSpeech : public QObject {
  Q_OBJECT
 private slots:
  void leavesOutPageNumbers_data() {
    QTest::addColumn<QString>("number");
    for (const char* n : {"1", "27", "xiv", "- 3 -", "Page 4 of 90", "12 / 300"}) {
      QTest::newRow(n) << QString::fromLatin1(n);
    }
  }
  void leavesOutPageNumbers() {
    QFETCH(QString, number);
    const QByteArray n = number.toUtf8();
    QCOMPARE(spoken(page({{kLong, 0.3}, {"away.", 0.32}, {n.constData(), 0.9}})),
             (QStringList{QStringLiteral("%1 away.").arg(QLatin1String(kLong))}));
  }

  void keepsNumbersInTheBody() {
    QCOMPARE(spoken(page({{"The answer is", 0.4}, {"42", 0.42}, {kLong, 0.5}})).join(u' '),
             QStringLiteral("The answer is 42 %1").arg(QLatin1String(kLong)));
  }

  void leavesOutRunningHeadersAndFooters() {
    const PdfSpeechPage here = page({{"3 Chapter Two: Waves", 0.05}, {"A wave moves along the string from one end to the other.", 0.3},
                                      {"Draft of 2 May", 0.9}});
    const PdfSpeechPage next = page({{"4 Chapter Two: Waves", 0.05}, {"It goes on.", 0.3}, {"Draft of 2 May", 0.9}});
    QCOMPARE(spoken(here, {next}), QStringList{QStringLiteral("A wave moves along the string from one end to the other.")});
    // Alone, a heading at the top is just a heading.
    QCOMPARE(spoken(here).first(), QStringLiteral("3 Chapter Two: Waves"));
    // The same words in the middle of a page are read.
    const PdfSpeechPage body = page({{"3 Chapter Two: Waves", 0.5}});
    QCOMPARE(spoken(body, {next}), QStringList{QStringLiteral("3 Chapter Two: Waves")});
  }

  void saysEquationOncePerBlock() {
    const PdfSpeechPage p = page({{"The energy of a body at rest is given by the well known formula", 0.2},
                                  {"E = mc2 (1)", 0.25},
                                  {"where m is its mass and c is the speed of light in a vacuum.", 0.3},
                                  {"n", 0.4},
                                  {"S = ∑ xi", 0.42},
                                  {"i=1", 0.44},
                                  {"Then we are done with it.", 0.5}});
    const QStringList said = spoken(p);
    QCOMPARE(said.filter(QStringLiteral("equation"), Qt::CaseInsensitive).size(), 2);
    QCOMPARE(said.first(),
             QStringLiteral("The energy of a body at rest is given by the well known formula equation where m is its "
                            "mass and c is the speed of light in a vacuum."));
    QVERIFY(!said.join(u' ').contains(u'='));
    QCOMPARE(said.last(), QStringLiteral("Then we are done with it."));
    // The sentence that is just the equation covers its lines on the page.
    const QList<Sentence> sentences = splitPdfPage(p, {});
    for (const Sentence& s : sentences) {
      if (s.spoken == u"Equation") {
        QCOMPARE(p.text.mid(s.start, s.end - s.start), QStringLiteral("n\nS = ∑ xi\ni=1"));
      }
    }
  }

  void leavesProseAndTablesAlone() {
    // A relation inside a sentence, and numbers with no relation.
    const QStringList said = spoken(page({{"Let x = 1 and see what happens to the value of the sum then.", 0.2},
                                          {"12 14 16", 0.4}}));
    QVERIFY(said.first().contains(QStringLiteral("x = 1")));
    QVERIFY(!said.join(u' ').contains(QStringLiteral("equation")));
    QVERIFY(said.join(u' ').contains(QStringLiteral("12 14 16")));
  }
};

QTEST_APPLESS_MAIN(TstPdfSpeech)
#include "tst_pdfspeech.moc"
