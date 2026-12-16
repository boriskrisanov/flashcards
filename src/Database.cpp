#include "Database.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include <array>
#include <span>

namespace {

// Each entry migrates the schema from version (index) to version (index + 1).
// Never edit a migration that has shipped; append a new one instead.
// QSqlQuery runs one statement at a time, so each migration is a list.
const std::array<std::span<const char *const>, Database::SchemaVersion> &migrations() {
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

    static const std::array<std::span<const char *const>, Database::SchemaVersion> all = {
        std::span<const char *const>(v1),
        std::span<const char *const>(v2),
    };
    return all;
}

QString describe(const QSqlError &error) {
    return error.text().isEmpty() ? QStringLiteral("unknown error") : error.text();
}

} // namespace

Database::Database()
    : m_connectionName(QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

Database::~Database() { close(); }

QString Database::defaultPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("flashcards.sqlite3"));
}

bool Database::open(const QString &path) {
    close();
    m_lastError.clear();

    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")))
        return fail(QStringLiteral("Qt SQLite driver (QSQLITE) is not available"));

    if (path != QLatin1String(":memory:")) {
        const QString dir = QFileInfo(path).absolutePath();
        if (!QDir().mkpath(dir))
            return fail(QStringLiteral("Could not create directory %1").arg(dir));
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(path);
    if (!db.open()) {
        const QString message = describe(db.lastError());
        db = QSqlDatabase();
        close();
        return fail(QStringLiteral("Could not open %1: %2").arg(path, message));
    }

    if (!configure() || !migrate()) {
        const QString message = m_lastError;
        close();
        m_lastError = message;
        return false;
    }
    return true;
}

void Database::close() {
    if (!QSqlDatabase::contains(m_connectionName))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    } // the handle must be gone before removeDatabase
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool Database::isOpen() const {
    return QSqlDatabase::contains(m_connectionName) && connection().isOpen();
}

QSqlDatabase Database::connection() const {
    return QSqlDatabase::database(m_connectionName, false);
}

bool Database::configure() {
    QSqlQuery query(connection());
    for (const char *pragma : {
             "PRAGMA foreign_keys = ON",
             "PRAGMA journal_mode = WAL",  // ignored (stays "memory") for :memory:
             "PRAGMA synchronous = NORMAL", // safe with WAL, much faster commits
         }) {
        if (!query.exec(QString::fromLatin1(pragma)))
            return fail(QStringLiteral("%1 failed: %2").arg(pragma, describe(query.lastError())));
    }
    return true;
}

bool Database::migrate() {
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

    for (int version = current; version < SchemaVersion; ++version) {
        if (!db.transaction())
            return fail(describe(db.lastError()));

        for (const char *statement : migrations()[version]) {
            if (!query.exec(QString::fromUtf8(statement))) {
                const QString message = describe(query.lastError());
                db.rollback();
                return fail(QStringLiteral("Migration to schema version %1 failed: %2")
                                .arg(version + 1)
                                .arg(message));
            }
        }
        // PRAGMA cannot take bound parameters; the value is an int we control.
        if (!query.exec(QStringLiteral("PRAGMA user_version = %1").arg(version + 1))) {
            const QString message = describe(query.lastError());
            db.rollback();
            return fail(message);
        }
        if (!db.commit())
            return fail(describe(db.lastError()));
    }
    return true;
}

bool Database::fail(const QString &message) {
    m_lastError = message;
    return false;
}
