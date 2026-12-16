#include "CardInfoView.h"

#include "CardInfo.h"
#include "CardTableModel.h"
#include "Database.h"
#include "Study.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cstdlib>

namespace
{

enum HistoryColumn
{
    DateColumn,
    TypeColumn,
    GradeColumn,
    IntervalColumn,
    RecallColumn,
    StabilityColumn,
    DifficultyColumn,
    TimeColumn,
    HistoryColumnCount
};

// Rows of the "Current" section, in display order.
const char *const Keys[] = {
    QT_TRANSLATE_NOOP("CardInfoView", "Deck"),
    QT_TRANSLATE_NOOP("CardInfoView", "Added"),
    QT_TRANSLATE_NOOP("CardInfoView", "State"),
    QT_TRANSLATE_NOOP("CardInfoView", "Due"),
    QT_TRANSLATE_NOOP("CardInfoView", "Last review"),
    QT_TRANSLATE_NOOP("CardInfoView", "Interval"),
    QT_TRANSLATE_NOOP("CardInfoView", "Stability"),
    QT_TRANSLATE_NOOP("CardInfoView", "Difficulty"),
    QT_TRANSLATE_NOOP("CardInfoView", "Recall probability"),
    QT_TRANSLATE_NOOP("CardInfoView", "Reviews"),
    QT_TRANSLATE_NOOP("CardInfoView", "Lapses"),
    QT_TRANSLATE_NOOP("CardInfoView", "Average time"),
    QT_TRANSLATE_NOOP("CardInfoView", "Total time"),
};

QString dateTime(qint64 ms)
{
    return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms), QLocale::ShortFormat);
}

