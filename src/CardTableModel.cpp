#include "CardTableModel.h"

#include <QDateTime>
#include <QLocale>

#include <limits>

namespace {

// Card text may span several lines; a table cell shows it on one.
QString singleLine(const QString &text) {
    return text.simplified();
}

} // namespace

void CardTableModel::setCards(QList<CardRow> cards) {
    beginResetModel();
    m_cards = std::move(cards);
    endResetModel();
}

int CardTableModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_cards.size());
}

int CardTableModel::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QString CardTableModel::stateName(int state) {
    switch (state) {
    case 0: return tr("New");
    case 1: return tr("Learning");
    case 2: return tr("Review");
    case 3: return tr("Relearning");
    default: return tr("Unknown");
    }
}

QVariant CardTableModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_cards.size())
        return {};
    const CardRow &card = m_cards.at(index.row());

    if (role == CardIdRole)
        return card.id;

    if (role == Qt::ToolTipRole) {
        switch (index.column()) {
        case FrontColumn: return card.front;
        case BackColumn: return card.back;
        default: return {};
        }
    }

    if (role == SortRole) {
        switch (index.column()) {
        case FrontColumn: return card.front.toCaseFolded();
        case BackColumn: return card.back.toCaseFolded();
        case DeckColumn: return card.deckName.toCaseFolded();
        case StateColumn: return card.state;
        // New cards have no due time; sort them after everything scheduled.
        case DueColumn: return card.due ? *card.due : std::numeric_limits<qint64>::max();
        case CreatedColumn: return card.createdAt;
        default: return {};
        }
    }

    if (role == Qt::DisplayRole) {
        const QLocale locale;
        switch (index.column()) {
        case FrontColumn: return singleLine(card.front);
        case BackColumn: return singleLine(card.back);
        case DeckColumn: return card.deckName;
        case StateColumn: return stateName(card.state);
        case DueColumn:
            return card.due ? locale.toString(QDateTime::fromMSecsSinceEpoch(*card.due),
                                              QLocale::ShortFormat)
                            : QString();
        case CreatedColumn:
            return locale.toString(QDateTime::fromMSecsSinceEpoch(card.createdAt).date(),
                                   QLocale::ShortFormat);
        default: return {};
        }
    }
    return {};
}

QVariant CardTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case FrontColumn: return tr("Front");
    case BackColumn: return tr("Back");
    case DeckColumn: return tr("Deck");
    case StateColumn: return tr("State");
    case DueColumn: return tr("Due");
    case CreatedColumn: return tr("Created");
    default: return {};
    }
}
