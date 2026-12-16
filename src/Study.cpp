#include "Study.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace Study
{

namespace
{

template <typename T>
std::optional<T> optionalValue(const QVariant &v)
{
    if (v.isNull())
        return std::nullopt;
    return v.value<T>();
}

QVariant toVariant(const std::optional<double> &v)
{
    return v ? QVariant(*v) : QVariant();
}
QVariant toVariant(const std::optional<qint64> &v)
{
    return v ? QVariant(*v) : QVariant();
}
QVariant toVariant(const std::optional<int> &v)
{
    return v ? QVariant(*v) : QVariant();
}

// New cards whose first review happened since `dayStartMs`.
bool newIntroducedToday(const QSqlDatabase &db, qint64 deckId, qint64 dayStartMs, int &out,
                        QString *error)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare(QStringLiteral(R"sql(
            SELECT count(DISTINCT r.prompt_id)
            FROM reviews r
            JOIN prompts p ON p.id = r.prompt_id
            JOIN cards c ON c.id = p.card_id
            WHERE c.deck_id = :deck AND r.state_before = 0 AND r.reviewed_at >= :day
        )sql")))
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":deck"), deckId);
    query.bindValue(QStringLiteral(":day"), dayStartMs);
    if (!query.exec() || !query.next())
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    out = query.value(0).toInt();
    return true;
}

int newRemaining(const StudyOptions &options, int introducedToday)
{
    return std::max(0, options.newPerDay - introducedToday);
}

// True for a prompt `p` whose sibling was answered since :day (buried).
constexpr char SiblingAnsweredToday[] = R"sql(
    EXISTS (SELECT 1 FROM prompts s JOIN reviews r ON r.prompt_id = s.id
            WHERE s.card_id = p.card_id AND s.id <> p.id AND r.reviewed_at >= :day)
)sql";

// Runs a prompt query with the given condition (a fixed fragment) and bound
// values; sets `out` to its first row. With `bury`, skips prompts whose
// sibling was answered since `dayStartMs`.
bool firstCard(const QSqlDatabase &db, qint64 deckId, const char *condition, const char *order,
               std::optional<qint64> limitMs, bool bury, qint64 dayStartMs,
               std::optional<StudyCard> &out, QString *error)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    QString sql = QStringLiteral(R"sql(
            SELECT p.id, p.card_id, p.kind,
                   CASE p.kind WHEN 0 THEN c.front ELSE c.back END,
                   CASE p.kind WHEN 0 THEN c.back ELSE c.front END,
                   p.state, p.step, p.stability, p.difficulty, p.last_review, p.due
            FROM prompts p
            JOIN cards c ON c.id = p.card_id
            WHERE c.deck_id = :deck AND %1 %2
            ORDER BY %3
            LIMIT 1
        )sql")
                      .arg(QLatin1String(condition),
                           bury ? QStringLiteral("AND NOT ") + QLatin1String(SiblingAnsweredToday)
                                : QString(),
                           QLatin1String(order));
    if (!query.prepare(sql))
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":deck"), deckId);
    if (limitMs)
        query.bindValue(QStringLiteral(":limit"), *limitMs);
    if (bury)
        query.bindValue(QStringLiteral(":day"), dayStartMs);
    if (!query.exec())
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    out.reset();
    if (!query.next())
        return true;

    StudyCard card;
    card.promptId = query.value(0).toLongLong();
    card.cardId = query.value(1).toLongLong();
    card.kind = static_cast<PromptKind>(query.value(2).toInt());
    card.front = query.value(3).toString();
    card.back = query.value(4).toString();
    card.memory.state = static_cast<Fsrs::State>(query.value(5).toInt());
    card.memory.step = optionalValue<int>(query.value(6));
    card.memory.stability = optionalValue<double>(query.value(7));
    card.memory.difficulty = optionalValue<double>(query.value(8));
    card.memory.lastReviewMs = optionalValue<qint64>(query.value(9));
    card.memory.dueMs = optionalValue<qint64>(query.value(10));
    out = card;
    return true;
}

} // namespace

