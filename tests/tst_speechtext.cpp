// Sentence splitting for read-aloud (core/SpeechText): where sentences end, their offsets, and what the voice is given.
#include "SpeechText.hpp"

#include <QtTest>

using namespace zreader;

class TstSpeechText : public QObject {
  Q_OBJECT

  static QStringList spoken(const QString& text, TextLayout layout = TextLayout::Chapter) {
    QStringList out;
    for (const Sentence& s : splitSentences(text, layout)) {
      out << s.spoken;
    }
    return out;
  }

 private slots:
  void sentences_data() {
    QTest::addColumn<QString>("text");
    QTest::addColumn<QStringList>("expected");
    QTest::newRow("plain") << "One. Two? Three! Four" << QStringList{"One.", "Two?", "Three!", "Four"};
    QTest::newRow("quotes and brackets") << "He said \"Stop.\" (Then left.) Done."
                                         << QStringList{"He said \"Stop.\"", "(Then left.)", "Done."};
    QTest::newRow("decimals") << "It draws 4.7 mA. See 3.2 for more." << QStringList{"It draws 4.7 mA.", "See 3.2 for more."};
    QTest::newRow("figure") << "See Fig. 3.2 now." << QStringList{"See Figure 3.2 now."};
    QTest::newRow("abbreviations") << "Fig. 1 shows loads, e.g. Lamps vs. Motors, i.e. two."
                                   << QStringList{"Figure 1 shows loads, for example Lamps versus Motors, that is two."};
    QTest::newRow("etc can end") << "Caps, coils, etc. The rest follows."
                                 << QStringList{"Caps, coils, etc.", "The rest follows."};
    QTest::newRow("lower case after") << "Use approx. ten, etc. and so on." << QStringList{"Use approximately ten, etc. and so on."};
    QTest::newRow("titles and initials") << "Dr. Ohm wrote to J. Smith." << QStringList{"Dr. Ohm wrote to J. Smith."};
    QTest::newRow("unit") << "The source is 5 V. Current flows." << QStringList{"The source is 5 V.", "Current flows."};
    QTest::newRow("point") << "Start at point A. The end." << QStringList{"Start at point A.", "The end."};
    QTest::newRow("numbered item") << "1. Introduction" << QStringList{"1. Introduction"};
    QTest::newRow("number ends") << "The answer is 42. Next." << QStringList{"The answer is 42.", "Next."};
    QTest::newRow("no is a word") << "He said no. Then 2 left." << QStringList{"He said no.", "Then 2 left."};
    QTest::newRow("nothing to say") << "* * *\n\n—\n\nText." << QStringList{"Text."};
    QTest::newRow("paragraphs") << "A heading\n\nBody text\nsecond line"
                                << QStringList{"A heading", "Body text", "second line"};
    QTest::newRow("section or seconds") << "See Sec. 3 and wait 10 sec. Then stop."
                                        << QStringList{"See Section 3 and wait 10 sec.", "Then stop."};
    QTest::newRow("empty") << "" << QStringList{};
  }
  void sentences() {
    QFETCH(QString, text);
    QFETCH(QStringList, expected);
    QCOMPARE(spoken(text), expected);
  }

  void offsetsPointIntoTheText() {
    const QString text = QStringLiteral("  See Fig. 3.2  here.\n\nThen go.");
    const QList<Sentence> s = splitSentences(text, TextLayout::Chapter);
    QCOMPARE(s.size(), 2);
    QCOMPARE(text.mid(s[0].start, s[0].end - s[0].start), QStringLiteral("See Fig. 3.2  here."));
    QCOMPARE(s[0].spoken, QStringLiteral("See Figure 3.2 here."));
    QCOMPARE(text.mid(s[1].start, s[1].end - s[1].start), QStringLiteral("Then go."));
  }

  void pageLinesWrapButHeadingsAndParagraphEndsStop() {
    const QString page = QStringLiteral(
        "1 Capacitors\n"
        "A capacitor stores electrical energy in a very simple arrangement of\n"
        "Conductors, and the charge is proportional to the voltage across\n"
        "the plates\n"
        "Second paragraph is here, and it is long enough to be a full line of\n"
        "text.");
    QCOMPARE(spoken(page, TextLayout::Page),
             (QStringList{"1 Capacitors",
                          "A capacitor stores electrical energy in a very simple arrangement of Conductors, and the "
                          "charge is proportional to the voltage across the plates",
                          "Second paragraph is here, and it is long enough to be a full line of text."}));
  }

  void longSentencesAreCut() {
    const QString text = QStringLiteral("word, ").repeated(300);
    const QList<Sentence> s = splitSentences(text, TextLayout::Chapter);
    QVERIFY(s.size() > 3);
    qsizetype at = 0;
    for (const Sentence& one : s) {
      QVERIFY(one.end - one.start <= kMaxSentenceLength);
      QVERIFY(one.start >= at);
      QVERIFY(text.mid(at, one.start - at).trimmed().isEmpty());  // nothing is skipped
      at = one.end;
    }
    QVERIFY(text.mid(at).trimmed().isEmpty());
    // A run with nowhere to cut, ending in the middle of a surrogate pair.
    const QString solid = QStringLiteral("a") + QString::fromUcs4(U"\U0001D465").repeated(600);
    for (const Sentence& one : splitSentences(solid, TextLayout::Chapter)) {
      QVERIFY(!solid[one.start].isLowSurrogate());
    }
  }

  void equationsAreSaidAsAWord() {
    const QString text = QStringLiteral("So E=mc2. Here.\n\nx+y=1.5\n\nThen a=b holds.");
    const qsizetype first = text.indexOf(u"E=mc2"), block = text.indexOf(u"x+y"), last = text.indexOf(u"a=b");
    const QList<Sentence> out =
        splitChapter(text, {{first, first + 5}, {block, block + 7}, {last, last + 3}});
    QStringList spoken, marked;
    for (const Sentence& s : out) {
      spoken << s.spoken;
      marked << text.mid(s.start, s.end - s.start);
    }
    QCOMPARE(spoken, (QStringList{"So equation.", "Here.", "equation", "Then equation holds."}));
    QCOMPARE(marked, (QStringList{"So E=mc2.", "Here.", "x+y=1.5", "Then a=b holds."}));
    // Glued to words, and no equations at all.
    QCOMPARE(splitChapter(QStringLiteral("ifn=1then"), {{2, 5}}).at(0).spoken, QStringLiteral("if equation then"));
    QCOMPARE(splitChapter(text, {}), splitSentences(text, TextLayout::Chapter));
  }
};

QTEST_APPLESS_MAIN(TstSpeechText)
#include "tst_speechtext.moc"
