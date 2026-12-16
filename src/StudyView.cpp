#include "StudyView.h"

#include "CardInfoView.h"
#include "Database.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStackedWidget>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>

namespace
{

enum ContentPage
{
    CardPage,
    MessagePage
};
enum ControlsPage
{
    ShowAnswerPage,
    GradePage,
    NoControlsPage
};

Fsrs::Parameters previewParameters()
{
    Fsrs::Parameters p;
    p.fuzz = false;
    return p;
}

QLabel *makeCardLabel(QWidget *parent, double scale)
{
    auto *label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText); // card text is never interpreted as HTML
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignCenter);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * scale);
    label->setFont(font);
    return label;
}

} // namespace

StudyView::StudyView(Database &db, QWidget *parent)
    : QWidget(parent), m_db(db), m_preview(previewParameters())
{
    m_counts = new QLabel(this);
    m_counts->setAlignment(Qt::AlignCenter);
    m_counts->setTextFormat(Qt::RichText); // only our own numbers go in here

    // Card: front, divider, back, centred and scrollable if long.
    auto *card = new QWidget;
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(24, 24, 24, 24);
    cardLayout->setSpacing(16);
    m_front = makeCardLabel(card, 1.6);
    m_divider = new QFrame(card);
    m_divider->setFrameShape(QFrame::HLine);
    m_divider->setFrameShadow(QFrame::Sunken);
    m_back = makeCardLabel(card, 1.6);
    cardLayout->addStretch(1);
    cardLayout->addWidget(m_front);
    cardLayout->addWidget(m_divider);
    cardLayout->addWidget(m_back);
    cardLayout->addStretch(2);

    auto *scroll = new QScrollArea;
    scroll->setWidget(card);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    m_message = new QLabel;
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);

    m_content = new QStackedWidget(this);
    m_content->insertWidget(CardPage, scroll);
    m_content->insertWidget(MessagePage, m_message);

    // Controls.
    m_showAnswer = new QPushButton(tr("Show Answer"));
    m_showAnswer->setToolTip(tr("Space or Enter"));
    m_showAnswer->setMinimumHeight(40);
    connect(m_showAnswer, &QPushButton::clicked, this, &StudyView::showAnswer);
    auto *showPage = new QWidget;
    auto *showLayout = new QHBoxLayout(showPage);
    showLayout->setContentsMargins(0, 0, 0, 0);
    showLayout->addStretch();
    showLayout->addWidget(m_showAnswer, 2);
    showLayout->addStretch();

    auto *gradePage = new QWidget;
    auto *gradeLayout = new QHBoxLayout(gradePage);
    gradeLayout->setContentsMargins(0, 0, 0, 0);
    const QString gradeNames[] = {tr("Again"), tr("Hard"), tr("Good"), tr("Easy")};
    for (int i = 0; i < 4; ++i)
    {
        auto *button = new QPushButton;
        button->setMinimumHeight(48);
        button->setToolTip(i == 2 ? tr("%1 (%2, Space or Enter)").arg(gradeNames[i]).arg(i + 1)
                                  : tr("%1 (%2)").arg(gradeNames[i]).arg(i + 1));
        button->setProperty("gradeName", gradeNames[i]);
        const auto grade = static_cast<Fsrs::Grade>(i + 1);
        connect(button, &QPushButton::clicked, this, [this, grade]
                { answer(grade); });
        gradeLayout->addWidget(button);
        m_gradeButtons[i] = button;
    }

    m_controls = new QStackedWidget(this);
    m_controls->insertWidget(ShowAnswerPage, showPage);
    m_controls->insertWidget(GradePage, gradePage);
    m_controls->insertWidget(NoControlsPage, new QWidget);

    // Keyboard: the buttons never take focus, so these are the only handlers
    // and a key press cannot trigger two actions.
    m_showAnswer->setFocusPolicy(Qt::NoFocus);
    for (QPushButton *button : m_gradeButtons)
        button->setFocusPolicy(Qt::NoFocus);
    auto onKey = [this](const QKeySequence &key, auto handler)
    {
        auto *shortcut = new QShortcut(key, this);
        connect(shortcut, &QShortcut::activated, this, handler);
    };
    auto primary = [this]
    {
        if (!m_card)
            return;
        if (m_answerShown)
            answer(Fsrs::Grade::Good);
        else
            showAnswer();
    };
    onKey(QKeySequence(Qt::Key_Space), primary);
    onKey(QKeySequence(Qt::Key_Return), primary);
    onKey(QKeySequence(Qt::Key_Enter), primary);
    for (int i = 0; i < 4; ++i)
    {
        const auto grade = static_cast<Fsrs::Grade>(i + 1);
        onKey(QKeySequence(Qt::Key_1 + i), [this, grade]
              {
            if (m_card && m_answerShown)
                answer(grade); });
    }

    m_infoButton = new QPushButton(tr("Info"));
    m_infoButton->setToolTip(tr("Show this card's review history and FSRS values (I)"));
    m_infoButton->setFlat(true);
    m_infoButton->setFocusPolicy(Qt::NoFocus);
    connect(m_infoButton, &QPushButton::clicked, this, &StudyView::openCardInfo);
    onKey(QKeySequence(Qt::Key_I), [this]
          { openCardInfo(); });

    m_wakeTimer = new QTimer(this);
    m_wakeTimer->setSingleShot(true);
    connect(m_wakeTimer, &QTimer::timeout, this, &StudyView::showNext);

    auto *back = new QPushButton(tr("‹ Decks"));
    back->setToolTip(tr("Back to the deck list (Esc)"));
    back->setFlat(true);
    back->setFocusPolicy(Qt::NoFocus);
    connect(back, &QPushButton::clicked, this, &StudyView::closeRequested);
    onKey(QKeySequence(Qt::Key_Escape), [this]
          { emit closeRequested(); });

    // Counts centred between Back and Info, which are kept the same width.
    const int sideWidth = std::max(back->sizeHint().width(), m_infoButton->sizeHint().width());
    back->setFixedWidth(sideWidth);
    m_infoButton->setFixedWidth(sideWidth);
    auto *top = new QHBoxLayout;
    top->addWidget(back);
    top->addWidget(m_counts, 1);
    top->addWidget(m_infoButton);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(m_content, 1);
    layout->addWidget(m_controls);
}

