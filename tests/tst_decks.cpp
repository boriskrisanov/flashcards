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
};

QTEST_GUILESS_MAIN(TestDecks)
#include "tst_decks.moc"
