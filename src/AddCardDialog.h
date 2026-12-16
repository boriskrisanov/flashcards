#pragma once

#include <QDialog>

#include <optional>

class Database;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

// Adds cards one after another: after each card the fields clear and the
// dialog stays open, so many cards can be entered in a row.
class AddCardDialog : public QDialog {
    Q_OBJECT

public:
    // `deckId` preselects a deck; nullopt selects the first one.
    AddCardDialog(Database &db, std::optional<qint64> deckId, QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void cardAdded(qint64 cardId, qint64 deckId);

private:
    void addCard();
    void updateAddButton();

    Database &m_db;
    QComboBox *m_deckCombo = nullptr;
    QPlainTextEdit *m_front = nullptr;
    QPlainTextEdit *m_back = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_addButton = nullptr;
};
