#pragma once

#include "Cards.h"
#include "Fsrs.h"

#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

// What a study session shows next, and recording answers. Stateless: every
// call reads the database, so the queue is always current.
//
// Order, as in Anki:
//   1. learning and relearning cards that are due now, earliest first;
//   2. review cards that are due now, earliest first;
//   3. new cards, oldest first, up to the daily limit;
//   4. learning cards due within the learn-ahead window, so a short session
//      does not stall waiting a few minutes for the last card.
struct StudyOptions
{
    int newPerDay = 20;
    qint64 learnAheadMs = 20 * 60'000;
};

// One prompt to study. `front` is what is shown first and `back` the answer,
// already swapped for a reverse prompt.
struct StudyCard
{
    qint64 promptId = 0;
    qint64 cardId = 0;
    PromptKind kind = PromptKind::Forward;
    QString front;
    QString back;
    Fsrs::Memory memory;
};

struct StudyCounts
{
    int newCount = 0;      // new cards still available today
    int learningCount = 0; // learning/relearning cards due within the learn-ahead window
    int reviewCount = 0;   // review cards due now
    // Earliest due time of the learning cards that are not yet in learningCount.
    std::optional<qint64> nextLearningDueMs;

    int total() const
    {
        return newCount + learningCount + reviewCount;
    }
};

namespace Study
{

// Recorded in reviews.scheduler.
inline constexpr char SchedulerName[] = "fsrs-6";

// `dayStartMs` is when the current study day began (local midnight); it
// determines how many new cards have already been introduced today.
bool counts(const QSqlDatabase &db, qint64 deckId, qint64 nowMs, qint64 dayStartMs,
            const StudyOptions &options, StudyCounts &out, QString *error = nullptr);

// Sets `out` to the next card to show, or nullopt when nothing is left.
bool next(const QSqlDatabase &db, qint64 deckId, qint64 nowMs, qint64 dayStartMs,
          const StudyOptions &options, std::optional<StudyCard> &out,
          QString *error = nullptr);

// Schedules `card` with `grade`, updates it and appends to the review log, in
// one transaction. `result`, if given, receives the scheduler's output.
bool answer(const QSqlDatabase &db, const StudyCard &card, Fsrs::Grade grade,
            const Fsrs::Scheduler &scheduler, qint64 nowMs, std::optional<qint64> durationMs,
            const QString &sessionId, Fsrs::ReviewResult *result = nullptr,
            QString *error = nullptr);

// Short human form of an interval, as shown on the answer buttons:
// "<1m", "10m", "3h", "4d", "2.5mo", "1.2y".
QString formatInterval(qint64 ms);

} // namespace Study
