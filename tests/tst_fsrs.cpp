#include "Fsrs.h"

#include <QRandomGenerator>
#include <QTest>

#include <cmath>

using namespace Fsrs;

namespace
{

constexpr qint64 Minute = 60'000;

// Expected results from the reference implementation, py-fsrs 6.3.4, with
// fuzz off. Each row is one review of a card that starts new; the review time
// is the previous due time plus an offset (early or late) chosen per sequence.
struct ReferenceRow
{
    const char *sequence;
    const char *config;
    int grade;
    qint64 reviewMs;
    State state;
    std::optional<int> step;
    double stability;
    double difficulty;
    qint64 dueMs;
};

const ReferenceRow Reference[] = {
    // goodPath / default
    {"goodPath", "default", 3, 1700000000000LL, State::Learning, 1, 2.3065, 2.118103970459016, 1700000600000LL},
    {"goodPath", "default", 3, 1700000600000LL, State::Review, std::nullopt, 2.3065, 2.111214235785395, 1700173400000LL},
    {"goodPath", "default", 3, 1700173400000LL, State::Review, std::nullopt, 10.971048263078135, 2.1043313908464483, 1701123800000LL},
    {"goodPath", "default", 3, 1701123800000LL, State::Review, std::nullopt, 46.316858440073425, 2.0974554287524403, 1705098200000LL},
    {"goodPath", "default", 3, 1705098200000LL, State::Review, std::nullopt, 162.99981577472244, 2.0905863426205262, 1719181400000LL},
    {"goodPath", "default", 3, 1719181400000LL, State::Review, std::nullopt, 497.8765551245907, 2.083724125574744, 1762208600000LL},
    // easyFirst / default
    {"easyFirst", "default", 4, 1700000000000LL, State::Review, std::nullopt, 8.2956, 1.0, 1700691200000LL},
    {"easyFirst", "default", 4, 1700691200000LL, State::Review, std::nullopt, 65.62422616189994, 1.0, 1706393600000LL},
    {"easyFirst", "default", 3, 1706566400000LL, State::Review, std::nullopt, 246.23064473814154, 1.0, 1727820800000LL},
    {"easyFirst", "default", 2, 1727820800000LL, State::Review, std::nullopt, 564.8086441185045, 4.010608969296839, 1776636800000LL},
    // lapses / default
    {"lapses", "default", 1, 1700000000000LL, State::Learning, 0, 0.212, 6.4133, 1700000060000LL},
    {"lapses", "default", 2, 1700000060000LL, State::Learning, 0, 0.212, 7.604209769076838, 1700000390000LL},
    {"lapses", "default", 1, 1700000390000LL, State::Learning, 0, 0.08335671711031604, 9.197748411765964, 1700000450000LL},
    {"lapses", "default", 3, 1700000450000LL, State::Learning, 1, 0.10314065007785231, 9.183779032651035, 1700001050000LL},
    {"lapses", "default", 3, 1700001050000LL, State::Review, std::nullopt, 0.12584423732556518, 9.16982362291522, 1700087450000LL},
    {"lapses", "default", 3, 1700519450000LL, State::Review, std::nullopt, 1.0347342231558987, 9.155882168589143, 1700605850000LL},
    {"lapses", "default", 1, 1700605850000LL, State::Relearning, 0, 0.31232990361851704, 9.707772578113342, 1700606450000LL},
    {"lapses", "default", 1, 1700606450000LL, State::Relearning, 0, 0.11971419110047316, 9.889175202869161, 1700607050000LL},
    {"lapses", "default", 3, 1700607050000LL, State::Review, std::nullopt, 0.14464079705672583, 9.87451439696313, 1700693450000LL},
    {"lapses", "default", 3, 1700693450000LL, State::Review, std::nullopt, 0.4965823638205676, 9.859868251863006, 1700779850000LL},
    {"lapses", "default", 4, 1700779850000LL, State::Review, std::nullopt, 1.511982334390831, 9.798271121071924, 1700952650000LL},
    // early / default
    {"early", "default", 3, 1700000000000LL, State::Learning, 1, 2.3065, 2.118103970459016, 1700000600000LL},
    {"early", "default", 3, 1700000600000LL, State::Review, std::nullopt, 2.3065, 2.111214235785395, 1700173400000LL},
    {"early", "default", 3, 1700155400000LL, State::Review, std::nullopt, 7.319186097840142, 2.1043313908464483, 1700760200000LL},
    {"early", "default", 3, 1700760200000LL, State::Review, std::nullopt, 31.703419262039436, 2.0974554287524403, 1703525000000LL},
    {"early", "default", 3, 1703438600000LL, State::Review, std::nullopt, 115.83366925112358, 2.0905863426205262, 1713461000000LL},
    {"early", "default", 2, 1713461000000LL, State::Review, std::nullopt, 267.48861229287473, 4.73459100485191, 1736529800000LL},
    {"early", "default", 1, 1736789000000LL, State::Relearning, 0, 5.333510095143199, 8.254524237372827, 1736789600000LL},
    {"early", "default", 4, 1736789600000LL, State::Review, std::nullopt, 8.63510391569583, 7.656495945970203, 1737567200000LL},
    // hardSteps / default
    {"hardSteps", "default", 2, 1700000000000LL, State::Learning, 0, 1.2931, 5.112170705601056, 1700000330000LL},
    {"hardSteps", "default", 2, 1700000330000LL, State::Learning, 0, 1.2931, 6.7404595108297, 1700000660000LL},
    {"hardSteps", "default", 3, 1700000660000LL, State::Learning, 1, 1.3358997622047517, 6.728947420615708, 1700001260000LL},
    {"hardSteps", "default", 2, 1700001260000LL, State::Learning, 1, 1.3358997622047517, 7.813751236051346, 1700001860000LL},
    {"hardSteps", "default", 3, 1700001860000LL, State::Review, std::nullopt, 1.3771622371865915, 7.801165854112133, 1700088260000LL},
    {"hardSteps", "default", 3, 1700088260000LL, State::Review, std::nullopt, 3.1525610724887776, 7.788593057554859, 1700347460000LL},
    // longGaps / default
    {"longGaps", "default", 3, 1700000000000LL, State::Learning, 1, 2.3065, 2.118103970459016, 1700000600000LL},
    {"longGaps", "default", 3, 1700000600000LL, State::Review, std::nullopt, 2.3065, 2.111214235785395, 1700173400000LL},
    {"longGaps", "default", 3, 1702765400000LL, State::Review, std::nullopt, 38.18901601662661, 2.1043313908464483, 1706048600000LL},
    {"longGaps", "default", 3, 1723328600000LL, State::Review, std::nullopt, 316.2238362659719, 2.0974554287524403, 1750631000000LL},
    {"longGaps", "default", 1, 1785191000000LL, State::Relearning, 0, 6.597085323647247, 7.387715706030851, 1785191600000LL},
    {"longGaps", "default", 3, 1785191600000LL, State::Review, std::nullopt, 6.597085323647247, 7.375556359621658, 1785796400000LL},
    {"longGaps", "default", 3, 1785796400000LL, State::Review, std::nullopt, 16.40919924380498, 7.363409172558875, 1787178800000LL},
    // lapses / noRelearn
    {"lapses", "noRelearn", 1, 1700000000000LL, State::Learning, 0, 0.212, 6.4133, 1700000060000LL},
    {"lapses", "noRelearn", 2, 1700000060000LL, State::Learning, 0, 0.212, 7.604209769076838, 1700000390000LL},
    {"lapses", "noRelearn", 1, 1700000390000LL, State::Learning, 0, 0.08335671711031604, 9.197748411765964, 1700000450000LL},
    {"lapses", "noRelearn", 3, 1700000450000LL, State::Learning, 1, 0.10314065007785231, 9.183779032651035, 1700001050000LL},
    {"lapses", "noRelearn", 3, 1700001050000LL, State::Review, std::nullopt, 0.12584423732556518, 9.16982362291522, 1700087450000LL},
    {"lapses", "noRelearn", 3, 1700519450000LL, State::Review, std::nullopt, 1.0347342231558987, 9.155882168589143, 1700605850000LL},
    {"lapses", "noRelearn", 1, 1700605850000LL, State::Review, std::nullopt, 0.31232990361851704, 9.707772578113342, 1700692250000LL},
    {"lapses", "noRelearn", 1, 1700692250000LL, State::Review, std::nullopt, 0.13217261969851038, 9.889175202869161, 1700778650000LL},
    {"lapses", "noRelearn", 3, 1700778650000LL, State::Review, std::nullopt, 0.4660896828999999, 9.87451439696313, 1700865050000LL},
    {"lapses", "noRelearn", 3, 1700865050000LL, State::Review, std::nullopt, 0.9930503981324688, 9.859868251863006, 1700951450000LL},
    {"lapses", "noRelearn", 4, 1700951450000LL, State::Review, std::nullopt, 2.1425456983475555, 9.798271121071924, 1701124250000LL},
    // hardSteps / oneStep
    {"hardSteps", "oneStep", 2, 1700000000000LL, State::Learning, 0, 1.2931, 5.112170705601056, 1700000900000LL},
    {"hardSteps", "oneStep", 2, 1700000900000LL, State::Learning, 0, 1.2931, 6.7404595108297, 1700001800000LL},
    {"hardSteps", "oneStep", 3, 1700001800000LL, State::Review, std::nullopt, 1.3358997622047517, 6.728947420615708, 1700088200000LL},
    {"hardSteps", "oneStep", 2, 1700088200000LL, State::Review, std::nullopt, 2.7584806229757364, 7.813751236051346, 1700347400000LL},
    {"hardSteps", "oneStep", 3, 1700347400000LL, State::Review, std::nullopt, 7.002045805548117, 7.801165854112133, 1700952200000LL},
    {"hardSteps", "oneStep", 3, 1700952200000LL, State::Review, std::nullopt, 15.7259373120312, 7.788593057554859, 1702334600000LL},
    // longGaps / retention80
    {"longGaps", "retention80", 3, 1700000000000LL, State::Learning, 1, 2.3065, 2.118103970459016, 1700000600000LL},
    {"longGaps", "retention80", 3, 1700000600000LL, State::Review, std::nullopt, 2.3065, 2.111214235785395, 1700691800000LL},
    {"longGaps", "retention80", 3, 1703283800000LL, State::Review, std::nullopt, 40.161961307297894, 2.1043313908464483, 1711923800000LL},
    {"longGaps", "retention80", 3, 1729203800000LL, State::Review, std::nullopt, 352.0960373349181, 2.0974554287524403, 1737843800000LL},
    {"longGaps", "retention80", 1, 1772403800000LL, State::Relearning, 0, 6.411376231566141, 7.387715706030851, 1772404400000LL},
    {"longGaps", "retention80", 3, 1772404400000LL, State::Review, std::nullopt, 6.411376231566141, 7.375556359621658, 1774218800000LL},
    {"longGaps", "retention80", 3, 1774218800000LL, State::Review, std::nullopt, 25.425725068951703, 7.363409172558875, 1781476400000LL},
};

Parameters config(const QByteArray &name)
{
    Parameters p;
    p.fuzz = false;
    if (name == "noRelearn")
    {
        p.relearningStepsMs.clear();
    }
    else if (name == "oneStep")
    {
        p.learningStepsMs = {10 * Minute};
    }
    else if (name == "retention80")
    {
        p.desiredRetention = 0.8;
        p.maximumInterval = 100;
    }
    else
    {
        Q_ASSERT(name == "default");
    }
    return p;
}

bool close(double a, double b)
{
    return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b));
}

} // namespace

