#include "Database.h"
#include "Decks.h"

#include <QSqlQuery>
#include <QTest>

#include <utility>

class TestDecks : public QObject
{
    Q_OBJECT

  private:
    // Adds a card with one prompt per (state, due) pair.
    static void addCard(const Database &db, qint64 deckId,
                        const QList<std::pair<int, QVariant>> &prompts)
    {
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral(
                           "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
                           "VALUES (%1, 'q', 'a', 0, 0)")
                           .arg(deckId)));
        const qint64 cardId = q.lastInsertId().toLongLong();
        QVERIFY(q.prepare(QStringLiteral(
            "INSERT INTO prompts (card_id, kind, state, due) VALUES (:card, :kind, :state, :due)")));
        for (int kind = 0; kind < prompts.size(); ++kind)
        {
            q.bindValue(QStringLiteral(":card"), cardId);
            q.bindValue(QStringLiteral(":kind"), kind);
            q.bindValue(QStringLiteral(":state"), prompts[kind].first);
            q.bindValue(QStringLiteral(":due"), prompts[kind].second);
            QVERIFY(q.exec());
        }
    }
    static void addCard(const Database &db, qint64 deckId, int state, QVariant due)
    {
        addCard(db, deckId, {{state, due}});
    }

    static int count(const Database &db, const QString &sql)
    {
        QSqlQuery q(db.connection());
        if (!q.exec(sql) || !q.next())
            return -1;
        return q.value(0).toInt();
    }
    static int cardsIn(const Database &db, qint64 deckId)
    {
        return count(db, QStringLiteral("SELECT count(*) FROM cards WHERE deck_id = %1").arg(deckId));
    }
    static void addReviewsForAllPrompts(const Database &db)
    {
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO reviews (prompt_id, reviewed_at, grade, scheduler, state_before) "
            "SELECT id, 0, 3, 'test', 0 FROM prompts")));
    }

  private slots:
    void seedsOnlyWhenEmpty()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QVERIFY(Decks::seedIfEmpty(db.connection(), 0));
        QVERIFY(Decks::seedIfEmpty(db.connection(), 0));

        QList<DeckSummary> decks;
        QVERIFY(Decks::list(db.connection(), 0, decks));
        QCOMPARE(decks.size(), 1);
        QCOMPARE(decks[0].name, QStringLiteral("Default"));
        QCOMPARE(decks[0].totalCount, 0);
    }

    void doesNotSeedWhenDecksExist()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QVERIFY(Decks::create(db.connection(), QStringLiteral("Mine"), 0));
        QVERIFY(Decks::seedIfEmpty(db.connection(), 0));

        QList<DeckSummary> decks;
        QVERIFY(Decks::list(db.connection(), 0, decks));
        QCOMPARE(decks.size(), 1);
        QCOMPARE(decks[0].name, QStringLiteral("Mine"));
    }

    void sortsByNameIgnoringCase()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        for (const char *name : {"beta", "Alpha", "gamma"})
            QVERIFY(Decks::create(db.connection(), QString::fromLatin1(name), 0));

        QList<DeckSummary> decks;
        QVERIFY(Decks::list(db.connection(), 0, decks));
        QCOMPARE(decks.size(), 3);
        QCOMPARE(decks[0].name, QStringLiteral("Alpha"));
        QCOMPARE(decks[1].name, QStringLiteral("beta"));
        QCOMPARE(decks[2].name, QStringLiteral("gamma"));
    }

    void rejectsDuplicateName()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QVERIFY(Decks::create(db.connection(), QStringLiteral("A"), 0));
        QString error;
        QVERIFY(!Decks::create(db.connection(), QStringLiteral("A"), 0, &error));
        QVERIFY(!error.isEmpty());
    }

    void countsCards()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        const qint64 now = 1000;
        addCard(db, deck, 0, QVariant());                   // new
        addCard(db, deck, 0, QVariant());                   // new
        addCard(db, deck, 2, now - 1);                      // review, due
        addCard(db, deck, 1, now);                          // learning, due exactly now
        addCard(db, deck, 2, now + 1);                      // review, not yet due
        addCard(db, deck, {{2, now - 1}, {0, QVariant()}}); // two-way: one due, one new

        QList<DeckSummary> decks;
        QVERIFY(Decks::list(db.connection(), now, decks));
        QCOMPARE(decks.size(), 1);
        QCOMPARE(decks[0].newCount, 3);   // prompts
        QCOMPARE(decks[0].dueCount, 3);   // prompts
        QCOMPARE(decks[0].totalCount, 6); // cards
    }

    void removeDeletesOnlyThisDecksCards()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 doomed = *Decks::create(db.connection(), QStringLiteral("Doomed"), 0);
        const qint64 other = *Decks::create(db.connection(), QStringLiteral("Other"), 0);
        addCard(db, doomed, {{0, QVariant()}, {0, QVariant()}});
        addCard(db, doomed, 0, QVariant());
        addCard(db, other, {{0, QVariant()}, {0, QVariant()}});
        addReviewsForAllPrompts(db);

        QString error;
        QVERIFY2(Decks::remove(db.connection(), doomed, std::nullopt, &error), qPrintable(error));

        QList<DeckSummary> decks;
        QVERIFY(Decks::list(db.connection(), 0, decks));
        QCOMPARE(decks.size(), 1);
        QCOMPARE(decks[0].id, other);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM cards")), 1);
        QCOMPARE(cardsIn(db, other), 1);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM prompts")), 2);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM reviews")), 2);
    }

    void removeCanMoveCardsToAnotherDeck()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 doomed = *Decks::create(db.connection(), QStringLiteral("Doomed"), 0);
        const qint64 other = *Decks::create(db.connection(), QStringLiteral("Other"), 0);
        addCard(db, doomed, {{0, QVariant()}, {0, QVariant()}});
        addCard(db, other, 0, QVariant());
        addReviewsForAllPrompts(db);

        QString error;
        QVERIFY2(Decks::remove(db.connection(), doomed, other, &error), qPrintable(error));

        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM decks")), 1);
        QCOMPARE(cardsIn(db, other), 2);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM prompts")), 3);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM reviews")), 3);
    }

    void removeRejectsMovingIntoItself()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        addCard(db, deck, 0, QVariant());

        QString error;
        QVERIFY(!Decks::remove(db.connection(), deck, deck, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(cardsIn(db, deck), 1);
    }

    void removeFailsForMissingDeck()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        QString error;
        QVERIFY(!Decks::remove(db.connection(), deck + 100, std::nullopt, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM decks")), 1);
    }

    void failedMoveKeepsEverything()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        addCard(db, deck, 0, QVariant());

        // No such target deck: the foreign key rejects the move, and nothing
        // may be deleted.
        QVERIFY(!Decks::remove(db.connection(), deck, deck + 100));
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM decks")), 1);
        QCOMPARE(cardsIn(db, deck), 1);
        QCOMPARE(count(db, QStringLiteral("SELECT count(*) FROM prompts")), 1);
    }
};

QTEST_GUILESS_MAIN(TestDecks)
#include "tst_decks.moc"
