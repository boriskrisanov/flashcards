#include "CardInfo.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace
{

template <typename T>
std::optional<T> optionalValue(const QVariant &v)
{
    if (v.isNull())
        return std::nullopt;
    return v.value<T>();
}

} // namespace

int PromptDetails::lapses() const
{
    return int(std::count_if(reviews.cbegin(), reviews.cend(), [](const ReviewEntry &r)
                             { return r.grade == Fsrs::Grade::Again && r.stateBefore == Fsrs::State::Review; }));
}

qint64 PromptDetails::totalTimeMs() const
{
    qint64 total = 0;
    for (const ReviewEntry &r : reviews)
        total += r.durationMs.value_or(0);
    return total;
}

namespace CardInfo
{

bool load(const QSqlDatabase &db, qint64 cardId, const Fsrs::Scheduler &scheduler,
          CardDetails &out, QString *error)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    auto fail = [&](const QString &message = {})
    {
        if (error)
            *error = message.isEmpty() ? query.lastError().text() : message;
        return false;
    };

    if (!query.prepare(QStringLiteral(R"sql(
            SELECT c.deck_id, d.name, c.front, c.back, c.created_at, c.modified_at
            FROM cards c
            JOIN decks d ON d.id = c.deck_id
            WHERE c.id = :id
        )sql")))
        return fail();
    query.bindValue(QStringLiteral(":id"), cardId);
    if (!query.exec())
        return fail();
    if (!query.next())
        return fail(QStringLiteral("The card no longer exists."));

    CardDetails card;
    card.id = cardId;
    card.deckId = query.value(0).toLongLong();
    card.deckName = query.value(1).toString();
    card.front = query.value(2).toString();
    card.back = query.value(3).toString();
    card.createdAtMs = query.value(4).toLongLong();
    card.modifiedAtMs = query.value(5).toLongLong();

    if (!query.prepare(QStringLiteral(R"sql(
            SELECT id, kind, state, step, stability, difficulty, last_review, due
            FROM prompts
            WHERE card_id = :id
            ORDER BY kind
        )sql")))
        return fail();
    query.bindValue(QStringLiteral(":id"), cardId);
    if (!query.exec())
        return fail();
    while (query.next())
    {
        PromptDetails prompt;
        prompt.id = query.value(0).toLongLong();
        prompt.kind = static_cast<PromptKind>(query.value(1).toInt());
        prompt.memory.state = static_cast<Fsrs::State>(query.value(2).toInt());
        prompt.memory.step = optionalValue<int>(query.value(3));
        prompt.memory.stability = optionalValue<double>(query.value(4));
        prompt.memory.difficulty = optionalValue<double>(query.value(5));
        prompt.memory.lastReviewMs = optionalValue<qint64>(query.value(6));
        prompt.memory.dueMs = optionalValue<qint64>(query.value(7));
        card.prompts.append(prompt);
    }
    if (query.lastError().isValid())
        return fail();

    for (PromptDetails &prompt : card.prompts)
    {
        // Oldest first, so each review can see the one before it.
        if (!query.prepare(QStringLiteral(R"sql(
                SELECT id, reviewed_at, grade, duration_ms, state_before,
                       stability_before, difficulty_before, stability_after, difficulty_after,
                       due_after, scheduler
                FROM reviews
                WHERE prompt_id = :id
                ORDER BY reviewed_at, id
            )sql")))
            return fail();
        query.bindValue(QStringLiteral(":id"), prompt.id);
        if (!query.exec())
            return fail();

        std::optional<qint64> previousMs;
        while (query.next())
        {
            ReviewEntry r;
            r.id = query.value(0).toLongLong();
            r.reviewedAtMs = query.value(1).toLongLong();
            r.grade = static_cast<Fsrs::Grade>(query.value(2).toInt());
            r.durationMs = optionalValue<qint64>(query.value(3));
            r.stateBefore = static_cast<Fsrs::State>(query.value(4).toInt());
            r.stabilityBefore = optionalValue<double>(query.value(5));
            r.difficultyBefore = optionalValue<double>(query.value(6));
            r.stabilityAfter = optionalValue<double>(query.value(7));
            r.difficultyAfter = optionalValue<double>(query.value(8));
            r.dueAfterMs = optionalValue<qint64>(query.value(9));
            r.scheduler = query.value(10).toString();

            // The same calculation the scheduler made at the time.
            Fsrs::Memory before;
            before.stability = r.stabilityBefore;
            before.lastReviewMs = previousMs;
            r.retrievability = scheduler.retrievability(before, r.reviewedAtMs);

            previousMs = r.reviewedAtMs;
            prompt.reviews.prepend(r);
        }
        if (query.lastError().isValid())
            return fail();
    }

    out = std::move(card);
    return true;
}

} // namespace CardInfo
