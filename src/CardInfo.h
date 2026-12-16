#pragma once

#include "Fsrs.h"

#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

// One row of a card's review log.
struct ReviewEntry {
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
    // after the previous review. nullopt for a card's first review.
    std::optional<double> retrievability;

    // Time until the card was next due after this review.
    std::optional<qint64> intervalMs() const {
        return dueAfterMs ? std::optional(*dueAfterMs - reviewedAtMs) : std::nullopt;
    }
};

// Everything the card info page shows.
struct CardDetails {
    qint64 id = 0;
    qint64 deckId = 0;
    QString deckName;
    QString front;
    QString back;
    qint64 createdAtMs = 0;
    qint64 modifiedAtMs = 0;
    Fsrs::Memory memory;
    QList<ReviewEntry> reviews; // newest first

    // Times the card was forgotten after graduating (Again on a review card).
    int lapses() const;
    qint64 totalTimeMs() const;
};

namespace CardInfo {

// Loads a card and its review history. Fails if the card does not exist.
bool load(const QSqlDatabase &db, qint64 cardId, const Fsrs::Scheduler &scheduler,
          CardDetails &out, QString *error = nullptr);

} // namespace CardInfo