class TestFsrs : public QObject
{
    Q_OBJECT

  private slots:
    void defaultsAreValid()
    {
        QString error;
        QVERIFY2(Parameters{}.isValid(&error), qPrintable(error));
    }

    void rejectsOutOfBoundsWeights()
    {
        Parameters p;
        p.w[20] = 0.9;
        QString error;
        QVERIFY(!p.isValid(&error));
        QVERIFY(error.contains(QStringLiteral("w20")));

        p = {};
        p.desiredRetention = 1.0;
        QVERIFY(!p.isValid());
    }

    void matchesReferenceImplementation_data()
    {
        QTest::addColumn<QByteArray>("sequence");
        QTest::addColumn<QByteArray>("config");
        QByteArray last;
        for (const auto &row : Reference)
        {
            const QByteArray key = QByteArray(row.sequence) + '/' + row.config;
            if (key != last)
                QTest::newRow(key.constData()) << QByteArray(row.sequence) << QByteArray(row.config);
            last = key;
        }
    }

    void matchesReferenceImplementation()
    {
        QFETCH(QByteArray, sequence);
        QFETCH(QByteArray, config);
        const Scheduler scheduler(::config(config));

        Memory card;
        int index = 0;
        for (const auto &row : Reference)
        {
            if (sequence != row.sequence || config != row.config)
                continue;
            const auto result = scheduler.review(card, Grade(row.grade), row.reviewMs);
            card = result.after;
            const QByteArray where = "review " + QByteArray::number(index++);
            QVERIFY2(card.state == row.state, where.constData());
            QVERIFY2(card.step == row.step, where.constData());
            QVERIFY2(close(*card.stability, row.stability),
                     qPrintable(QStringLiteral("%1: stability %2, expected %3")
                                    .arg(where)
                                    .arg(*card.stability, 0, 'g', 17)
                                    .arg(row.stability, 0, 'g', 17)));
            QVERIFY2(close(*card.difficulty, row.difficulty),
                     qPrintable(QStringLiteral("%1: difficulty %2, expected %3")
                                    .arg(where)
                                    .arg(*card.difficulty, 0, 'g', 17)
                                    .arg(row.difficulty, 0, 'g', 17)));
            QCOMPARE(card.dueMs, std::optional<qint64>(row.dueMs));
            QCOMPARE(card.lastReviewMs, std::optional<qint64>(row.reviewMs));
        }
        QVERIFY(index > 0);
    }

