#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

// Which cards a card list shows. An empty filter means every card.
struct CardFilter {
    std::optional<qint64> deckId; // only this deck; nullopt = all decks
    QString search;               // substring of front or back; empty = no search

    bool operator==(const CardFilter &) const = default;
};

struct CardRow {
    qint64 id = 0;
    qint64 deckId = 0;
    QString deckName;
    QString front;
    QString back;
    int state = 0;                  // 0 new, 1 learning, 2 review, 3 relearning
    std::optional<qint64> due;      // ms since epoch; none for new cards
    qint64 createdAt = 0;           // ms since epoch
    qint64 modifiedAt = 0;          // ms since epoch
};

namespace Cards {

// Cards matching `filter`, oldest first. Returns false on failure and, if
// `error` is given, stores a description there.
bool list(const QSqlDatabase &db, const CardFilter &filter, QList<CardRow> &out,
          QString *error = nullptr);

// Adds a new card to a deck and returns its id. The card starts in the
// "new" state with no scheduling data.
std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, qint64 nowMs, QString *error = nullptr);

// Replaces a card's front and back, leaving its deck and scheduling alone.
// Returns false on failure, including when no card has this id.
bool update(const QSqlDatabase &db, qint64 cardId, const QString &front, const QString &back,
            qint64 nowMs, QString *error = nullptr);

// Escapes `text` for use inside a LIKE pattern with ESCAPE '\'.
QString escapeLike(const QString &text);

} // namespace Cards
