#include "Cards.h"

#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

std::optional<qint64> CardRow::due() const
{
    std::optional<qint64> earliest;
    for (const PromptSummary &prompt : prompts)
    {
        if (prompt.due && (!earliest || *prompt.due < *earliest))
            earliest = prompt.due;
    }
    return earliest;
}

namespace Cards
{

QString escapeLike(const QString &text)
{
    QString escaped;
    escaped.reserve(text.size());
    for (QChar ch : text)
    {
        if (ch == u'\\' || ch == u'%' || ch == u'_')
            escaped += u'\\';
        escaped += ch;
    }
    return escaped;
}

std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, const QList<PromptKind> &kinds, qint64 nowMs,
                             QString *error)
{
    if (kinds.isEmpty())
    {
        if (error)
            *error = QStringLiteral("A card needs at least one prompt.");
        return std::nullopt;
    }

    QSqlDatabase conn = db;
    if (!conn.transaction())
    {
        if (error)
            *error = conn.lastError().text();
        return std::nullopt;
    }
    QSqlQuery query(conn);
    auto fail = [&]() -> std::optional<qint64>
    {
        if (error)
            *error = query.lastError().text();
        conn.rollback();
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
    const qint64 cardId = query.lastInsertId().toLongLong();

    if (!query.prepare(QStringLiteral("INSERT INTO prompts (card_id, kind) VALUES (:card, :kind)")))
        return fail();
    for (PromptKind kind : kinds)
    {
        query.bindValue(QStringLiteral(":card"), cardId);
        query.bindValue(QStringLiteral(":kind"), static_cast<int>(kind));
        if (!query.exec())
            return fail();
    }

    if (!conn.commit())
    {
        if (error)
            *error = conn.lastError().text();
        conn.rollback();
        return std::nullopt;
    }
    return cardId;
}

std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, qint64 nowMs, QString *error)
{
    return create(db, deckId, front, back, {PromptKind::Forward}, nowMs, error);
}

bool update(const QSqlDatabase &db, qint64 cardId, const QString &front, const QString &back,
            qint64 nowMs, QString *error)
{
    QSqlQuery query(db);
    if (!query.prepare(QStringLiteral(
            "UPDATE cards SET front = :front, back = :back, modified_at = :modified "
            "WHERE id = :id")))
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":front"), front);
    query.bindValue(QStringLiteral(":back"), back);
    query.bindValue(QStringLiteral(":modified"), nowMs);
    query.bindValue(QStringLiteral(":id"), cardId);
    if (!query.exec())
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() != 1)
    {
        if (error)
            *error = QStringLiteral("The card no longer exists.");
        return false;
    }
    return true;
}

bool list(const QSqlDatabase &db, const CardFilter &filter, QList<CardRow> &out, QString *error)
{
    // The WHERE clause is assembled from fixed fragments only; every value
    // that comes from the user is bound.
    QStringList conditions;
    if (filter.deckId)
        conditions << QStringLiteral("c.deck_id = :deck");
    const QString search = filter.search.trimmed();
    if (!search.isEmpty())
    {
        conditions << QStringLiteral(
            "(c.front LIKE :front ESCAPE '\\' OR c.back LIKE :back ESCAPE '\\')");
    }

    QString sql = QStringLiteral(R"sql(
        SELECT c.id, c.deck_id, d.name, c.front, c.back, c.created_at, c.modified_at
        FROM cards c
        JOIN decks d ON d.id = c.deck_id
    )sql");
    if (!conditions.isEmpty())
        sql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));
    sql += QStringLiteral(" ORDER BY c.id");

    QSqlQuery query(db);
    query.setForwardOnly(true);
    auto fail = [&]
    {
        if (error)
            *error = query.lastError().text();
        return false;
    };

    auto bindValues = [&]
    {
        if (filter.deckId)
            query.bindValue(QStringLiteral(":deck"), *filter.deckId);
        if (!search.isEmpty())
        {
            // SQLite's LIKE ignores case for ASCII letters only.
            const QString pattern = u'%' + escapeLike(search) + u'%';
            query.bindValue(QStringLiteral(":front"), pattern);
            query.bindValue(QStringLiteral(":back"), pattern);
        }
    };

    if (!query.prepare(sql))
        return fail();
    bindValues();
    if (!query.exec())
        return fail();

    QList<CardRow> cards;
    while (query.next())
    {
        CardRow row;
        row.id = query.value(0).toLongLong();
        row.deckId = query.value(1).toLongLong();
        row.deckName = query.value(2).toString();
        row.front = query.value(3).toString();
        row.back = query.value(4).toString();
        row.createdAt = query.value(5).toLongLong();
        row.modifiedAt = query.value(6).toLongLong();
        cards.append(std::move(row));
    }
    if (query.lastError().isValid())
        return fail();

    // Prompts of the listed cards, through the same conditions.
    QHash<qint64, qsizetype> rowOf;
    for (qsizetype i = 0; i < cards.size(); ++i)
        rowOf.insert(cards[i].id, i);
    QString promptSql = QStringLiteral(R"sql(
        SELECT p.card_id, p.id, p.kind, p.state, p.due
        FROM prompts p
        JOIN cards c ON c.id = p.card_id
    )sql");
    if (!conditions.isEmpty())
        promptSql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));
    promptSql += QStringLiteral(" ORDER BY p.card_id, p.kind");
    if (!query.prepare(promptSql))
        return fail();
    bindValues();
    if (!query.exec())
        return fail();
    while (query.next())
    {
        const auto it = rowOf.constFind(query.value(0).toLongLong());
        if (it == rowOf.cend())
            continue; // added between the two queries
        PromptSummary prompt;
        prompt.id = query.value(1).toLongLong();
        prompt.kind = static_cast<PromptKind>(query.value(2).toInt());
        prompt.state = query.value(3).toInt();
        if (!query.value(4).isNull())
            prompt.due = query.value(4).toLongLong();
        cards[*it].prompts.append(prompt);
    }
    if (query.lastError().isValid())
        return fail();

    out = std::move(cards);
    return true;
}

} // namespace Cards