    void forgettingCurveIsNinetyPercentAtStability()
    {
        const Scheduler s;
        for (double stability : {0.5, 1.0, 7.0, 365.0})
            QVERIFY(close(s.forgettingCurve(stability, stability), 0.9));
        QCOMPARE(s.forgettingCurve(0, 10), 1.0);
        QVERIFY(s.forgettingCurve(20, 10) < s.forgettingCurve(10, 10));
    }

    void intervalEqualsStabilityAtNinetyPercent()
    {
        const Scheduler s;
        QCOMPARE(s.intervalDays(10.0), 10);
        QCOMPARE(s.intervalDays(10.4), 10);
        QCOMPARE(s.intervalDays(0.2), 1);     // at least a day
        QCOMPARE(s.intervalDays(1e6), 36500); // capped
    }

    void retrievabilityUsesWholeDays()
    {
        const Scheduler s;
        Memory card;
        QVERIFY(!s.retrievability(card, 0));
        card.stability = 5.0;
        card.lastReviewMs = 0;
        QCOMPARE(*s.retrievability(card, DayMs - 1), 1.0);
        QVERIFY(close(*s.retrievability(card, 5 * DayMs + 1000), 0.9));
        QCOMPARE(*s.retrievability(card, -DayMs), 1.0); // clock went backwards
    }