bool counts(const QSqlDatabase &db, qint64 deckId, qint64 nowMs, qint64 dayStartMs,
            const StudyOptions &options, StudyCounts &out, QString *error)
{
    int introduced = 0;
    if (!newIntroducedToday(db, deckId, dayStartMs, introduced, error))
        return false;

    QSqlQuery query(db);
    query.setForwardOnly(true);
    // Buried prompts are left out of the new and review counts, as next() skips them.
    if (!query.prepare(QStringLiteral(R"sql(
            SELECT coalesce(sum(state = 0 AND NOT buried), 0),
                   coalesce(sum(state IN (1, 3) AND due <= :ahead), 0),
                   coalesce(sum(state = 2 AND due <= :now AND NOT buried), 0),
                   min(CASE WHEN state IN (1, 3) AND due > :ahead2 THEN due END)
            FROM (SELECT p.state, p.due, %1 AS buried
                  FROM prompts p
                  JOIN cards c ON c.id = p.card_id
                  WHERE c.deck_id = :deck)
        )sql")
                           .arg(QLatin1String(SiblingAnsweredToday))))
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":ahead"), nowMs + options.learnAheadMs);
    query.bindValue(QStringLiteral(":now"), nowMs);
    query.bindValue(QStringLiteral(":ahead2"), nowMs + options.learnAheadMs);
    query.bindValue(QStringLiteral(":deck"), deckId);
    query.bindValue(QStringLiteral(":day"), dayStartMs);
    if (!query.exec() || !query.next())
    {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    out.newCount = std::min(query.value(0).toInt(), newRemaining(options, introduced));
    out.learningCount = query.value(1).toInt();
    out.reviewCount = query.value(2).toInt();
    out.nextLearningDueMs = optionalValue<qint64>(query.value(3));
    return true;
}

bool next(const QSqlDatabase &db, qint64 deckId, qint64 nowMs, qint64 dayStartMs,
          const StudyOptions &options, std::optional<StudyCard> &out, QString *error)
{
    // 1. Learning cards due now.
    if (!firstCard(db, deckId, "p.state IN (1, 3) AND p.due <= :limit", "p.due, p.id", nowMs,
                   false, dayStartMs, out, error))
        return false;
    if (out)
        return true;

    // 2. Reviews due now.
    if (!firstCard(db, deckId, "p.state = 2 AND p.due <= :limit", "p.due, p.id", nowMs,
                   true, dayStartMs, out, error))
        return false;
    if (out)
        return true;

    // 3. New cards, if today's limit allows.
    int introduced = 0;
    if (!newIntroducedToday(db, deckId, dayStartMs, introduced, error))
        return false;
    if (newRemaining(options, introduced) > 0)
    {
        // By card, then kind: a card's forward prompt comes before its reverse.
        if (!firstCard(db, deckId, "p.state = 0", "p.card_id, p.kind", std::nullopt, true,
                       dayStartMs, out, error))
            return false;
        if (out)
            return true;
    }

    // 4. Learning cards due soon.
    return firstCard(db, deckId, "p.state IN (1, 3) AND p.due <= :limit", "p.due, p.id",
                     nowMs + options.learnAheadMs, false, dayStartMs, out, error);
}

