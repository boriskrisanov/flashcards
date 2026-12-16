#include "Decks.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {

bool fail(QString *error, const QSqlQuery &query) {
    if (error)
        *error = query.lastError().text();
    return false;
}

} // namespace

namespace Decks {

bool list(const QSqlDatabase &db, qint64 nowMs, QList<DeckSummary> &out, QString *error) {
    QSqlQuery query(db);
    query.setForwardOnly(true);
    // state 0 = new; see the cards table in Database.cpp.
    if (!query.prepare(QStringLiteral(R"sql(
        SELECT d.id,
               d.name,
               coalesce(sum(c.state = 0), 0),
               coalesce(sum(c.state <> 0 AND c.due <= :now), 0),
               count(c.id)
        FROM decks d
        LEFT JOIN cards c ON c.deck_id = d.id
        GROUP BY d.id
        ORDER BY d.name COLLATE NOCASE, d.id
    )sql")))
        return fail(error, query);
    query.bindValue(QStringLiteral(":now"), nowMs);
    if (!query.exec())
        return fail(error, query);

    QList<DeckSummary> decks;
    while (query.next()) {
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
                             QString *error) {
    QSqlQuery query(db);
    if (!query.prepare(QStringLiteral("INSERT INTO decks (name, created_at) VALUES (:name, :now)"))) {
        fail(error, query);
        return std::nullopt;
    }
    query.bindValue(QStringLiteral(":name"), name);
    query.bindValue(QStringLiteral(":now"), nowMs);
    if (!query.exec()) {
        fail(error, query);
        return std::nullopt;
    }
    return query.lastInsertId().toLongLong();
}

bool seedIfEmpty(const QSqlDatabase &db, qint64 nowMs, QString *error) {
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
