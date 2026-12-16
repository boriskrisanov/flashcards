#include "SettingsView.h"

#include "AppSettings.h"

#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

#include <cmath>

namespace
{

constexpr int ScalePercents[] = {75, 90, 100, 110, 125, 150, 175, 200};

bool sameScale(double a, double b)
{
    return std::abs(a - b) < 0.001;
}

} // namespace

SettingsView::SettingsView(QWidget *parent)
    : QWidget(parent)
{
    auto *back = new QPushButton(tr("‹ Decks"));
    back->setToolTip(tr("Back to the deck list (Esc)"));
    back->setFlat(true);
    back->setFocusPolicy(Qt::NoFocus);
    connect(back, &QPushButton::clicked, this, &SettingsView::closeRequested);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this,
            &SettingsView::closeRequested);

    auto *title = new QLabel(tr("Settings"));
    QFont titleFont = title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.3);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto *header = new QHBoxLayout;
    header->addWidget(back);
    header->addWidget(title, 1, Qt::AlignCenter);
    header->addSpacing(back->sizeHint().width()); // keeps the title centred

    // Appearance.
    m_scale = new QComboBox;
    const double saved = AppSettings().uiScale();
    for (int percent : ScalePercents)
        m_scale->addItem(QStringLiteral("%1 %").arg(percent), percent / 100.0);
    int index = -1;
    for (int i = 0; i < m_scale->count(); ++i)
    {
        if (sameScale(m_scale->itemData(i).toDouble(), saved))
            index = i;
    }
    if (index < 0)
    { // a value set by hand in the settings file
        m_scale->addItem(QStringLiteral("%1 %").arg(qRound(saved * 100)), saved);
        index = m_scale->count() - 1;
    }
    m_scale->setCurrentIndex(index);
    connect(m_scale, &QComboBox::activated, this, &SettingsView::scaleChosen);

    auto *scaleHelp = new QLabel(tr("Makes text, buttons and spacing larger or smaller, on top of "
                                    "the system's display scaling."));
    scaleHelp->setWordWrap(true);
    scaleHelp->setEnabled(false); // secondary text

    m_restartNotice = new QLabel(tr("Restart the app to apply the new scale."));
    m_restartNotice->setWordWrap(true);
    m_restartButton = new QPushButton(tr("Restart Now"));
    connect(m_restartButton, &QPushButton::clicked, this, &SettingsView::restartRequested);
    auto *restartRow = new QHBoxLayout;
    restartRow->setContentsMargins(0, 0, 0, 0);
    restartRow->addWidget(m_restartNotice, 1);
    restartRow->addWidget(m_restartButton);

    auto *appearance = new QGroupBox(tr("Appearance"));
    auto *form = new QFormLayout(appearance);
    form->addRow(tr("Interface &scale:"), m_scale);
    form->addRow(QString(), scaleHelp);
    form->addRow(restartRow);

    // A centred column of limited width reads better than stretched rows.
    auto *column = new QVBoxLayout;
    column->addWidget(appearance);
    column->addStretch();
    auto *columnWidget = new QWidget;
    columnWidget->setLayout(column);
    columnWidget->setMaximumWidth(560);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(columnWidget, 1, Qt::AlignHCenter);

    updateRestartNotice();
}

void SettingsView::scaleChosen(int index)
{
    AppSettings().setUiScale(m_scale->itemData(index).toDouble());
    updateRestartNotice();
}

void SettingsView::updateRestartNotice()
{
    // Shown only while the saved scale differs from the one in use.
    const bool pending = !sameScale(AppSettings().uiScale(), UiScale::active());
    m_restartNotice->setVisible(pending);
    m_restartButton->setVisible(pending);
}