bool answer(const QSqlDatabase &db, const StudyCard &card, Fsrs::Grade grade,
            const Fsrs::Scheduler &scheduler, qint64 nowMs, std::optional<qint64> durationMs,
            const QString &sessionId, Fsrs::ReviewResult *resultOut, QString *error)
{
    const Fsrs::ReviewResult result = scheduler.review(card.memory, grade, nowMs);
    const Fsrs::Memory &before = card.memory;
    const Fsrs::Memory &after = result.after;

    QSqlDatabase conn = db;
    if (!conn.transaction())
    {
        if (error)
            *error = conn.lastError().text();
        return false;
    }
    QSqlQuery query(conn);
    auto fail = [&]
    {
        if (error)
            *error = query.lastError().text();
        conn.rollback();
        return false;
    };

    if (!query.prepare(QStringLiteral(R"sql(
            UPDATE prompts
            SET state = :state, step = :step, due = :due, stability = :stability,
                difficulty = :difficulty, last_review = :last
            WHERE id = :id
        )sql")))
        return fail();
    query.bindValue(QStringLiteral(":state"), static_cast<int>(after.state));
    query.bindValue(QStringLiteral(":step"), toVariant(after.step));
    query.bindValue(QStringLiteral(":due"), toVariant(after.dueMs));
    query.bindValue(QStringLiteral(":stability"), toVariant(after.stability));
    query.bindValue(QStringLiteral(":difficulty"), toVariant(after.difficulty));
    query.bindValue(QStringLiteral(":last"), toVariant(after.lastReviewMs));
    query.bindValue(QStringLiteral(":id"), card.promptId);
    if (!query.exec())
        return fail();
    if (query.numRowsAffected() != 1)
    {
        if (error)
            *error = QStringLiteral("The card no longer exists.");
        conn.rollback();
        return false;
    }

    if (!query.prepare(QStringLiteral(R"sql(
            INSERT INTO reviews (prompt_id, reviewed_at, grade, duration_ms, session_id, scheduler,
                                 state_before, stability_before, difficulty_before,
                                 stability_after, difficulty_after, due_after)
            VALUES (:prompt, :at, :grade, :duration, :session, :scheduler,
                    :state, :s0, :d0, :s1, :d1, :due)
        )sql")))
        return fail();
    query.bindValue(QStringLiteral(":prompt"), card.promptId);
    query.bindValue(QStringLiteral(":at"), nowMs);
    query.bindValue(QStringLiteral(":grade"), static_cast<int>(grade));
    query.bindValue(QStringLiteral(":duration"), toVariant(durationMs));
    query.bindValue(QStringLiteral(":session"),
                    sessionId.isEmpty() ? QVariant() : QVariant(sessionId));
    query.bindValue(QStringLiteral(":scheduler"), QString::fromLatin1(SchedulerName));
    query.bindValue(QStringLiteral(":state"), static_cast<int>(before.state));
    query.bindValue(QStringLiteral(":s0"), toVariant(before.stability));
    query.bindValue(QStringLiteral(":d0"), toVariant(before.difficulty));
    query.bindValue(QStringLiteral(":s1"), toVariant(after.stability));
    query.bindValue(QStringLiteral(":d1"), toVariant(after.difficulty));
    query.bindValue(QStringLiteral(":due"), toVariant(after.dueMs));
    if (!query.exec())
        return fail();

    if (!conn.commit())
    {
        if (error)
            *error = conn.lastError().text();
        conn.rollback();
        return false;
    }
    if (resultOut)
        *resultOut = result;
    return true;
}

QString formatInterval(qint64 ms)
{
    constexpr double Minute = 60'000.0;
    constexpr double Hour = 60 * Minute;
    constexpr double Day = 24 * Hour;
    if (ms < Minute)
        return QStringLiteral("<1m");
    if (ms < Hour)
        return QStringLiteral("%1m").arg(qRound(ms / Minute));
    if (ms < Day)
        return QStringLiteral("%1h").arg(qRound(ms / Hour));
    const double days = ms / Day;
    if (days < 30)
        return QStringLiteral("%1d").arg(qRound(days));
    // One decimal place, without a trailing ".0".
    auto oneDecimal = [](double value)
    {
        QString text = QString::number(value, 'f', 1);
        if (text.endsWith(QLatin1String(".0")))
            text.chop(2);
        return text;
    };
    if (days < 365)
        return oneDecimal(days / 30.4375) + QStringLiteral("mo");
    return oneDecimal(days / 365.25) + QStringLiteral("y");
}

} // namespace Study
