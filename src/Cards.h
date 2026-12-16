#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

class QSqlDatabase;

// Which cards a card list shows. An empty filter means every card.
struct CardFilter
{
    std::optional<qint64> deckId; // only this deck; nullopt = all decks
    QString search;               // substring of front or back; empty = no search

    bool operator==(const CardFilter &) const = default;
};

// A way a card is asked. Each prompt of a card is scheduled on its own.
// Stored in prompts.kind; never renumber.
enum class PromptKind
{
    Forward = 0, // shows the front, asks for the back
    Reverse = 1, // shows the back, asks for the front
};

struct PromptSummary
{
    qint64 id = 0;
    PromptKind kind = PromptKind::Forward;
    int state = 0;             // 0 new, 1 learning, 2 review, 3 relearning
    std::optional<qint64> due; // ms since epoch; none for new prompts
};

struct CardRow
{
    qint64 id = 0;
    qint64 deckId = 0;
    QString deckName;
    QString front;
    QString back;
    qint64 createdAt = 0;         // ms since epoch
    qint64 modifiedAt = 0;        // ms since epoch
    QList<PromptSummary> prompts; // in kind order

    // The earliest due time of the card's prompts; none if all are new.
    std::optional<qint64> due() const;
};

namespace Cards
{

// Cards matching `filter`, oldest first. Returns false on failure and, if
// `error` is given, stores a description there.
bool list(const QSqlDatabase &db, const CardFilter &filter, QList<CardRow> &out,
          QString *error = nullptr);

// Adds a new card to a deck with one new prompt of each kind in `kinds`, in
// one transaction, and returns the card's id. `kinds` must not be empty.
std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, const QList<PromptKind> &kinds, qint64 nowMs,
                             QString *error = nullptr);

// As above, with a single forward prompt.
std::optional<qint64> create(const QSqlDatabase &db, qint64 deckId, const QString &front,
                             const QString &back, qint64 nowMs, QString *error = nullptr);

// Replaces a card's front and back, leaving its deck and prompts alone.
// Returns false on failure, including when no card has this id.
bool update(const QSqlDatabase &db, qint64 cardId, const QString &front, const QString &back,
            qint64 nowMs, QString *error = nullptr);

// Escapes `text` for use inside a LIKE pattern with ESCAPE '\'.
QString escapeLike(const QString &text);

} // namespace Cards
