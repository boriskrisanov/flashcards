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
constexpr qint64 DayStart = 1'700'000'000'000; // arbitrary "midnight"
constexpr qint64 Now = DayStart + 10 * 3'600'000;

Fsrs::Scheduler noFuzz()
{
    Fsrs::Parameters p;
    p.fuzz = false;
    return Fsrs::Scheduler(p);
}

} // namespace

class TestStudy : public QObject
{
    Q_OBJECT

  private:
    Database m_db;
    qint64 m_deck = 0;

    QSqlDatabase conn() const
    {
        return m_db.connection();
    }

    qint64 addCard(const QString &front)
    {
        const auto id = Cards::create(conn(), m_deck, front, front + QStringLiteral(" back"), 0);
        Q_ASSERT(id);
        return *id;
    }

    qint64 addTwoWayCard(const QString &front)
    {
        const auto id = Cards::create(conn(), m_deck, front, front + QStringLiteral(" back"),
                                      {PromptKind::Forward, PromptKind::Reverse}, 0);
        Q_ASSERT(id);
        return *id;
    }

    // Puts a card's prompt straight into a given scheduling state.
    void setState(qint64 id, State state, qint64 due, std::optional<int> step = std::nullopt,
                  PromptKind kind = PromptKind::Forward)
    {
        QSqlQuery q(conn());
        QVERIFY(q.prepare(QStringLiteral(
            "UPDATE prompts SET state = :state, due = :due, step = :step, stability = 5, "
            "difficulty = 5, last_review = :last WHERE card_id = :id AND kind = :kind")));
        q.bindValue(QStringLiteral(":state"), int(state));
        q.bindValue(QStringLiteral(":due"), due);
        q.bindValue(QStringLiteral(":step"), step ? QVariant(*step) : QVariant());
        q.bindValue(QStringLiteral(":last"), due - 5 * Day);
        q.bindValue(QStringLiteral(":id"), id);
        q.bindValue(QStringLiteral(":kind"), int(kind));
        QVERIFY(q.exec());
        QCOMPARE(q.numRowsAffected(), 1);
    }

    std::optional<StudyCard> nextCard(qint64 now = Now, qint64 dayStart = DayStart)
    {
        std::optional<StudyCard> card;
        QString error;
        if (!Study::next(conn(), m_deck, now, dayStart, {}, card, &error))
            qWarning() << error;
        return card;
    }

    StudyCounts countsAt(qint64 now = Now, qint64 dayStart = DayStart)
    {
        StudyCounts counts;
        QString error;
        if (!Study::counts(conn(), m_deck, now, dayStart, {}, counts, &error))
            qWarning() << error;
        return counts;
    }

    std::optional<qint64> nextId(qint64 now = Now, StudyOptions options = {})
    {
        std::optional<StudyCard> card;
        QString error;
        if (!Study::next(conn(), m_deck, now, DayStart, options, card, &error))
            qWarning() << error;
        return card ? std::optional(card->cardId) : std::nullopt;
    }

    // The next card, which the caller expects to be `id`.
    StudyCard cardById(qint64 id)
    {
        std::optional<StudyCard> card;
        Study::next(conn(), m_deck, Now, DayStart, {}, card);
        Q_ASSERT(card && card->cardId == id);
        return *card;
    }

    int scalar(const QString &sql)
    {
        QSqlQuery q(conn());
        if (!q.exec(sql) || !q.next())
            return -1;
        return q.value(0).toInt();
    }

  private slots:
    void init()
    {
        QVERIFY(m_db.open(QStringLiteral(":memory:")));
        const auto deck = Decks::create(conn(), QStringLiteral("Deck"), 0);
        QVERIFY(deck);
        m_deck = *deck;
    }

    void cleanup()
    {
        m_db.close();
    }

    void emptyDeckHasNothing()
    {
        QVERIFY(!nextId());
        StudyCounts counts;
        QVERIFY(Study::counts(conn(), m_deck, Now, DayStart, {}, counts));
        QCOMPARE(counts.total(), 0);
        QVERIFY(!counts.nextLearningDueMs);
    }

    void queueOrder()
    {
        const qint64 newer = addCard(QStringLiteral("new 1"));
        addCard(QStringLiteral("new 2"));
        const qint64 review = addCard(QStringLiteral("review"));
        const qint64 learning = addCard(QStringLiteral("learning"));
        const qint64 future = addCard(QStringLiteral("future review"));
        setState(review, State::Review, Now - Day);
        setState(learning, State::Learning, Now - Minute, 1);
        setState(future, State::Review, Now + Day);

        // Learning first, then reviews, then new (oldest first).
        QCOMPARE(nextId(), std::optional(learning));
        setState(learning, State::Learning, Now + 15 * Minute, 1); // answered: due soon
        QCOMPARE(nextId(), std::optional(review));
        setState(review, State::Review, Now + 3 * Day);
        QCOMPARE(nextId(), std::optional(newer));

        StudyCounts counts;
        QVERIFY(Study::counts(conn(), m_deck, Now, DayStart, {}, counts));
        QCOMPARE(counts.newCount, 2);
        QCOMPARE(counts.learningCount, 1); // within learn-ahead
        QCOMPARE(counts.reviewCount, 0);
    }