// "in 3d", "2h ago", "now".
QString relative(qint64 ms, qint64 nowMs)
{
    const qint64 diff = ms - nowMs;
    if (std::abs(diff) < 60'000)
        return QCoreApplication::translate("CardInfoView", "now");
    return diff > 0
               ? QCoreApplication::translate("CardInfoView", "in %1").arg(Study::formatInterval(diff))
               : QCoreApplication::translate("CardInfoView", "%1 ago").arg(Study::formatInterval(-diff));
}

QString days(double value)
{
    return QCoreApplication::translate("CardInfoView", "%1 days")
        .arg(QLocale().toString(value, 'f', value < 10 ? 2 : 1));
}

QString difficulty(double value)
{
    return QCoreApplication::translate("CardInfoView", "%1 / 10")
        .arg(QLocale().toString(value, 'f', 2));
}

QString percent(double value)
{
    return QLocale().toString(value * 100.0, 'f', 1) + QStringLiteral(" %");
}

QString seconds(qint64 ms)
{
    if (ms < 60'000)
        return QCoreApplication::translate("CardInfoView", "%1 s")
            .arg(QLocale().toString(ms / 1000.0, 'f', 1));
    return QCoreApplication::translate("CardInfoView", "%1 min")
        .arg(QLocale().toString(ms / 60'000.0, 'f', 1));
}

QString gradeName(Fsrs::Grade grade)
{
    switch (grade)
    {
    case Fsrs::Grade::Again:
        return QCoreApplication::translate("CardInfoView", "Again");
    case Fsrs::Grade::Hard:
        return QCoreApplication::translate("CardInfoView", "Hard");
    case Fsrs::Grade::Good:
        return QCoreApplication::translate("CardInfoView", "Good");
    case Fsrs::Grade::Easy:
        return QCoreApplication::translate("CardInfoView", "Easy");
    }
    return QString();
}

QColor gradeColour(Fsrs::Grade grade)
{
    switch (grade)
    {
    case Fsrs::Grade::Again:
        return QColor(0xc6, 0x28, 0x28);
    case Fsrs::Grade::Hard:
        return QColor(0xb2, 0x6a, 0x00);
    case Fsrs::Grade::Good:
        return QColor(0x2e, 0x7d, 0x32);
    case Fsrs::Grade::Easy:
        return QColor(0x1e, 0x6f, 0xd9);
    }
    return QColor();
}

// What kind of review it was, from the card's state beforehand.
QString reviewType(Fsrs::State before)
{
    switch (before)
    {
    case Fsrs::State::New:
    case Fsrs::State::Learning:
        return QCoreApplication::translate("CardInfoView", "Learn");
    case Fsrs::State::Review:
        return QCoreApplication::translate("CardInfoView", "Review");
    case Fsrs::State::Relearning:
        return QCoreApplication::translate("CardInfoView", "Relearn");
    }
    return QString();
}

QLabel *makeTextLabel(QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

} // namespace

CardInfoView::CardInfoView(Database &db, QWidget *parent)
    : QWidget(parent), m_db(db)
{
    // The card itself.
    m_front = makeTextLabel(this);
    QFont big = m_front->font();
    big.setPointSizeF(big.pointSizeF() * 1.3);
    m_front->setFont(big);
    m_back = makeTextLabel(this);

    m_promptTabs = new QTabBar(this);
    m_promptTabs->setDocumentMode(true);
    m_promptTabs->setExpanding(false);
    m_promptTabs->setToolTip(tr("Each way the card is asked has its own schedule and history"));
    connect(m_promptTabs, &QTabBar::currentChanged, this, [this](int index)
            {
        if (index >= 0 && index < m_details.prompts.size())
            m_kind = m_details.prompts[index].kind;
        showPromptAt(index); });

    // Current values.
    auto *current = new QGroupBox(tr("Current"), this);
    m_form = new QFormLayout;
    m_form->setLabelAlignment(Qt::AlignRight);
    for (const char *key : Keys)
    {
        auto *value = makeTextLabel(current);
        value->setObjectName(QLatin1String(key));
        m_form->addRow(tr(key) + QLatin1Char(':'), value);
    }
    current->setLayout(m_form);

    // History, newest first.
    m_history = new QTreeWidget(this);
    m_history->setColumnCount(HistoryColumnCount);
    m_history->setHeaderLabels({tr("Date"), tr("Type"), tr("Grade"), tr("Interval"),
                                tr("Recall"), tr("Stability"), tr("Difficulty"), tr("Time")});
    m_history->setRootIsDecorated(false);
    m_history->setUniformRowHeights(true);
    m_history->setAlternatingRowColors(true);
    m_history->setSelectionMode(QAbstractItemView::NoSelection);
    m_history->setFocusPolicy(Qt::NoFocus);
    m_history->header()->setStretchLastSection(false);
    // Sized to contents so the table stays readable in a narrow panel; it
    // scrolls sideways if the panel is narrower still.
    m_history->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_history->headerItem()->setToolTip(RecallColumn, tr("Probability of recall at the time of the review"));
    m_history->headerItem()->setToolTip(StabilityColumn, tr("Stability after the review, in days"));
    m_history->headerItem()->setToolTip(DifficultyColumn, tr("Difficulty after the review"));
    m_history->headerItem()->setToolTip(TimeColumn, tr("Time taken to answer"));

    auto *noHistory = new QLabel(tr("Not reviewed yet."), this);
    noHistory->setAlignment(Qt::AlignCenter);
    noHistory->setEnabled(false);

    m_historyStack = new QStackedWidget(this);
    m_historyStack->addWidget(m_history);
    m_historyStack->addWidget(noHistory);

    auto *history = new QGroupBox(tr("Review history"), this);
    auto *historyLayout = new QVBoxLayout(history);
    historyLayout->addWidget(m_historyStack);

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_front);
    detailsLayout->addWidget(m_back);
    detailsLayout->addWidget(m_promptTabs);
    detailsLayout->addWidget(current);
    detailsLayout->addWidget(history, 1);

    m_placeholder = new QLabel(this);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    m_placeholder->setEnabled(false); // greyed-out text

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(details);
    m_pages->addWidget(m_placeholder);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_pages);

    setWindowTitle(tr("Card Info"));
    setCard(std::nullopt);
}

void CardInfoView::setCard(std::optional<qint64> cardId, const QString &placeholder)
{
    m_cardId = cardId;
    m_placeholderText = placeholder.isEmpty() ? tr("No card selected.") : placeholder;
    reload();
}

void CardInfoView::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isActiveWindow())
        reload();
}

void CardInfoView::setValue(const QString &key, const QString &text, const QString &toolTip)
{
    auto *label = findChild<QLabel *>(key);
    label->setText(text.isEmpty() ? QStringLiteral("–") : text);
    label->setToolTip(toolTip);
}

void CardInfoView::showPrompt(qint64 promptId)
{
    for (int i = 0; i < m_details.prompts.size(); ++i)
    {
        if (m_details.prompts[i].id == promptId)
            m_promptTabs->setCurrentIndex(i); // updates m_kind
    }
}

void CardInfoView::reload()
{
    if (!m_cardId)
    {
        m_placeholder->setText(m_placeholderText);
        m_pages->setCurrentWidget(m_placeholder);
        return;
    }
    QString error;
    if (!CardInfo::load(m_db.connection(), *m_cardId, m_scheduler, m_details, &error))
    {
        m_details = {};
        m_placeholder->setText(tr("Could not load the card: %1").arg(error));
        m_pages->setCurrentWidget(m_placeholder);
        return;
    }
    m_pages->setCurrentWidget(m_pages->widget(0));

    const CardDetails &card = m_details;
    m_front->setText(card.front);
    m_back->setText(card.back);
    setWindowTitle(tr("Card Info: %1").arg(card.front.simplified().left(60)));

    // One tab per prompt, keeping the kind that was shown before.
    int current = 0;
    {
        const QSignalBlocker blocker(m_promptTabs);
        while (m_promptTabs->count() > 0)
            m_promptTabs->removeTab(0);
        for (int i = 0; i < card.prompts.size(); ++i)
        {
            const PromptDetails &prompt = card.prompts[i];
            m_promptTabs->addTab(prompt.kind == PromptKind::Forward ? tr("Front → back")
                                                                    : tr("Back → front"));
            if (prompt.kind == m_kind)
                current = i;
        }
        m_promptTabs->setCurrentIndex(current);
    }
    m_promptTabs->setVisible(card.prompts.size() > 1);

    setValue(QStringLiteral("Deck"), card.deckName);
    setValue(QStringLiteral("Added"), dateTime(card.createdAtMs));
    showPromptAt(current);
}

