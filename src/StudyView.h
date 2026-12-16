#pragma once

#include "Fsrs.h"
#include "Study.h"

#include <QElapsedTimer>
#include <QWidget>

#include <array>
#include <optional>

class Database;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTimer;

// Studies one deck: shows a card's front, then its back and the four grade
// buttons, records the answer and moves on to the next card. A page of the
// main window.
class StudyView : public QWidget
{
    Q_OBJECT

  public:
    explicit StudyView(Database &db, QWidget *parent = nullptr);

    // Starts a new session on `deckId`.
    void start(qint64 deckId);
    // Ends the session (stops waiting for learning cards to come due).
    void stop();

  signals:
    // A card was answered: deck counts and card states have changed.
    void reviewed();
    // The user asked to go back to the deck list.
    void closeRequested();

  private:
    void showNext();
    void showAnswer();
    void answer(Fsrs::Grade grade);
    void showFinished(const StudyCounts &counts);
    void showError(const QString &message);
    void updateCounts(const StudyCounts &counts);
    void openCardInfo();

    static qint64 dayStartMs(qint64 nowMs);

    Database &m_db;
    Fsrs::Scheduler m_scheduler;
    Fsrs::Scheduler m_preview; // same parameters, no fuzz, for the button labels
    StudyOptions m_options;

    qint64 m_deckId = 0;
    QString m_sessionId;
    std::optional<StudyCard> m_card;
    bool m_answerShown = false;
    QElapsedTimer m_shownTimer; // how long the user took on the current card

    QLabel *m_counts = nullptr;
    QPushButton *m_infoButton = nullptr;
    QStackedWidget *m_content = nullptr; // card, or the finished/error message
    QLabel *m_front = nullptr;
    QFrame *m_divider = nullptr;
    QLabel *m_back = nullptr;
    QLabel *m_message = nullptr;
    QStackedWidget *m_controls = nullptr; // Show Answer, grade buttons, or nothing
    QPushButton *m_showAnswer = nullptr;
    std::array<QPushButton *, 4> m_gradeButtons{};
    QTimer *m_wakeTimer = nullptr; // reopens the session when learning cards come due
};
