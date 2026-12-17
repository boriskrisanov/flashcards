#pragma once

#include <QMainWindow>
#include <QPointer>

class CardBrowser;
class SettingsView;
class StudyView;
class Database;
class QStackedWidget;
class QTreeWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit MainWindow(Database &db, QWidget *parent = nullptr);

    // Reloads the deck list from the database.
    void refreshDecks();

  signals:
    // Emitted by the inline buttons in the deck list.
    void studyRequested(qint64 deckId);
    void browseRequested(qint64 deckId);
    // The user asked to restart the app, to apply a setting.
    void restartRequested();

  private:
    QWidget *createDeckActions(qint64 deckId);
    void showCards(qint64 deckId);
    void showStudy(qint64 deckId);
    void showDecks();
    void showSettings();
    // Asks for a name and adds a deck.
    void createDeck();
    // Asks for confirmation, and what to do with the deck's cards, then deletes it.
    void deleteDeck(qint64 deckId);
    QString deckName(qint64 deckId) const;

    Database &m_db;
    QStackedWidget *m_pages = nullptr; // deck list, studying, or settings
    QWidget *m_deckPage = nullptr;
    QTreeWidget *m_deckList = nullptr;
    StudyView *m_studyView = nullptr;
    SettingsView *m_settingsView = nullptr;
    QPointer<CardBrowser> m_cardBrowser; // a separate window, created on first use
};