    void learnAheadWhenNothingElse()
    {
        const qint64 id = addCard(QStringLiteral("learning"));
        setState(id, State::Learning, Now + 15 * Minute, 1);
        QCOMPARE(nextId(), std::optional(id)); // inside the 20-minute window

        setState(id, State::Learning, Now + 30 * Minute, 1);
        QVERIFY(!nextId());
        StudyCounts counts;
        QVERIFY(Study::counts(conn(), m_deck, Now, DayStart, {}, counts));
        QCOMPARE(counts.total(), 0);
        QCOMPARE(counts.nextLearningDueMs, std::optional(Now + 30 * Minute));
    }

    void otherDecksIgnored()
    {
        const auto other = Decks::create(conn(), QStringLiteral("Other"), 0);
        QVERIFY(other);
        QVERIFY(Cards::create(conn(), *other, QStringLiteral("q"), QStringLiteral("a"), 0));
        QVERIFY(!nextId());
    }

    void answerUpdatesCardAndLog()
    {
        const qint64 id = addCard(QStringLiteral("q"));
        const StudyCard card = cardById(id);
        QCOMPARE(card.memory, Fsrs::Memory{});

        Fsrs::ReviewResult result;
        QString error;
        QVERIFY2(Study::answer(conn(), card, Grade::Good, noFuzz(), Now, 1234,
                               QStringLiteral("session"), &result, &error),
                 qPrintable(error));
        QCOMPARE(result.after.state, State::Learning);
        QCOMPARE(result.after.step, std::optional(1));

        QSqlQuery q(conn());
        QVERIFY(q.exec(QStringLiteral(
            "SELECT state, step, due, stability, difficulty, last_review FROM prompts")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), int(State::Learning));
        QCOMPARE(q.value(1).toInt(), 1);
        QCOMPARE(q.value(2).toLongLong(), Now + 10 * Minute);
        QCOMPARE(q.value(3).toDouble(), Fsrs::DefaultWeights[2]);
        QCOMPARE(q.value(4).toDouble(), *result.after.difficulty);
        QCOMPARE(q.value(5).toLongLong(), Now);

        QVERIFY(q.exec(QStringLiteral(
            "SELECT prompt_id, reviewed_at, grade, duration_ms, session_id, scheduler, "
            "state_before, stability_before, difficulty_before, stability_after, "
            "difficulty_after, due_after FROM reviews")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toLongLong(), card.promptId);
        QCOMPARE(q.value(1).toLongLong(), Now);
        QCOMPARE(q.value(2).toInt(), 3);
        QCOMPARE(q.value(3).toLongLong(), 1234);
        QCOMPARE(q.value(4).toString(), QStringLiteral("session"));
        QCOMPARE(q.value(5).toString(), QStringLiteral("fsrs-6"));
        QCOMPARE(q.value(6).toInt(), int(State::New));
        QVERIFY(q.value(7).isNull());
        QVERIFY(q.value(8).isNull());
        QCOMPARE(q.value(9).toDouble(), *result.after.stability);
        QCOMPARE(q.value(10).toDouble(), *result.after.difficulty);
        QCOMPARE(q.value(11).toLongLong(), Now + 10 * Minute);
        QVERIFY(!q.next());
    }

    void sessionGraduatesCard()
    {
        // Good, Good on a new card with the default 1m/10m steps: learning,
        // then review in a couple of days. The second answer comes from the
        // learn-ahead window.
        const auto scheduler = noFuzz();
        const qint64 id = addCard(QStringLiteral("q"));
        qint64 now = Now;
        for (int i = 0; i < 2; ++i)
        {
            std::optional<StudyCard> card;
            QVERIFY(Study::next(conn(), m_deck, now, DayStart, {}, card));
            QVERIFY(card);
            QCOMPARE(card->cardId, id);
            QVERIFY(Study::answer(conn(), *card, Grade::Good, scheduler, now, 1000, {}));
            now += Minute;
        }
        QVERIFY(!nextId(now));
        QCOMPARE(scalar(QStringLiteral("SELECT state FROM prompts")), int(State::Review));
        QVERIFY(scalar(QStringLiteral("SELECT step IS NULL FROM prompts")) == 1);
        QCOMPARE(scalar(QStringLiteral("SELECT count(*) FROM reviews")), 2);
    }

    void newCardLimitPerDay()
    {
        const auto scheduler = noFuzz();
        for (int i = 0; i < 5; ++i)
            addCard(QStringLiteral("card %1").arg(i));
        StudyOptions options;
        options.newPerDay = 3;

        StudyCounts counts;
        QVERIFY(Study::counts(conn(), m_deck, Now, DayStart, options, counts));
        QCOMPARE(counts.newCount, 3);

        // Easy graduates straight to review, so each answer uses up one new card.
        for (int i = 0; i < 3; ++i)
        {
            std::optional<StudyCard> card;
            QVERIFY(Study::next(conn(), m_deck, Now, DayStart, options, card));
            QVERIFY(card);
            QVERIFY(Study::answer(conn(), *card, Grade::Easy, scheduler, Now + i, {}, {}));
        }
        QVERIFY(!nextId(Now + 10, options));
        QVERIFY(Study::counts(conn(), m_deck, Now + 10, DayStart, options, counts));
        QCOMPARE(counts.newCount, 0);

        // Tomorrow the limit resets.
        std::optional<StudyCard> card;
        QVERIFY(Study::next(conn(), m_deck, Now + Day, DayStart + Day, options, card));
        QVERIFY(card);
        QCOMPARE(card->memory.state, State::New);
    }

    void answerForDeletedCardFails()
    {
        const qint64 id = addCard(QStringLiteral("q"));
        const StudyCard card = cardById(id);
        QSqlQuery q(conn());
        QVERIFY(q.exec(QStringLiteral("DELETE FROM cards")));
        QString error;
        QVERIFY(!Study::answer(conn(), card, Grade::Good, noFuzz(), Now, {}, {}, nullptr, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(scalar(QStringLiteral("SELECT count(*) FROM reviews")), 0);
    }

    void reversePromptSwapsText()
    {
        const qint64 id = addTwoWayCard(QStringLiteral("chat"));
        setState(id, State::Review, Now + 5 * Day); // forward not due

        const auto card = nextCard();
        QVERIFY(card);
        QCOMPARE(card->cardId, id);
        QCOMPARE(card->kind, PromptKind::Reverse);
        QCOMPARE(card->front, QStringLiteral("chat back"));
        QCOMPARE(card->back, QStringLiteral("chat"));
    }

    void newSiblingBuriedUntilTomorrow()
    {
        const qint64 id = addTwoWayCard(QStringLiteral("q"));
        QCOMPARE(countsAt().newCount, 2);

        auto card = nextCard();
        QVERIFY(card);
        QCOMPARE(card->kind, PromptKind::Forward);
        // Easy: straight to review, days away.
        QVERIFY(Study::answer(conn(), *card, Grade::Easy, noFuzz(), Now, {}, {}));

        QVERIFY(!nextCard(Now + Minute));
        QCOMPARE(countsAt(Now + Minute).newCount, 0);

        card = nextCard(Now + Day, DayStart + Day);
        QVERIFY(card);
        QCOMPARE(card->cardId, id);
        QCOMPARE(card->kind, PromptKind::Reverse);
        QCOMPARE(countsAt(Now + Day, DayStart + Day).newCount, 1);
    }

    void reviewSiblingBuried()
    {
        const qint64 id = addTwoWayCard(QStringLiteral("q"));
        setState(id, State::Review, Now - Day, std::nullopt, PromptKind::Forward);
        setState(id, State::Review, Now - Day + 1, std::nullopt, PromptKind::Reverse);
        QCOMPARE(countsAt().reviewCount, 2);

        const auto card = nextCard();
        QVERIFY(card);
        QCOMPARE(card->kind, PromptKind::Forward);
        QVERIFY(Study::answer(conn(), *card, Grade::Good, noFuzz(), Now, {}, {}));

        QVERIFY(!nextCard(Now + Minute));
        QCOMPARE(countsAt(Now + Minute).reviewCount, 0);
    }

    void learningSiblingNotBuried()
    {
        const qint64 id = addTwoWayCard(QStringLiteral("q"));
        setState(id, State::Review, Now - Day, std::nullopt, PromptKind::Forward);
        setState(id, State::Relearning, Now + Minute, 0, PromptKind::Reverse);

        const auto card = nextCard();
        QVERIFY(card);
        QCOMPARE(card->kind, PromptKind::Forward);
        QVERIFY(Study::answer(conn(), *card, Grade::Good, noFuzz(), Now, {}, {}));

        const auto sibling = nextCard(Now + Minute);
        QVERIFY(sibling);
        QCOMPARE(sibling->kind, PromptKind::Reverse);
        QCOMPARE(countsAt(Now + Minute).learningCount, 1);
    }

    void formatInterval_data()
    {
        QTest::addColumn<qint64>("ms");
        QTest::addColumn<QString>("text");
        QTest::newRow("seconds") << qint64(30'000) << QStringLiteral("<1m");
        QTest::newRow("minute") << Minute << QStringLiteral("1m");
        QTest::newRow("5.5 minutes") << qint64(5.5 * Minute) << QStringLiteral("6m");
        QTest::newRow("hours") << 3 * 3'600'000LL << QStringLiteral("3h");
        QTest::newRow("day") << Day << QStringLiteral("1d");
        QTest::newRow("days") << 8 * Day << QStringLiteral("8d");
        QTest::newRow("months") << 76 * Day << QStringLiteral("2.5mo");
        QTest::newRow("whole months") << 61 * Day << QStringLiteral("2mo");
        QTest::newRow("years") << 438 * Day << QStringLiteral("1.2y");
    }

    void formatInterval()
    {
        QFETCH(qint64, ms);
        QFETCH(QString, text);
        QCOMPARE(Study::formatInterval(ms), text);
    }
};

QTEST_GUILESS_MAIN(TestStudy)
#include "tst_study.moc"