    void difficultyStaysInRange()
    {
        const Scheduler s;
        double d = s.initialDifficulty(Grade::Again);
        for (int i = 0; i < 100; ++i)
            d = s.nextDifficulty(d, Grade::Again);
        QVERIFY(d <= MaxDifficulty);
        QVERIFY(d > 9.9);
        for (int i = 0; i < 100; ++i)
            d = s.nextDifficulty(d, Grade::Easy);
        QVERIFY(d >= MinDifficulty);
        QVERIFY(d < 1.1);
    }

    void stabilityNeverBelowMinimum()
    {
        const Scheduler s;
        Memory card;
        qint64 now = 0;
        for (int i = 0; i < 200; ++i)
        {
            card = s.review(card, Grade::Again, now).after;
            now += Minute;
        }
        QVERIFY(*card.stability >= MinStability);
    }

    void newCardSteps_data()
    {
        QTest::addColumn<int>("grade");
        QTest::addColumn<int>("state");
        QTest::addColumn<std::optional<int>>("step");
        QTest::addColumn<qint64>("intervalMs");
        QTest::newRow("again") << 1 << int(State::Learning) << std::optional<int>(0) << Minute;
        QTest::newRow("hard") << 2 << int(State::Learning) << std::optional<int>(0) << qint64(5.5 * Minute);
        QTest::newRow("good") << 3 << int(State::Learning) << std::optional<int>(1) << 10 * Minute;
        QTest::newRow("easy") << 4 << int(State::Review) << std::optional<int>() << 8 * DayMs;
    }

