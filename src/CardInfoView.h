#pragma once

#include "CardInfo.h"
#include "Fsrs.h"

#include <QWidget>

#include <optional>

class Database;
class QFormLayout;
class QLabel;
class QStackedWidget;
class QTabBar;
class QTreeWidget;

// Shows one card's current FSRS values and its review history, per prompt:
// a card asked both ways has a tab for each direction. Used as the
// card list's side panel, and as a window of its own while studying. It
// re-reads the database whenever its window is activated, so it stays current.
class CardInfoView : public QWidget
{
    Q_OBJECT

  public:
    explicit CardInfoView(Database &db, QWidget *parent = nullptr);

    // The card to show; nullopt shows `placeholder` instead.
    void setCard(std::optional<qint64> cardId, const QString &placeholder = {});
    std::optional<qint64> card() const
    {
        return m_cardId;
    }
    // Selects the tab of this prompt of the current card, if it has one.
    void showPrompt(qint64 promptId);

    void reload();

  protected:
    void changeEvent(QEvent *event) override;

  private:
    void setValue(const QString &key, const QString &text, const QString &toolTip = {});
    void showPromptAt(int index);

    Database &m_db;
    std::optional<qint64> m_cardId;
    QString m_placeholderText;
    Fsrs::Scheduler m_scheduler;
    CardDetails m_details;
    // The kind of prompt to show; kept while moving from card to card.
    PromptKind m_kind = PromptKind::Forward;

    QStackedWidget *m_pages = nullptr; // details, or the placeholder
    QLabel *m_placeholder = nullptr;
    QLabel *m_front = nullptr;
    QLabel *m_back = nullptr;
    QTabBar *m_promptTabs = nullptr; // hidden for a card with one prompt
    QFormLayout *m_form = nullptr;
    QStackedWidget *m_historyStack = nullptr;
    QTreeWidget *m_history = nullptr;
};
