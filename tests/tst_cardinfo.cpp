#include "CardInfo.h"
#include "Cards.h"
#include "Database.h"
#include "Decks.h"
#include "Study.h"

#include <QSqlQuery>
#include <QTest>

using Fsrs::Grade;
using Fsrs::State;

namespace
{

constexpr qint64 Minute = 60'000;
constexpr qint64 Day = Fsrs::DayMs;
constexpr qint64 T0 = 1'700'000'000'000;

Fsrs::Scheduler noFuzz()
{
    Fsrs::Parameters p;
    p.fuzz = false;
    return Fsrs::Scheduler(p);
}

} // namespace

class TestCardInfo : public QObject
{
    Q_OBJECT

  private:
    Database m_db;
    qint64 m_deck = 0;

    QSqlDatabase conn() const
    {
        return m_db.connection();
    }

    // Answers the deck's next card (the only one) with `grade` at `nowMs`.
    void answer(Grade grade, qint64 nowMs, qint64 durationMs)
    {
        std::optional<StudyCard> card;
        QVERIFY(Study::next(conn(), m_deck, nowMs, nowMs - Day, {}, card));
        QVERIFY(card);
        QVERIFY(Study::answer(conn(), *card, grade, noFuzz(), nowMs, durationMs, {}));
    }

  private slots:
    void init()
    {
        QVERIFY(m_db.open(QStringLiteral(":memory:")));
        m_deck = *Decks::create(conn(), QStringLiteral("French"), 0);
    }

    void cleanup()
    {
        m_db.close();
    }

    void newCard()
    {
        const auto id = Cards::create(conn(), m_deck, QStringLiteral("le chat"),
                                      QStringLiteral("the cat"), 123);
        QVERIFY(id);
        CardDetails card;
        QString error;
        QVERIFY2(CardInfo::load(conn(), *id, noFuzz(), card, &error), qPrintable(error));
        QCOMPARE(card.id, *id);
        QCOMPARE(card.deckId, m_deck);
        QCOMPARE(card.deckName, QStringLiteral("French"));
        QCOMPARE(card.front, QStringLiteral("le chat"));
        QCOMPARE(card.back, QStringLiteral("the cat"));
        QCOMPARE(card.createdAtMs, 123);
        QCOMPARE(card.prompts.size(), 1);
        QCOMPARE(card.prompts[0].kind, PromptKind::Forward);
        QCOMPARE(card.prompts[0].memory, Fsrs::Memory{});
        QVERIFY(card.prompts[0].reviews.isEmpty());
        QCOMPARE(card.prompts[0].lapses(), 0);
        QCOMPARE(card.prompts[0].totalTimeMs(), 0);
    }

    void promptsHaveSeparateHistories()
    {
        const auto id = *Cards::create(conn(), m_deck, QStringLiteral("q"), QStringLiteral("a"),
                                       {PromptKind::Forward, PromptKind::Reverse}, 0);
        answer(Grade::Good, T0, 1000); // the forward prompt comes first

        CardDetails card;
        QVERIFY(CardInfo::load(conn(), id, noFuzz(), card));
        QCOMPARE(card.prompts.size(), 2);
        QCOMPARE(card.prompts[0].kind, PromptKind::Forward);
        QCOMPARE(card.prompts[0].reviews.size(), 1);
        QCOMPARE(card.prompts[0].memory.state, State::Learning);
        QCOMPARE(card.prompts[1].kind, PromptKind::Reverse);
        QVERIFY(card.prompts[1].reviews.isEmpty());
        QCOMPARE(card.prompts[1].memory, Fsrs::Memory{});
    }

    void missingCard()
    {
        CardDetails card;
        QString error;
        QVERIFY(!CardInfo::load(conn(), 42, noFuzz(), card, &error));
        QVERIFY(error.contains(QStringLiteral("no longer exists")));
    }

    void history()
    {
        const auto scheduler = noFuzz();
        const auto id = *Cards::create(conn(), m_deck, QStringLiteral("q"), QStringLiteral("a"), 0);

        // Learn (Good, Good), review on time (Good), lapse 3 days late (Again),
        // relearn (Good).
        answer(Grade::Good, T0, 4000);
        answer(Grade::Good, T0 + 10 * Minute, 3000);
        CardDetails card;
        QVERIFY(CardInfo::load(conn(), id, scheduler, card));
        const qint64 firstDue = *card.prompts[0].memory.dueMs;
        answer(Grade::Good, firstDue, 2000);
        QVERIFY(CardInfo::load(conn(), id, scheduler, card));
        const qint64 lapseAt = *card.prompts[0].memory.dueMs + 3 * Day;
        answer(Grade::Again, lapseAt, 9000);
        answer(Grade::Good, lapseAt + 10 * Minute, 1000);

        QVERIFY(CardInfo::load(conn(), id, scheduler, card));
        QCOMPARE(card.prompts[0].reviews.size(), 5);
        QCOMPARE(card.prompts[0].lapses(), 1);
        QCOMPARE(card.prompts[0].totalTimeMs(), 19000);
        QCOMPARE(card.prompts[0].memory.state, State::Review);

        // Newest first.
        const ReviewEntry &relearn = card.prompts[0].reviews[0];
        const ReviewEntry &lapse = card.prompts[0].reviews[1];
        const ReviewEntry &review = card.prompts[0].reviews[2];
        const ReviewEntry &first = card.prompts[0].reviews[4];
        QCOMPARE(relearn.stateBefore, State::Relearning);
        QCOMPARE(lapse.grade, Grade::Again);
        QCOMPARE(lapse.stateBefore, State::Review);
        QCOMPARE(lapse.reviewedAtMs, lapseAt);
        QCOMPARE(first.stateBefore, State::New);
        QCOMPARE(first.reviewedAtMs, T0);
        QCOMPARE(first.scheduler, QStringLiteral("fsrs-6"));
        QCOMPARE(*first.intervalMs(), 10 * Minute);

        // Recall at review time: none for the first review; 100 % for a review
        // on the same day; 90 % when reviewed exactly when due (interval =
        // stability, rounded); lower when late.
        QVERIFY(!first.retrievability);
        QCOMPARE(*card.prompts[0].reviews[3].retrievability, 1.0);
        const double expected = scheduler.forgettingCurve(
            double((firstDue - (T0 + 10 * Minute)) / Day), *review.stabilityBefore);
        QCOMPARE(*review.retrievability, expected);
        QVERIFY(*lapse.retrievability < *review.retrievability);
        QCOMPARE(*lapse.retrievability,
                 scheduler.forgettingCurve(double((lapseAt - firstDue) / Day),
                                           *lapse.stabilityBefore));

        // Stability recorded after one review is what the next one started from.
        for (int i = 0; i + 1 < card.prompts[0].reviews.size(); ++i)
            QCOMPARE(card.prompts[0].reviews[i].stabilityBefore, card.prompts[0].reviews[i + 1].stabilityAfter);
    }
};

QTEST_GUILESS_MAIN(TestCardInfo)
#include "tst_cardinfo.moc"