void StudyView::start(qint64 deckId)
{
    m_deckId = deckId;
    m_sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    showNext();
}

void StudyView::stop()
{
    m_wakeTimer->stop();
    m_card.reset();
}

qint64 StudyView::dayStartMs(qint64 nowMs)
{
    return QDateTime::fromMSecsSinceEpoch(nowMs).date().startOfDay().toMSecsSinceEpoch();
}

void StudyView::showNext()
{
    m_wakeTimer->stop();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 dayStart = dayStartMs(now);

    StudyCounts counts;
    QString error;
    if (!Study::counts(m_db.connection(), m_deckId, now, dayStart, m_options, counts, &error) || !Study::next(m_db.connection(), m_deckId, now, dayStart, m_options, m_card, &error))
    {
        showError(error);
        return;
    }
    updateCounts(counts);

    if (!m_card)
    {
        showFinished(counts);
        return;
    }

    m_infoButton->setEnabled(true);
    m_answerShown = false;
    m_front->setText(m_card->front);
    m_back->clear();
    m_back->hide();
    m_divider->hide();
    m_content->setCurrentIndex(CardPage);
    m_controls->setCurrentIndex(ShowAnswerPage);
    m_shownTimer.start();
}

void StudyView::showAnswer()
{
    if (!m_card || m_answerShown)
        return;
    m_answerShown = true;
    m_back->setText(m_card->back);
    m_back->show();
    m_divider->show();

    // Button labels show when each grade would bring the card back.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int i = 0; i < 4; ++i)
    {
        const auto result =
            m_preview.review(m_card->memory, static_cast<Fsrs::Grade>(i + 1), now);
        m_gradeButtons[i]->setText(QStringLiteral("%1\n%2").arg(
            m_gradeButtons[i]->property("gradeName").toString(),
            Study::formatInterval(result.intervalMs)));
    }
    m_controls->setCurrentIndex(GradePage);
}

void StudyView::answer(Fsrs::Grade grade)
{
    if (!m_card || !m_answerShown)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QString error;
    if (!Study::answer(m_db.connection(), *m_card, grade, m_scheduler, now,
                       m_shownTimer.elapsed(), m_sessionId, nullptr, &error))
    {
        showError(tr("Could not save the answer: %1").arg(error));
        return;
    }
    emit reviewed();
    showNext();
}

void StudyView::openCardInfo()
{
    if (!m_card)
        return;
    // A separate window here: there is no list for a panel to sit beside.
    auto *info = new CardInfoView(m_db, this);
    info->setWindowFlag(Qt::Window);
    info->setAttribute(Qt::WA_DeleteOnClose);
    info->setCard(m_card->cardId);
    info->showPrompt(m_card->promptId);
    info->resize(640, 640);
    info->show();
}

void StudyView::showFinished(const StudyCounts &counts)
{
    QString text = tr("You have finished this deck for now.");
    if (counts.nextLearningDueMs)
    {
        const QDateTime due = QDateTime::fromMSecsSinceEpoch(*counts.nextLearningDueMs);
        text += QLatin1Char('\n') + tr("More cards in learning are due at %1.")
                                        .arg(QLocale().toString(due.time(), QLocale::ShortFormat));
        // Come back when the first of them enters the learn-ahead window.
        const qint64 wait = *counts.nextLearningDueMs - m_options.learnAheadMs - QDateTime::currentMSecsSinceEpoch();
        m_wakeTimer->start(int(std::clamp<qint64>(wait + 1000, 1000, 24 * 3'600'000)));
    }
    m_infoButton->setEnabled(false);
    m_message->setText(text);
    m_content->setCurrentIndex(MessagePage);
    m_controls->setCurrentIndex(NoControlsPage);
}

void StudyView::showError(const QString &message)
{
    m_card.reset();
    m_infoButton->setEnabled(false);
    m_message->setText(message);
    m_content->setCurrentIndex(MessagePage);
    m_controls->setCurrentIndex(NoControlsPage);
}

void StudyView::updateCounts(const StudyCounts &counts)
{
    // New blue, learning red, review green.
    m_counts->setText(
        tr("<span style='color:#1e6fd9'>New %1</span> &nbsp;·&nbsp; "
           "<span style='color:#c62828'>Learning %2</span> &nbsp;·&nbsp; "
           "<span style='color:#2e7d32'>Review %3</span>")
            .arg(counts.newCount)
            .arg(counts.learningCount)
            .arg(counts.reviewCount));
}
