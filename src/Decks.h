#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

struct DeckSummary
{
    qint64 id = 0;
    QString name;
    int newCount = 0;   // prompts never studied (state = new)
    int dueCount = 0;   // studied prompts whose due time has passed
    int totalCount = 0; // all cards in the deck
};

// Deck queries. Functions return false / std::nullopt on failure and, if
// `error` is given, store a description there.
namespace Decks
{

inline constexpr const char *DefaultDeckName = "Default";

// All decks with their card counts, sorted by name (case-insensitive).
// `nowMs` decides which cards count as due.
bool list(const QSqlDatabase &db, qint64 nowMs, QList<DeckSummary> &out,
          QString *error = nullptr);

// Creates a deck and returns its id.
std::optional<qint64> create(const QSqlDatabase &db, const QString &name, qint64 nowMs,
                             QString *error = nullptr);

// Deletes a deck. Its cards, with their prompts and review history, are
// deleted too, unless `moveCardsTo` names another deck, in which case they
// are moved there first. Only cards in this deck are ever touched. Runs in
// one transaction. Returns false on failure, including when no deck has this
// id or `moveCardsTo` is the deck itself.
bool remove(const QSqlDatabase &db, qint64 deckId, std::optional<qint64> moveCardsTo,
            QString *error = nullptr);

// Adds the "Default" deck if there are no decks at all. Safe to call on
// every start-up.
bool seedIfEmpty(const QSqlDatabase &db, qint64 nowMs, QString *error = nullptr);

} // namespace Decks
