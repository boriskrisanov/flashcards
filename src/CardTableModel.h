#pragma once

#include "Cards.h"

#include <QAbstractTableModel>

// Read-only table of cards. Qt::DisplayRole gives formatted text;
// SortRole gives raw values (numbers, timestamps) for correct sorting.
class CardTableModel : public QAbstractTableModel
{
    Q_OBJECT

  public:
    enum Column
    {
        FrontColumn,
        BackColumn,
        DeckColumn,
        PromptsColumn,
        StateColumn,
        DueColumn,
        CreatedColumn,
        ColumnCount
    };
    static constexpr int SortRole = Qt::UserRole;
    static constexpr int CardIdRole = Qt::UserRole + 1;

    using QAbstractTableModel::QAbstractTableModel;

    void setCards(QList<CardRow> cards);
    const CardRow &card(int row) const
    {
        return m_cards.at(row);
    }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    static QString stateName(int state);
    static QString promptKindName(PromptKind kind);
    // "Forward", "Reverse" or "Both".
    static QString promptsName(const CardRow &card);
    // The prompts' states in kind order, shown once if they are all the same.
    static QString statesName(const CardRow &card);

  private:
    QList<CardRow> m_cards;
};
