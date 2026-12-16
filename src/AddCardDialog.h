#pragma once

#include "Cards.h"

#include <QDialog>

#include <optional>

class Database;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

// Adds cards one after another: after each card the fields clear and the
// dialog stays open, so many cards can be entered in a row.
// Constructed with an existing card, it edits that card's front and back
// instead, and closes once the change is saved.
class AddCardDialog : public QDialog
{
    Q_OBJECT

  public:
    // `deckId` preselects a deck; nullopt selects the first one.
    AddCardDialog(Database &db, std::optional<qint64> deckId, QWidget *parent = nullptr);
    // Edits `card`. Its deck is shown but cannot be changed here.
    AddCardDialog(Database &db, const CardRow &card, QWidget *parent = nullptr);

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  signals:
    void cardAdded(qint64 cardId, qint64 deckId);
    void cardEdited(qint64 cardId);

  private:
    void setUpUi(std::optional<qint64> deckId);
    void submit();
    void addCard();
    void saveCard();
    void updateAddButton();

    Database &m_db;
    std::optional<qint64> m_cardId; // set when editing an existing card
    QComboBox *m_deckCombo = nullptr;
    QCheckBox *m_reverse = nullptr; // add mode only
    QPlainTextEdit *m_front = nullptr;
    QPlainTextEdit *m_back = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_addButton = nullptr;
};
