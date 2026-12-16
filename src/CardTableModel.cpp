#include "CardTableModel.h"

#include <QDateTime>
#include <QLocale>
#include <QStringList>

#include <algorithm>
#include <limits>

namespace
{

// Card text may span several lines; a table cell shows it on one.
QString singleLine(const QString &text)
{
    return text.simplified();
}

} // namespace

void CardTableModel::setCards(QList<CardRow> cards)
{
    beginResetModel();
    m_cards = std::move(cards);
    endResetModel();
}

int CardTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_cards.size());
}

int CardTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QString CardTableModel::stateName(int state)
{
    switch (state)
    {
    case 0:
        return tr("New");
    case 1:
        return tr("Learning");
    case 2:
        return tr("Review");
    case 3:
        return tr("Relearning");
    default:
        return tr("Unknown");
    }
}

QString CardTableModel::promptKindName(PromptKind kind)
{
    switch (kind)
    {
    case PromptKind::Forward:
        return tr("Forward");
    case PromptKind::Reverse:
        return tr("Reverse");
    }
    return tr("Unknown");
}

QString CardTableModel::promptsName(const CardRow &card)
{
    if (card.prompts.size() == 2)
        return tr("Both");
    QStringList names;
    for (const PromptSummary &prompt : card.prompts)
        names << promptKindName(prompt.kind);
    return names.join(QStringLiteral(", "));
}

QString CardTableModel::statesName(const CardRow &card)
{
    QStringList names;
    for (const PromptSummary &prompt : card.prompts)
        names << stateName(prompt.state);
    names.removeDuplicates();
    return names.join(QStringLiteral(" / "));
}

QVariant CardTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_cards.size())
        return {};
    const CardRow &card = m_cards.at(index.row());

    if (role == CardIdRole)
        return card.id;

    if (role == Qt::ToolTipRole)
    {
        switch (index.column())
        {
        case FrontColumn:
            return card.front;
        case BackColumn:
            return card.back;
        default:
            return {};
        }
    }

    if (role == SortRole)
    {
        switch (index.column())
        {
        case FrontColumn:
            return card.front.toCaseFolded();
        case BackColumn:
            return card.back.toCaseFolded();
        case DeckColumn:
            return card.deckName.toCaseFolded();
        case PromptsColumn:
            return promptsName(card);
        // The least advanced prompt first: new before learning before review.
        case StateColumn:
        {
            int lowest = std::numeric_limits<int>::max();
            for (const PromptSummary &prompt : card.prompts)
                lowest = std::min(lowest, prompt.state);
            return lowest;
        }
        // New cards have no due time; sort them after everything scheduled.
        case DueColumn:
            return card.due().value_or(std::numeric_limits<qint64>::max());
        case CreatedColumn:
            return card.createdAt;
        default:
            return {};
        }
    }

    if (role == Qt::DisplayRole)
    {
        const QLocale locale;
        switch (index.column())
        {
        case FrontColumn:
            return singleLine(card.front);
        case BackColumn:
            return singleLine(card.back);
        case DeckColumn:
            return card.deckName;
        case PromptsColumn:
            return promptsName(card);
        case StateColumn:
            return statesName(card);
        case DueColumn:
        {
            const std::optional<qint64> due = card.due();
            return due ? locale.toString(QDateTime::fromMSecsSinceEpoch(*due), QLocale::ShortFormat)
                       : QString();
        }
        case CreatedColumn:
            return locale.toString(QDateTime::fromMSecsSinceEpoch(card.createdAt).date(),
                                   QLocale::ShortFormat);
        default:
            return {};
        }
    }
    return {};
}

QVariant CardTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section)
    {
    case FrontColumn:
        return tr("Front");
    case BackColumn:
        return tr("Back");
    case DeckColumn:
        return tr("Deck");
    case PromptsColumn:
        return tr("Prompts");
    case StateColumn:
        return tr("State");
    case DueColumn:
        return tr("Due");
    case CreatedColumn:
        return tr("Created");
    default:
        return {};
    }
}
