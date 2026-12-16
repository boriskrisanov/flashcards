#include "Database.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <array>
#include <span>

namespace
{

// Each entry migrates the schema from version (index) to version (index + 1).
// Never edit a migration that has shipped; append a new one instead.
// QSqlQuery runs one statement at a time, so each migration is a list.
const std::array<std::span<const char *const>, Database::SchemaVersion> &migrations()
{
    static constexpr const char *v1[] = {
        R"sql(
        CREATE TABLE decks (
            id          INTEGER PRIMARY KEY,
            name        TEXT    NOT NULL UNIQUE,
            created_at  INTEGER NOT NULL
        ) STRICT
        )sql",

        // Scheduling fields are a cache: they can be rebuilt from `reviews`.
        // state: 0 = new, 1 = learning, 2 = review, 3 = relearning.
        R"sql(
        CREATE TABLE cards (
            id           INTEGER PRIMARY KEY,
            deck_id      INTEGER NOT NULL REFERENCES decks(id) ON DELETE CASCADE,
            front        TEXT    NOT NULL,
            back         TEXT    NOT NULL,
            created_at   INTEGER NOT NULL,
            modified_at  INTEGER NOT NULL,
            state        INTEGER NOT NULL DEFAULT 0 CHECK (state BETWEEN 0 AND 3),
            due          INTEGER,
            stability    REAL,
            difficulty   REAL,
            last_review  INTEGER
        ) STRICT
        )sql",
        "CREATE INDEX cards_deck_due ON cards(deck_id, due)",

        // Append-only review log: the source of truth for scheduling,
        // parameter optimisation and statistics.
        // grade: 1 = again, 2 = hard, 3 = good, 4 = easy.
        R"sql(
        CREATE TABLE reviews (
            id                 INTEGER PRIMARY KEY,
            card_id            INTEGER NOT NULL REFERENCES cards(id) ON DELETE CASCADE,
            reviewed_at        INTEGER NOT NULL,
            grade              INTEGER NOT NULL CHECK (grade BETWEEN 1 AND 4),
            duration_ms        INTEGER,
            session_id         TEXT,
            scheduler          TEXT    NOT NULL,
            state_before       INTEGER NOT NULL,
            stability_before   REAL,
            difficulty_before  REAL,
            stability_after    REAL,
            difficulty_after   REAL,
            due_after          INTEGER
        ) STRICT
        )sql",
        "CREATE INDEX reviews_card_time ON reviews(card_id, reviewed_at)",
        "CREATE INDEX reviews_time ON reviews(reviewed_at)",
    };

    static constexpr const char *v2[] = {
        // Index into the learning or relearning steps while a card is in
        // state 1 or 3; NULL otherwise.
        "ALTER TABLE cards ADD COLUMN step INTEGER",
    };

    // Cards keep their content; scheduling moves to prompts, the ways a card
    // is asked. Each existing card gets one forward prompt with the card's id,
    // so review history carries over unchanged.
    static constexpr const char *v3[] = {
        // kind: 0 = forward (front -> back), 1 = reverse (back -> front).
        // state: 0 = new, 1 = learning, 2 = review, 3 = relearning.
        // step: index into the (re)learning steps in states 1 and 3, else NULL.
        R"sql(
        CREATE TABLE prompts (
            id           INTEGER PRIMARY KEY,
            card_id      INTEGER NOT NULL REFERENCES cards(id) ON DELETE CASCADE,
            kind         INTEGER NOT NULL CHECK (kind IN (0, 1)),
            state        INTEGER NOT NULL DEFAULT 0 CHECK (state BETWEEN 0 AND 3),
            step         INTEGER,
            due          INTEGER,
            stability    REAL,
            difficulty   REAL,
            last_review  INTEGER,
            UNIQUE (card_id, kind)
        ) STRICT
        )sql",
        R"sql(
        INSERT INTO prompts (id, card_id, kind, state, step, due, stability, difficulty, last_review)
        SELECT id, id, 0, state, step, due, stability, difficulty, last_review FROM cards
        )sql",
        "CREATE INDEX prompts_due ON prompts(due)",

        // A foreign key cannot be altered, so reviews is rebuilt to point at
        // prompts. Prompt ids equal the old card ids, so rows copy as they are.
        R"sql(
        CREATE TABLE reviews_new (
            id                 INTEGER PRIMARY KEY,
            prompt_id          INTEGER NOT NULL REFERENCES prompts(id) ON DELETE CASCADE,
            reviewed_at        INTEGER NOT NULL,
            grade              INTEGER NOT NULL CHECK (grade BETWEEN 1 AND 4),
            duration_ms        INTEGER,
            session_id         TEXT,
            scheduler          TEXT    NOT NULL,
            state_before       INTEGER NOT NULL,
            stability_before   REAL,
            difficulty_before  REAL,
            stability_after    REAL,
            difficulty_after   REAL,
            due_after          INTEGER
        ) STRICT
        )sql",
        R"sql(
        INSERT INTO reviews_new (id, prompt_id, reviewed_at, grade, duration_ms, session_id,
                                 scheduler, state_before, stability_before, difficulty_before,
                                 stability_after, difficulty_after, due_after)
        SELECT id, card_id, reviewed_at, grade, duration_ms, session_id,
               scheduler, state_before, stability_before, difficulty_before,
               stability_after, difficulty_after, due_after
        FROM reviews
        )sql",
        "DROP TABLE reviews",
        "ALTER TABLE reviews_new RENAME TO reviews",
        "CREATE INDEX reviews_prompt_time ON reviews(prompt_id, reviewed_at)",
        "CREATE INDEX reviews_time ON reviews(reviewed_at)",

        "DROP INDEX cards_deck_due",
        "CREATE INDEX cards_deck ON cards(deck_id)",
        "ALTER TABLE cards DROP COLUMN state",
        "ALTER TABLE cards DROP COLUMN step",
        "ALTER TABLE cards DROP COLUMN due",
        "ALTER TABLE cards DROP COLUMN stability",
        "ALTER TABLE cards DROP COLUMN difficulty",
        "ALTER TABLE cards DROP COLUMN last_review",
    };

    static const std::array<std::span<const char *const>, Database::SchemaVersion> all = {
        std::span<const char *const>(v1),
        std::span<const char *const>(v2),
        std::span<const char *const>(v3),
    };
    return all;
}

