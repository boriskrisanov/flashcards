#pragma once

#include <QSqlDatabase>
#include <QString>

// Owns the app's SQLite connection and keeps its schema up to date.
//
// All timestamps are stored as INTEGER milliseconds since the Unix epoch (UTC).
class Database
{
  public:
    // The newest schema version this build knows how to create.
    static constexpr int SchemaVersion = 3;

    Database();
    ~Database();

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    // Opens (creating if needed) the database at `path` and migrates it to
    // SchemaVersion. Pass ":memory:" for a throwaway in-memory database.
    // Returns false on failure; see lastError().
    // `targetVersion` is for tests that need an older schema to upgrade.
    bool open(const QString &path, int targetVersion = SchemaVersion);
    void close();

    bool isOpen() const;
    QString lastError() const
    {
        return m_lastError;
    }

    // The connection, for use with QSqlQuery. Only valid while open.
    QSqlDatabase connection() const;

    // Default location: <AppDataLocation>/flashcards.sqlite3
    static QString defaultPath();

  private:
    bool configure();
    bool migrate(int targetVersion);
    bool fail(const QString &message);

    QString m_connectionName;
    QString m_lastError;
};