void CardInfoView::showPromptAt(int index)
{
    if (index < 0 || index >= m_details.prompts.size())
    {
        m_history->clear();
        m_historyStack->setCurrentIndex(1);
        return;
    }
    const PromptDetails &prompt = m_details.prompts[index];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const Fsrs::Memory &m = prompt.memory;

    QString state = CardTableModel::stateName(int(m.state));
    if (m.step && (m.state == Fsrs::State::Learning || m.state == Fsrs::State::Relearning))
    {
        const auto &steps = m.state == Fsrs::State::Learning
                                ? m_scheduler.parameters().learningStepsMs
                                : m_scheduler.parameters().relearningStepsMs;
        state = tr("%1, step %2 of %3").arg(state).arg(*m.step + 1).arg(steps.size());
    }

    setValue(QStringLiteral("State"), state);
    setValue(QStringLiteral("Due"),
             m.dueMs ? tr("%1 (%2)").arg(dateTime(*m.dueMs), relative(*m.dueMs, now)) : QString());
    setValue(QStringLiteral("Last review"),
             m.lastReviewMs ? tr("%1 (%2)").arg(dateTime(*m.lastReviewMs), relative(*m.lastReviewMs, now))
                            : QString());
    setValue(QStringLiteral("Interval"),
             m.dueMs && m.lastReviewMs ? Study::formatInterval(*m.dueMs - *m.lastReviewMs) : QString(),
             tr("Time between the last review and the due date"));
    setValue(QStringLiteral("Stability"), m.stability ? days(*m.stability) : QString(),
             tr("Days until the probability of recall falls to 90 %"));
    setValue(QStringLiteral("Difficulty"), m.difficulty ? difficulty(*m.difficulty) : QString(),
             tr("1 is easiest, 10 is hardest"));
    const auto recall = m_scheduler.retrievability(m, now);
    setValue(QStringLiteral("Recall probability"), recall ? percent(*recall) : QString(),
             tr("Estimated chance of remembering the answer now. Counts whole days since the last "
                "review, so it is 100 % on the day of a review."));
    setValue(QStringLiteral("Reviews"), QString::number(prompt.reviews.size()));
    setValue(QStringLiteral("Lapses"), QString::number(prompt.lapses()),
             tr("Times the card was forgotten after it had graduated"));
    setValue(QStringLiteral("Average time"),
             prompt.reviews.isEmpty() ? QString() : seconds(prompt.totalTimeMs() / prompt.reviews.size()));
    setValue(QStringLiteral("Total time"), prompt.reviews.isEmpty() ? QString() : seconds(prompt.totalTimeMs()));

    m_history->clear();
    for (const ReviewEntry &r : prompt.reviews)
    {
        auto *item = new QTreeWidgetItem(m_history);
        item->setText(DateColumn, QLocale().toString(
                                      QDateTime::fromMSecsSinceEpoch(r.reviewedAtMs).date(),
                                      QLocale::ShortFormat));
        item->setText(TypeColumn, reviewType(r.stateBefore));
        item->setText(GradeColumn, gradeName(r.grade));
        item->setForeground(GradeColumn, gradeColour(r.grade));
        if (const auto interval = r.intervalMs())
            item->setText(IntervalColumn, Study::formatInterval(*interval));
        if (r.retrievability)
            item->setText(RecallColumn, percent(*r.retrievability));
        if (r.stabilityAfter)
            item->setText(StabilityColumn, QLocale().toString(*r.stabilityAfter, 'f', *r.stabilityAfter < 10 ? 2 : 1));
        if (r.difficultyAfter)
            item->setText(DifficultyColumn, QLocale().toString(*r.difficultyAfter, 'f', 2));
        if (r.durationMs)
            item->setText(TimeColumn, seconds(*r.durationMs));
        for (int column = IntervalColumn; column < HistoryColumnCount; ++column)
            item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
        item->setToolTip(DateColumn, tr("%1\nScheduler: %2").arg(dateTime(r.reviewedAtMs), r.scheduler));
    }
    m_historyStack->setCurrentIndex(prompt.reviews.isEmpty() ? 1 : 0);
}
