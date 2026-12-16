#include "Database.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

class TestDatabase : public QObject {
    Q_OBJECT

private:
    static int scalar(const Database &db, const QString &sql) {
        QSqlQuery q(db.connection());
        if (!q.exec(sql) || !q.next())
            return -1;
        return q.value(0).toInt();
    }

private slots:
    void createsSchema() {
        Database db;
        QVERIFY2(db.open(QStringLiteral(":memory:")), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), Database::SchemaVersion);

        const QStringList tables = db.connection().tables();
        for (const char *name : {"decks", "cards", "reviews"})
            QVERIFY2(tables.contains(QLatin1String(name)), name);
    }

    void enforcesForeignKeys() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(!q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
            "VALUES (999, 'q', 'a', 0, 0)")));
    }

    void cascadesDeckDeletion() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) VALUES (1, 'q', 'a', 0, 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO reviews (card_id, reviewed_at, grade, scheduler, state_before) "
            "VALUES (1, 0, 3, 'test', 0)")));
        QVERIFY(q.exec(QStringLiteral("DELETE FROM decks")));
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM cards")), 0);
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM reviews")), 0);
    }

    void rejectsInvalidGrade() {
        Database db;
        QVERIFY(db.open(QStringLiteral(":memory:")));
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) VALUES (1, 'q', 'a', 0, 0)")));
        QVERIFY(!q.exec(QStringLiteral(
            "INSERT INTO reviews (card_id, reviewed_at, grade, scheduler, state_before) "
            "VALUES (1, 0, 5, 'test', 0)")));
    }

    void reopensFileDatabase() {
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

    void upgradesVersion1() {
        // Turn a fresh database back into version 1 (no cards.step), with a card in it.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("v1.sqlite3"));
        {
            Database db;
            QVERIFY(db.open(path));
            QSqlQuery q(db.connection());
            QVERIFY(q.exec(QStringLiteral("ALTER TABLE cards DROP COLUMN step")));
            QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = 1")));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO decks (name, created_at) VALUES ('d', 0)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
                "VALUES (1, 'q', 'a', 0, 0)")));
        }
        Database db;
        QVERIFY2(db.open(path), qPrintable(db.lastError()));
        QCOMPARE(scalar(db, QStringLiteral("PRAGMA user_version")), Database::SchemaVersion);
        QCOMPARE(scalar(db, QStringLiteral("SELECT count(*) FROM cards WHERE step IS NULL")), 1);
    }

    void refusesNewerSchema() {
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

    void separateInstancesCoexist() {
        Database a, b;
        QVERIFY(a.open(QStringLiteral(":memory:")));
        QVERIFY(b.open(QStringLiteral(":memory:")));
        QVERIFY(a.isOpen() && b.isOpen());
    }
};

QTEST_GUILESS_MAIN(TestDatabase)
#include "tst_database.moc"
