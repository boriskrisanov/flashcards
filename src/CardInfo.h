#pragma once

#include "Cards.h"
#include "Fsrs.h"

#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

// One row of a prompt's review log.
struct ReviewEntry
{
    qint64 id = 0;
    qint64 reviewedAtMs = 0;
    Fsrs::Grade grade = Fsrs::Grade::Good;
    std::optional<qint64> durationMs;
    Fsrs::State stateBefore = Fsrs::State::New;
    std::optional<double> stabilityBefore, difficultyBefore;
    std::optional<double> stabilityAfter, difficultyAfter;
    std::optional<qint64> dueAfterMs;
    QString scheduler;

    // Probability of recall when this review happened, from the stability
    // after the previous review. nullopt for a prompt's first review.
    std::optional<double> retrievability;

    // Time until the prompt was next due after this review.
    std::optional<qint64> intervalMs() const
    {
        return dueAfterMs ? std::optional(*dueAfterMs - reviewedAtMs) : std::nullopt;
    }
};

// One way the card is asked, with its own schedule and history.
struct PromptDetails
{
    qint64 id = 0;
    PromptKind kind = PromptKind::Forward;
    Fsrs::Memory memory;
    QList<ReviewEntry> reviews; // newest first

    // Times the prompt was forgotten after graduating (Again in review state).
    int lapses() const;
    qint64 totalTimeMs() const;
};

// Everything the card info page shows.
struct CardDetails
{
    qint64 id = 0;
    qint64 deckId = 0;
    QString deckName;
    QString front;
    QString back;
    qint64 createdAtMs = 0;
    qint64 modifiedAtMs = 0;
    QList<PromptDetails> prompts; // in kind order
};

namespace CardInfo
{

// Loads a card, its prompts and their review histories. Fails if the card does not exist.
bool load(const QSqlDatabase &db, qint64 cardId, const Fsrs::Scheduler &scheduler,
          CardDetails &out, QString *error = nullptr);

} // namespace CardInfo
