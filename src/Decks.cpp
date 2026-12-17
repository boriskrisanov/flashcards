#include "Decks.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace
{

bool fail(QString *error, const QSqlQuery &query)
{
    if (error)
        *error = query.lastError().text();
    return false;
}

} // namespace

namespace Decks
{

bool list(const QSqlDatabase &db, qint64 nowMs, QList<DeckSummary> &out, QString *error)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    // New and due count prompts, total counts cards. state 0 = new; see the
    // prompts table in Database.cpp.
    if (!query.prepare(QStringLiteral(R"sql(
        SELECT d.id,
               d.name,
               coalesce(sum(p.state = 0), 0),
               coalesce(sum(p.state <> 0 AND p.due <= :now), 0),
               count(DISTINCT c.id)
        FROM decks d
        LEFT JOIN cards c ON c.deck_id = d.id
        LEFT JOIN prompts p ON p.card_id = c.id
        GROUP BY d.id
        ORDER BY d.name COLLATE NOCASE, d.id
    )sql")))
        return fail(error, query);
    query.bindValue(QStringLiteral(":now"), nowMs);
    if (!query.exec())
        return fail(error, query);

    QList<DeckSummary> decks;
    while (query.next())
    {
        decks.append(DeckSummary{
            .id = query.value(0).toLongLong(),
            .name = query.value(1).toString(),
            .newCount = query.value(2).toInt(),
            .dueCount = query.value(3).toInt(),
            .totalCount = query.value(4).toInt(),
        });
    }
    if (query.lastError().isValid())
        return fail(error, query);
    out = std::move(decks);
    return true;
}

std::optional<qint64> create(const QSqlDatabase &db, const QString &name, qint64 nowMs,
                             QString *error)
{
    QSqlQuery query(db);
    if (!query.prepare(QStringLiteral("INSERT INTO decks (name, created_at) VALUES (:name, :now)")))
    {
        fail(error, query);
        return std::nullopt;
    }
    query.bindValue(QStringLiteral(":name"), name);
    query.bindValue(QStringLiteral(":now"), nowMs);
    if (!query.exec())
    {
        fail(error, query);
        return std::nullopt;
    }
    return query.lastInsertId().toLongLong();
}

bool remove(const QSqlDatabase &db, qint64 deckId, std::optional<qint64> moveCardsTo,
            QString *error)
{
    if (moveCardsTo == deckId)
    {
        if (error)
            *error = QStringLiteral("Cannot move cards into the deck being deleted");
        return false;
    }

    QSqlDatabase connection = db;
    if (!connection.transaction())
    {
        if (error)
            *error = connection.lastError().text();
        return false;
    }
    QSqlQuery query(db);
    const auto rollback = [&]
    {
        fail(error, query);
        connection.rollback();
        return false;
    };

    if (moveCardsTo)
    {
        if (!query.prepare(QStringLiteral("UPDATE cards SET deck_id = :to WHERE deck_id = :deck")))
            return rollback();
        query.bindValue(QStringLiteral(":to"), *moveCardsTo);
        query.bindValue(QStringLiteral(":deck"), deckId);
        if (!query.exec())
            return rollback();
    }

    // Explicit rather than relying on ON DELETE CASCADE: only cards whose deck
    // is this one go. Their prompts and reviews cascade from the card.
    if (!query.prepare(QStringLiteral("DELETE FROM cards WHERE deck_id = :deck")))
        return rollback();
    query.bindValue(QStringLiteral(":deck"), deckId);
    if (!query.exec())
        return rollback();

    if (!query.prepare(QStringLiteral("DELETE FROM decks WHERE id = :deck")))
        return rollback();
    query.bindValue(QStringLiteral(":deck"), deckId);
    if (!query.exec())
        return rollback();
    if (query.numRowsAffected() != 1)
    {
        connection.rollback();
        if (error)
            *error = QStringLiteral("No deck with id %1").arg(deckId);
        return false;
    }

    if (!connection.commit())
    {
        if (error)
            *error = connection.lastError().text();
        connection.rollback();
        return false;
    }
    return true;
}

bool seedIfEmpty(const QSqlDatabase &db, qint64 nowMs, QString *error)
{
    QSqlQuery query(db);
    // A single statement, so it cannot half-apply.
    if (!query.prepare(QStringLiteral(
            "INSERT INTO decks (name, created_at) "
            "SELECT :name, :now WHERE NOT EXISTS (SELECT 1 FROM decks)")))
        return fail(error, query);
    query.bindValue(QStringLiteral(":name"), QString::fromLatin1(DefaultDeckName));
    query.bindValue(QStringLiteral(":now"), nowMs);
    return query.exec() || fail(error, query);
}

} // namespace Decks
