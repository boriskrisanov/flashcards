#pragma once

#include "Cards.h"

#include <QWidget>

class CardInfoView;
class CardTableModel;
class Database;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSplitter;
class QSortFilterProxyModel;
class QStackedWidget;
class QTableView;
class QTimer;

// A searchable list of cards, scoped by a CardFilter. The same component
// serves "cards in this deck" and "all cards"; callers just set the filter.
class CardBrowser : public QWidget
{
    Q_OBJECT

  public:
    explicit CardBrowser(Database &db, QWidget *parent = nullptr);

    CardFilter filter() const
    {
        return m_filter;
    }
    void setFilter(const CardFilter &filter);

    // Re-reads decks and cards from the database, keeping the filter.
    void reload();

  signals:
    void filterChanged(const CardFilter &filter);
    // Emitted after this browser adds, edits or removes cards.
    void cardsChanged();

  private:
    void reloadDecks();
    void reloadCards();
    void updateTitle();
    void openAddCard();
    void openEditCard(const QModelIndex &index);
    void updateInfoPanel();
    QList<qint64> selectedCardIds() const;
    void selectCards(const QList<qint64> &ids);

    Database &m_db;
    CardFilter m_filter;

    QComboBox *m_deckCombo = nullptr;
    QLineEdit *m_search = nullptr;
    QTimer *m_searchTimer = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTableView *m_table = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QLabel *m_countLabel = nullptr;
    QPushButton *m_addButton = nullptr;
    QPushButton *m_infoButton = nullptr; // shows or hides the info panel
    QSplitter *m_splitter = nullptr;
    CardInfoView *m_info = nullptr;
    CardTableModel *m_model = nullptr;
    QSortFilterProxyModel *m_proxy = nullptr;
};
