#pragma once

#include <QMainWindow>
#include <QPointer>

class CardBrowser;
class Database;
class QTreeWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Database &db, QWidget *parent = nullptr);

    // Reloads the deck list from the database.
    void refreshDecks();

signals:
    // Emitted by the inline buttons in the deck list.
    void studyRequested(qint64 deckId);
    void browseRequested(qint64 deckId);

private:
    QWidget *createDeckActions(qint64 deckId);
    void showCards(qint64 deckId);

    Database &m_db;
    QTreeWidget *m_deckList = nullptr;
    QPointer<CardBrowser> m_cardBrowser; // created on first use
};
