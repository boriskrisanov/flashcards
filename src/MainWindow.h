#pragma once

#include <QMainWindow>

class Database;
class QTreeWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Database &db, QWidget *parent = nullptr);

    // Reloads the deck list from the database.
    void refreshDecks();

private:
    Database &m_db;
    QTreeWidget *m_deckList = nullptr;
};
