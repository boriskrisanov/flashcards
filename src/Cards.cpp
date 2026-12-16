#include "Cards.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

namespace Cards {

QString escapeLike(const QString &text) {
    QString escaped;
    escaped.reserve(text.size());
    for (QChar ch : text) {
        if (ch == u'\\' || ch == u'%' || ch == u'_')
            escaped += u'\\';
        escaped += ch;
    }
    return escaped;
}

std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, qint64 nowMs, QString *error) {
    QSqlQuery query(db);
    auto fail = [&] {
        if (error)
            *error = query.lastError().text();
        return std::nullopt;
    };
    // Separate placeholders for the two timestamps: reusing one name is not
    // reliably supported by every Qt SQL driver.
    if (!query.prepare(QStringLiteral(
            "INSERT INTO cards (deck_id, front, back, created_at, modified_at) "
            "VALUES (:deck, :front, :back, :created, :modified)")))
        return fail();
    query.bindValue(QStringLiteral(":deck"), deckId);
    query.bindValue(QStringLiteral(":front"), front);
    query.bindValue(QStringLiteral(":back"), back);
    query.bindValue(QStringLiteral(":created"), nowMs);
    query.bindValue(QStringLiteral(":modified"), nowMs);
    if (!query.exec())
        return fail();
    return query.lastInsertId().toLongLong();
}

bool update(const QSqlDatabase &db, qint64 cardId, const QString &front, const QString &back,
            qint64 nowMs, QString *error) {
    QSqlQuery query(db);
    if (!query.prepare(QStringLiteral(
            "UPDATE cards SET front = :front, back = :back, modified_at = :modified "
            "WHERE id = :id"))) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":front"), front);
    query.bindValue(QStringLiteral(":back"), back);
    query.bindValue(QStringLiteral(":modified"), nowMs);
    query.bindValue(QStringLiteral(":id"), cardId);
    if (!query.exec()) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() != 1) {
        if (error)
            *error = QStringLiteral("The card no longer exists.");
        return false;
    }
    return true;
}

bool list(const QSqlDatabase &db, const CardFilter &filter, QList<CardRow> &out, QString *error) {
    // The WHERE clause is assembled from fixed fragments only; every value
    // that comes from the user is bound.
    QStringList conditions;
    if (filter.deckId)
        conditions << QStringLiteral("c.deck_id = :deck");
    const QString search = filter.search.trimmed();
    if (!search.isEmpty()) {
        conditions << QStringLiteral(
            "(c.front LIKE :front ESCAPE '\\' OR c.back LIKE :back ESCAPE '\\')");
    }

    QString sql = QStringLiteral(R"sql(
        SELECT c.id, c.deck_id, d.name, c.front, c.back, c.state, c.due,
               c.created_at, c.modified_at
        FROM cards c
        JOIN decks d ON d.id = c.deck_id
    )sql");
    if (!conditions.isEmpty())
        sql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));
    sql += QStringLiteral(" ORDER BY c.id");

    QSqlQuery query(db);
    query.setForwardOnly(true);
    auto fail = [&] {
        if (error)
            *error = query.lastError().text();
        return false;
    };

    if (!query.prepare(sql))
        return fail();
    if (filter.deckId)
        query.bindValue(QStringLiteral(":deck"), *filter.deckId);
    if (!search.isEmpty()) {
        // SQLite's LIKE ignores case for ASCII letters only.
        const QString pattern = u'%' + escapeLike(search) + u'%';
        query.bindValue(QStringLiteral(":front"), pattern);
        query.bindValue(QStringLiteral(":back"), pattern);
    }
    if (!query.exec())
        return fail();

    QList<CardRow> cards;
    while (query.next()) {
        CardRow row;
        row.id = query.value(0).toLongLong();
        row.deckId = query.value(1).toLongLong();
        row.deckName = query.value(2).toString();
        row.front = query.value(3).toString();
        row.back = query.value(4).toString();
        row.state = query.value(5).toInt();
        if (!query.value(6).isNull())
            row.due = query.value(6).toLongLong();
        row.createdAt = query.value(7).toLongLong();
        row.modifiedAt = query.value(8).toLongLong();
        cards.append(std::move(row));
    }
    if (query.lastError().isValid())
        return fail();
    out = std::move(cards);
    return true;
}

} // namespace Cards
