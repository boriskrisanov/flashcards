#pragma once

#include <QMainWindow>
#include <QPointer>

class CardBrowser;
class StudyView;
class Database;
class QStackedWidget;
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
    void showStudy(qint64 deckId);
    void showDecks();
    QString deckName(qint64 deckId) const;

    Database &m_db;
    QStackedWidget *m_pages = nullptr; // deck list, or studying
    QTreeWidget *m_deckList = nullptr;
    StudyView *m_studyView = nullptr;
    QPointer<CardBrowser> m_cardBrowser; // a separate window, created on first use
};