    void newCardSteps()
    {
        QFETCH(int, grade);
        QFETCH(int, state);
        QFETCH(std::optional<int>, step);
        QFETCH(qint64, intervalMs);
        Parameters p;
        p.fuzz = false;
        const auto result = Scheduler(p).review(Memory{}, Grade(grade), 1000);
        QCOMPARE(int(result.after.state), state);
        QCOMPARE(result.after.step, step);
        QCOMPARE(result.intervalMs, intervalMs);
        QCOMPARE(*result.after.dueMs, 1000 + intervalMs);
        QVERIFY(!result.retrievabilityBefore);
    }

    void lapseGoesToRelearning()
    {
        Parameters p;
        p.fuzz = false;
        const Scheduler s(p);
        Memory card = s.review(Memory{}, Grade::Easy, 0).after;
        QCOMPARE(card.state, State::Review);
        const auto result = s.review(card, Grade::Again, *card.dueMs);
        QCOMPARE(result.after.state, State::Relearning);
        QCOMPARE(result.after.step, std::optional<int>(0));
        QCOMPARE(result.intervalMs, 10 * Minute);
        QVERIFY(result.retrievabilityBefore);
        QVERIFY(close(*result.retrievabilityBefore, s.forgettingCurve(8, 8.2956)));
    }

    void stepsShortenedSinceGraduate()
    {
        // A card left at step 1 when the deck now has only one learning step.
        Parameters p;
        p.fuzz = false;
        p.learningStepsMs = {Minute};
        const Scheduler s(p);
        Memory card;
        card.state = State::Learning;
        card.step = 1;
        card.stability = 2.0;
        card.difficulty = 5.0;
        card.lastReviewMs = 0;
        QCOMPARE(s.review(card, Grade::Good, Minute).after.state, State::Review);
        const auto again = s.review(card, Grade::Again, Minute).after;
        QCOMPARE(again.state, State::Learning);
        QCOMPARE(again.step, std::optional<int>(0));
    }

    void fuzzRanges()
    {
        const Scheduler s;
        QCOMPARE(s.fuzzRange(3), (std::pair{2, 4}));
        QCOMPARE(s.fuzzRange(10), (std::pair{8, 12}));
        QCOMPARE(s.fuzzRange(100), (std::pair{93, 107}));
    }

    void fuzzStaysInRange()
    {
        QRandomGenerator rng(42);
        const Scheduler s; // fuzz on by default
        QSet<qint64> seen;
        for (int i = 0; i < 500; ++i)
        {
            Memory card;
            card.state = State::Review;
            card.stability = 100.0;
            card.difficulty = 5.0;
            card.lastReviewMs = 0;
            // Reviewed when due, Good: the unfuzzed interval is fixed.
            const auto r = s.review(card, Grade::Good, 100 * DayMs, &rng);
            QCOMPARE(r.intervalMs % DayMs, 0);
            seen.insert(r.intervalMs / DayMs);
        }
        Parameters p;
        p.fuzz = false;
        Memory card;
        card.state = State::Review;
        card.stability = 100.0;
        card.difficulty = 5.0;
        card.lastReviewMs = 0;
        const int base = int(Scheduler(p).review(card, Grade::Good, 100 * DayMs).intervalMs / DayMs);
        const auto [lo, hi] = s.fuzzRange(base);
        for (qint64 d : seen)
            QVERIFY(d >= lo && d <= hi);
        QVERIFY(seen.size() > 1);
        QVERIFY(seen.contains(lo) && seen.contains(hi));
    }

    void fuzzRespectsMaximumInterval()
    {
        QRandomGenerator rng(7);
        Parameters p;
        p.maximumInterval = 30;
        const Scheduler s(p);
        Memory card;
        card.state = State::Review;
        card.stability = 1000.0;
        card.difficulty = 5.0;
        card.lastReviewMs = 0;
        for (int i = 0; i < 100; ++i)
            QVERIFY(s.review(card, Grade::Easy, 1000 * DayMs, &rng).intervalMs <= 30 * DayMs);
    }
};

QTEST_GUILESS_MAIN(TestFsrs)
#include "tst_fsrs.moc"