QString describe(const QSqlError &error)
{
    return error.text().isEmpty() ? QStringLiteral("unknown error") : error.text();
}

} // namespace

Database::Database()
    : m_connectionName(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

Database::~Database()
{
    close();
}

QString Database::defaultPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("flashcards.sqlite3"));
}

bool Database::open(const QString &path, int targetVersion)
{
    close();
    m_lastError.clear();

    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")))
        return fail(QStringLiteral("Qt SQLite driver (QSQLITE) is not available"));

    if (path != QLatin1String(":memory:"))
    {
        const QString dir = QFileInfo(path).absolutePath();
        if (!QDir().mkpath(dir))
            return fail(QStringLiteral("Could not create directory %1").arg(dir));
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(path);
    if (!db.open())
    {
        const QString message = describe(db.lastError());
        db = QSqlDatabase();
        close();
        return fail(QStringLiteral("Could not open %1: %2").arg(path, message));
    }

    if (!configure() || !migrate(std::clamp(targetVersion, 0, int(SchemaVersion))))
    {
        const QString message = m_lastError;
        close();
        m_lastError = message;
        return false;
    }
    return true;
}

void Database::close()
{
    if (!QSqlDatabase::contains(m_connectionName))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    } // the handle must be gone before removeDatabase
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool Database::isOpen() const
{
    return QSqlDatabase::contains(m_connectionName) && connection().isOpen();
}

QSqlDatabase Database::connection() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool Database::configure()
{
    QSqlQuery query(connection());
    for (const char *pragma : {
             "PRAGMA foreign_keys = ON",
             "PRAGMA journal_mode = WAL",   // ignored (stays "memory") for :memory:
             "PRAGMA synchronous = NORMAL", // safe with WAL, much faster commits
         })
    {
        if (!query.exec(QString::fromLatin1(pragma)))
            return fail(QStringLiteral("%1 failed: %2").arg(pragma, describe(query.lastError())));
    }
    return true;
}

bool Database::migrate(int targetVersion)
{
    QSqlDatabase db = connection();
    QSqlQuery query(db);

    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(QStringLiteral("Could not read schema version: %1").arg(describe(query.lastError())));
    const int current = query.value(0).toInt();
    query.finish();

    if (current > SchemaVersion)
        return fail(QStringLiteral("Database schema version %1 is newer than this app supports (%2)")
                        .arg(current)
                        .arg(SchemaVersion));

    for (int version = current; version < targetVersion; ++version)
    {
        if (!db.transaction())
            return fail(describe(db.lastError()));

        for (const char *statement : migrations()[version])
        {
            if (!query.exec(QString::fromUtf8(statement)))
            {
                const QString message = describe(query.lastError());
                db.rollback();
                return fail(QStringLiteral("Migration to schema version %1 failed: %2")
                                .arg(version + 1)
                                .arg(message));
            }
        }
        // PRAGMA cannot take bound parameters; the value is an int we control.
        if (!query.exec(QStringLiteral("PRAGMA user_version = %1").arg(version + 1)))
        {
            const QString message = describe(query.lastError());
            db.rollback();
            return fail(message);
        }
        if (!db.commit())
            return fail(describe(db.lastError()));
    }
    return true;
}

bool Database::fail(const QString &message)
{
    m_lastError = message;
    return false;
}
