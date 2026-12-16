#include "Database.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

class TestDatabase : public QObject
{
    Q_OBJECT

  private:
    static int scalar(const Database &db, const QString &sql)
    {
        QSqlQuery q(db.connection());
        if (!q.exec(sql) || !q.next())
            return -1;
        return q.value(0).toInt();
    }

  private slots:
    void createsSchema()
    {
        Database db;
        QVERIFY2(db.open(QStringLiteral(":memory:")), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), Database::SchemaVersion);

        const QStringList tables = db.connection().tables();
        for (const char *name : {"decks", "cards", "prompts", "reviews"})
            QVERIFY2(tables.contains(QLatin1String(name)), name);
    }

    void enforcesForeignKeys()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(!q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
            "VALUES (999, 'q', 'a', 0, 0)")));
    }

    void cascadesDeckDeletion()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) VALUES (1, 'q', 'a', 0, 0)")));
        QVERIFY(q.exec(QStringLiteral("INSERT INTO prompts (card_id, kind) VALUES (1, 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO reviews (prompt_id, reviewed_at, grade, scheduler, state_before) "
            "VALUES (1, 0, 3, 'test', 0)")));
        QVERIFY(q.exec(QStringLiteral("DELETE FROM decks")));
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM cards")), 0);
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM prompts")), 0);
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM reviews")), 0);
    }

    void rejectsInvalidGrade()
    {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) VALUES (1, 'q', 'a', 0, 0)")));
        QVERIFY(q.exec(QStringLiteral("INSERT INTO prompts (card_id, kind) VALUES (1, 0)")));
        QVERIFY(!q.exec(QStringLiteral(
            "INSERT INTO reviews (prompt_id, reviewed_at, grade, scheduler, state_before) "
            "VALUES (1, 0, 5, 'test', 0)")));
    }

    void reopensFileDatabase()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("nested/test.sqlite3"));
        {
            Database db;
            QVERIFY2(db.open(path), qPrintable(db.lastError()));
            QSqlQuery q(db.connection());
            QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('kept', 0)")));
            QVERIFY(q.exec(QStringLiteral("PRAGMA journal_mode")) && q.next());
            QCOMPARE(q.value(0).toString(), QStringLiteral("wal"));
        }
        Database db;
        QVERIFY2(db.open(path), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM decks")), 1);
    }

    void upgradesVersion1()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("v1.sqlite3"));
        {
            Database db;
            QVERIFY2(db.open(path, 1), qPrintable(db.lastError()));
            QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), 1);
            QSqlQuery q(db.connection());
            QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
                "VALUES (1, 'q', 'a', 0, 0)")));
        }
        Database db;
        QVERIFY2(db.open(path), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), Database::SchemaVersion);
        QCOMPARE(scalar(db, QStringLiteral(
                                "SELECT count(*) FROM prompts WHERE state = 0 AND step IS NULL")),
                 1);
    }

    void upgradesVersion2()
    {
        // A scheduled card with two reviews becomes a card with one forward
        // prompt that has the same id, schedule and history.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("v2.sqlite3"));
        {
            Database db;
            QVERIFY2(db.open(path, 2), qPrintable(db.lastError()));
            QSqlQuery q(db.connection());
            QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cards (id, deck_id, front, back, created_at, modified_at, state, step, "
                "due, stability, difficulty, last_review) "
                "VALUES (7, 1, 'q', 'a', 10, 20, 3, 0, 5000, 2.5, 6.5, 4000)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cards (id, deck_id, front, back, created_at, modified_at) "
                "VALUES (8, 1, 'new', 'card', 30, 30)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO reviews (card_id, reviewed_at, grade, duration_ms, scheduler, state_before) "
                "VALUES (7, 1000, 3, 1500, 'fsrs-6', 0), (7, 4000, 1, NULL, 'fsrs-6', 2)")));
        }
        Database db;
        QVERIFY2(db.open(path), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), 3);

        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral(
            "SELECT id, card_id, kind, state, step, due, stability, difficulty, last_review "
            "FROM prompts ORDER BY id")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toLongLong(), 7);
        QCOMPARE(q.value(1).toLongLong(), 7);
        QCOMPARE(q.value(2).toInt(), 0);
        QCOMPARE(q.value(3).toInt(), 3);
        QCOMPARE(q.value(4).toInt(), 0);
        QCOMPARE(q.value(5).toLongLong(), 5000);
        QCOMPARE(q.value(6).toDouble(), 2.5);
        QCOMPARE(q.value(7).toDouble(), 6.5);
        QCOMPARE(q.value(8).toLongLong(), 4000);
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toLongLong(), 8);
        QCOMPARE(q.value(3).toInt(), 0);
        QVERIFY(q.value(5).isNull());
        QVERIFY(!q.next());

        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM reviews WHERE prompt_id = 7")), 2);
        QCOMPARE(scalar(db, QStringLiteral(
                                "SELECT duration_ms FROM reviews WHERE reviewed_at = 1000")),
                 1500);
        QCOMPARE(scalar(db, QStringLiteral("SELECT created_at FROM cards WHERE id = 7")), 10);

        // Scheduling columns are gone from cards, and the cascade still works.
        QVERIFY(!q.exec(QStringLiteral("SELECT state FROM cards")));
        QVERIFY(q.exec(QStringLiteral("DELETE FROM cards WHERE id = 7")));
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM reviews")), 0);
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA foreign_key_check")), -1); // no violations
    }

    void refusesNewerSchema()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("future.sqlite3"));
        {
            Database db;
            QVERIFY(db.open(path));
            QSqlQuery q(db.connection());
            QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = %1").arg(Database::SchemaVersion + 1)));
        }
        Database db;
        QVERIFY(!db.open(path));
        QVERIFY(db.lastError().contains(QStringLiteral("newer")));
        QVERIFY(!db.isOpen());
    }

    void separateInstancesCoexist()
    {
        Database a, b;
        QVERIFY(a.open(QStringLiteral(":memory:")));
        QVERIFY(b.open(QStringLiteral(":memory:")));
        QVERIFY(a.isOpen() && b.isOpen());
    }
};

QTEST_GUILESS_MAIN(TestDatabase)
#include "tst_database.moc"
