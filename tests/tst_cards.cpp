#include "CardTableModel.h"
#include "Cards.h"
#include "Database.h"
#include "Decks.h"

#include <QSqlQuery>
#include <QTest>

class TestCards : public QObject {
    Q_OBJECT

private:
    Database m_db;
    qint64 m_french = 0;
    qint64 m_german = 0;

    qint64 addCard(qint64 deckId, const QString &front, const QString &back) {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
            "VALUES (:deck, :front, :back, 0, 0)"));
        q.bindValue(QStringLiteral(":deck"), deckId);
        q.bindValue(QStringLiteral(":front"), front);
        q.bindValue(QStringLiteral(":back"), back);
        if (!q.exec())
            return -1;
        return q.lastInsertId().toLongLong();
    }

    QStringList fronts(const CardFilter &filter) {
        QList<CardRow> cards;
        QString error;
        if (!Cards::list(m_db.connection(), filter, cards, &error))
            return {QStringLiteral("error: ") + error};
        QStringList out;
        for (const CardRow &card : cards)
            out << card.front;
        return out;
    }

private slots:
    void initTestCase() {
        QVERIFY(m_db.open(QStringLiteral(":memory:")));
        m_french = *Decks::create(m_db.connection(), QStringLiteral("French"), 0);
        m_german = *Decks::create(m_db.connection(), QStringLiteral("German"), 0);
        QVERIFY(addCard(m_french, QStringLiteral("chat"), QStringLiteral("cat")) > 0);
        QVERIFY(addCard(m_french, QStringLiteral("chien"), QStringLiteral("dog")) > 0);
        QVERIFY(addCard(m_german, QStringLiteral("Hund"), QStringLiteral("dog")) > 0);
        QVERIFY(addCard(m_german, QStringLiteral("100%"), QStringLiteral("hundert_prozent")) > 0);
    }

    void listsAllDecks() {
        QCOMPARE(fronts({}), (QStringList{"chat", "chien", "Hund", "100%"}));
    }

    void filtersByDeck() {
        QCOMPARE(fronts({.deckId = m_french}), (QStringList{"chat", "chien"}));
        QCOMPARE(fronts({.deckId = m_german}), (QStringList{"Hund", "100%"}));
        QCOMPARE(fronts({.deckId = 999}), QStringList{});
    }

    void searchesFrontAndBack() {
        QCOMPARE(fronts({.search = QStringLiteral("dog")}), (QStringList{"chien", "Hund"}));
        QCOMPARE(fronts({.search = QStringLiteral("  CH ")}), (QStringList{"chat", "chien"}));
    }

    void combinesDeckAndSearch() {
        QCOMPARE(fronts({.deckId = m_german, .search = QStringLiteral("dog")}),
                 QStringList{"Hund"});
    }

    void treatsWildcardsLiterally() {
        QCOMPARE(fronts({.search = QStringLiteral("%")}), QStringList{"100%"});
        QCOMPARE(fronts({.search = QStringLiteral("_")}), QStringList{"100%"});
        QCOMPARE(fronts({.search = QStringLiteral("t_p")}), QStringList{"100%"});
        QCOMPARE(fronts({.search = QStringLiteral("\\")}), QStringList{});
    }

    void includesDeckName() {
        QList<CardRow> cards;
        QVERIFY(Cards::list(m_db.connection(), {.deckId = m_german}, cards));
        QCOMPARE(cards.size(), 2);
        QCOMPARE(cards[0].deckName, QStringLiteral("German"));
        QCOMPARE(cards[0].state, 0);
        QVERIFY(!cards[0].due.has_value());
    }

    void createsCard() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        const auto id = Cards::create(db.connection(), deck, QStringLiteral("front\nline 2"),
                                      QStringLiteral("back"), 1234);
        QVERIFY(id);

        QList<CardRow> cards;
        QVERIFY(Cards::list(db.connection(), {.deckId = deck}, cards));
        QCOMPARE(cards.size(), 1);
        QCOMPARE(cards[0].id, *id);
        QCOMPARE(cards[0].front, QStringLiteral("front\nline 2"));
        QCOMPARE(cards[0].back, QStringLiteral("back"));
        QCOMPARE(cards[0].state, 0);
        QVERIFY(!cards[0].due);
        QCOMPARE(cards[0].createdAt, 1234);
        QCOMPARE(cards[0].modifiedAt, 1234);
    }

    void rejectsCardForMissingDeck() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QString error;
        QVERIFY(!Cards::create(db.connection(), 999, QStringLiteral("f"), QStringLiteral("b"), 0,
                               &error));
        QVERIFY(!error.isEmpty());
    }

    void updatesCard() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        const qint64 deck = *Decks::create(db.connection(), QStringLiteral("D"), 0);
        const qint64 id = *Cards::create(db.connection(), deck, QStringLiteral("f"),
                                         QStringLiteral("b"), 100);
        QVERIFY(Cards::update(db.connection(), id, QStringLiteral("new front"),
                              QStringLiteral("new\nback"), 200));

        QList<CardRow> cards;
        QVERIFY(Cards::list(db.connection(), {.deckId = deck}, cards));
        QCOMPARE(cards.size(), 1);
        QCOMPARE(cards[0].front, QStringLiteral("new front"));
        QCOMPARE(cards[0].back, QStringLiteral("new\nback"));
        QCOMPARE(cards[0].deckId, deck);
        QCOMPARE(cards[0].createdAt, 100);
        QCOMPARE(cards[0].modifiedAt, 200);
    }

    void rejectsUpdateOfMissingCard() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QString error;
        QVERIFY(!Cards::update(db.connection(), 999, QStringLiteral("f"), QStringLiteral("b"), 0,
                               &error));
        QVERIFY(!error.isEmpty());
    }

    void modelShowsCards() {
        QList<CardRow> cards;
        QVERIFY(Cards::list(m_db.connection(), {}, cards));
        CardTableModel model;
        model.setCards(cards);
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.data(model.index(0, CardTableModel::FrontColumn)).toString(),
                 QStringLiteral("chat"));
        QCOMPARE(model.data(model.index(2, CardTableModel::DeckColumn)).toString(),
                 QStringLiteral("German"));
        QCOMPARE(model.data(model.index(0, CardTableModel::StateColumn)).toString(),
                 QStringLiteral("New"));
        QCOMPARE(model.data(model.index(0, CardTableModel::DueColumn)).toString(), QString());
    }

    void modelFlattensMultilineText() {
        CardRow row;
        row.front = QStringLiteral("line one\n  line two");
        CardTableModel model;
        model.setCards({row});
        QCOMPARE(model.data(model.index(0, CardTableModel::FrontColumn)).toString(),
                 QStringLiteral("line one line two"));
        QCOMPARE(model.data(model.index(0, CardTableModel::FrontColumn), Qt::ToolTipRole).toString(),
                 row.front);
    }
};

QTEST_GUILESS_MAIN(TestCards)
#include "tst_cards.moc"
