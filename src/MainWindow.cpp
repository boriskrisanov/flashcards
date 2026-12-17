#include "MainWindow.h"

#include "CardBrowser.h"
#include "Database.h"
#include "Decks.h"
#include "SettingsView.h"
#include "StudyView.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QRadioButton>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace
{

enum Column
{
    NameColumn,
    NewColumn,
    DueColumn,
    TotalColumn,
    ActionsColumn,
    ColumnCount
};

} // namespace

MainWindow::MainWindow(Database &db, QWidget *parent)
    : QMainWindow(parent), m_db(db)
{
    m_deckList = new QTreeWidget(this);
    m_deckList->setColumnCount(ColumnCount);
    m_deckList->setHeaderLabels({tr("Deck"), tr("New"), tr("Due"), tr("Total"), QString()});
    m_deckList->setRootIsDecorated(false); // no sub-decks yet
    m_deckList->setUniformRowHeights(true);
    m_deckList->setAlternatingRowColors(true);
    m_deckList->setSelectionMode(QAbstractItemView::SingleSelection);

    QHeaderView *header = m_deckList->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    for (int column : {NewColumn, DueColumn, TotalColumn})
    {
        header->setSectionResizeMode(column, QHeaderView::ResizeToContents);
        m_deckList->headerItem()->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }
    header->setSectionResizeMode(ActionsColumn, QHeaderView::ResizeToContents);

    // Deck page: a bar with New Deck and Settings above the list.
    auto *newDeckButton = new QPushButton(tr("New Deck"));
    newDeckButton->setToolTip(tr("Create a deck (Ctrl+N)"));
    newDeckButton->setFlat(true);
    newDeckButton->setFocusPolicy(Qt::NoFocus);
    connect(newDeckButton, &QPushButton::clicked, this, &MainWindow::createDeck);

    auto *settingsButton = new QPushButton(tr("Settings"));
    settingsButton->setToolTip(tr("Settings (Ctrl+,)"));
    settingsButton->setFlat(true);
    settingsButton->setFocusPolicy(Qt::NoFocus);
    connect(settingsButton, &QPushButton::clicked, this, &MainWindow::showSettings);

    auto *bar = new QHBoxLayout;
    bar->addWidget(newDeckButton);
    bar->addStretch();
    bar->addWidget(settingsButton);

    m_deckPage = new QWidget(this);
    auto *deckLayout = new QVBoxLayout(m_deckPage);
    deckLayout->setContentsMargins(0, 0, 0, 0);
    deckLayout->addLayout(bar);
    deckLayout->addWidget(m_deckList, 1);
    // On the deck page only: the shortcut is inactive while the page is hidden.
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma), m_deckPage),
            &QShortcut::activated, this, &MainWindow::showSettings);
    connect(new QShortcut(QKeySequence::New, m_deckPage), &QShortcut::activated, this,
            &MainWindow::createDeck);
    connect(new QShortcut(QKeySequence::Delete, m_deckList, nullptr, nullptr, Qt::WidgetShortcut),
            &QShortcut::activated, this, [this]
            {
                if (const QTreeWidgetItem *item = m_deckList->currentItem())
                    deleteDeck(item->data(NameColumn, Qt::UserRole).toLongLong());
            });

    // Studying and settings take over the window; Back (or Esc) returns to the deck list.
    m_studyView = new StudyView(m_db, this);
    connect(m_studyView, &StudyView::closeRequested, this, &MainWindow::showDecks);
    connect(m_studyView, &StudyView::reviewed, this, [this]
            {
                refreshDecks();
                if (m_cardBrowser)
                    m_cardBrowser->reload(); // states and due dates have changed
            });

    m_settingsView = new SettingsView(this);
    connect(m_settingsView, &SettingsView::closeRequested, this, &MainWindow::showDecks);
    connect(m_settingsView, &SettingsView::restartRequested, this, &MainWindow::restartRequested);

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(m_deckPage);
    m_pages->addWidget(m_studyView);
    m_pages->addWidget(m_settingsView);
    setCentralWidget(m_pages);
    setWindowTitle(tr("Flashcards"));
    resize(720, 540);

    connect(this, &MainWindow::browseRequested, this, &MainWindow::showCards);
    connect(this, &MainWindow::studyRequested, this, &MainWindow::showStudy);

    refreshDecks();
}

void MainWindow::showCards(qint64 deckId)
{
    // One card window, reused: opening another deck's cards retargets it.
    if (!m_cardBrowser)
    {
        // A separate window, owned by this one so it closes with the app.
        m_cardBrowser = new CardBrowser(m_db, this);
        m_cardBrowser->setWindowFlag(Qt::Window);
        m_cardBrowser->resize(1100, 600);
        connect(m_cardBrowser, &CardBrowser::cardsChanged, this, &MainWindow::refreshDecks);
    }
    else
    {
        m_cardBrowser->reload(); // decks may have been added or renamed
    }
    m_cardBrowser->setFilter(CardFilter{.deckId = deckId});
    m_cardBrowser->show();
    m_cardBrowser->raise();
    m_cardBrowser->activateWindow();
}

void MainWindow::showStudy(qint64 deckId)
{
    m_studyView->start(deckId);
    m_pages->setCurrentWidget(m_studyView);
    setWindowTitle(tr("Study: %1").arg(deckName(deckId)));
}

void MainWindow::showDecks()
{
    m_studyView->stop();
    m_pages->setCurrentWidget(m_deckPage);
    setWindowTitle(tr("Flashcards"));
    m_deckList->setFocus();
}

void MainWindow::showSettings()
{
    m_pages->setCurrentWidget(m_settingsView);
    setWindowTitle(tr("Settings"));
}

void MainWindow::createDeck()
{
    QString name;
    for (;;)
    {
        bool ok = false;
        name = QInputDialog::getText(this, tr("New Deck"), tr("Name:"), QLineEdit::Normal, name, &ok)
                   .trimmed();
        if (!ok)
            return;
        if (name.isEmpty())
            continue;

        bool taken = false;
        for (int i = 0; i < m_deckList->topLevelItemCount() && !taken; ++i)
            taken = m_deckList->topLevelItem(i)->text(NameColumn).compare(name, Qt::CaseInsensitive) == 0;
        if (!taken)
            break;
        QMessageBox::warning(this, tr("New Deck"), tr("A deck named \"%1\" already exists.").arg(name));
    }

    QString error;
    const std::optional<qint64> id =
        Decks::create(m_db.connection(), name, QDateTime::currentMSecsSinceEpoch(), &error);
    if (!id)
    {
        QMessageBox::warning(this, tr("New Deck"), tr("Could not create the deck: %1").arg(error));
        return;
    }
    refreshDecks();
    for (int i = 0; i < m_deckList->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem *item = m_deckList->topLevelItem(i);
        if (item->data(NameColumn, Qt::UserRole).toLongLong() == *id)
            m_deckList->setCurrentItem(item);
    }
    if (m_cardBrowser)
        m_cardBrowser->reload(); // its deck choices are now out of date
}

void MainWindow::deleteDeck(qint64 deckId)
{
    const QTreeWidgetItem *deckItem = nullptr;
    QList<std::pair<QString, qint64>> otherDecks;
    for (int i = 0; i < m_deckList->topLevelItemCount(); ++i)
    {
        const QTreeWidgetItem *item = m_deckList->topLevelItem(i);
        const qint64 id = item->data(NameColumn, Qt::UserRole).toLongLong();
        if (id == deckId)
            deckItem = item;
        else
            otherDecks.append({item->text(NameColumn), id});
    }
    if (!deckItem)
        return;
    const QString name = deckItem->text(NameColumn);
    const int cardCount = deckItem->text(TotalColumn).toInt();

    std::optional<qint64> moveTo;
    if (cardCount == 0)
    {
        const auto answer = QMessageBox::question(
            this, tr("Delete Deck"), tr("Delete the deck \"%1\"? It has no cards.").arg(name),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return;
    }
    else
    {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Delete Deck"));

        auto *text = new QLabel(cardCount == 1
                                    ? tr("Delete the deck \"%1\"? It has 1 card.").arg(name)
                                    : tr("Delete the deck \"%1\"? It has %2 cards.").arg(name).arg(cardCount));
        text->setWordWrap(true);

        auto *keep = new QRadioButton(tr("Keep the cards, moving them to:"));
        auto *target = new QComboBox;
        for (const auto &[otherName, otherId] : otherDecks)
            target->addItem(otherName, otherId);
        auto *remove = new QRadioButton(
            tr("Delete the cards too, with their review history. This cannot be undone."));
        auto *group = new QButtonGroup(&dialog);
        group->addButton(keep);
        group->addButton(remove);

        if (otherDecks.isEmpty())
        {
            keep->setEnabled(false);
            target->setEnabled(false);
            keep->setToolTip(tr("There is no other deck to move the cards to."));
            remove->setChecked(true);
        }
        else
        {
            keep->setChecked(true); // the safe choice
            connect(keep, &QRadioButton::toggled, target, &QComboBox::setEnabled);
        }

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        QPushButton *deleteButton = buttons->addButton(tr("Delete Deck"), QDialogButtonBox::AcceptRole);
        buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
        deleteButton->setAutoDefault(false);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

        auto *keepRow = new QHBoxLayout;
        keepRow->addWidget(keep);
        keepRow->addWidget(target, 1);
        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(text);
        layout->addLayout(keepRow);
        layout->addWidget(remove);
        layout->addWidget(buttons);

        if (dialog.exec() != QDialog::Accepted)
            return;
        if (keep->isChecked())
            moveTo = target->currentData().toLongLong();
    }

    QString error;
    if (!Decks::remove(m_db.connection(), deckId, moveTo, &error))
    {
        QMessageBox::warning(this, tr("Delete Deck"), tr("Could not delete the deck: %1").arg(error));
        return;
    }
    // Keep at least one deck, as at start-up, so there is somewhere to add cards.
    Decks::seedIfEmpty(m_db.connection(), QDateTime::currentMSecsSinceEpoch());
    refreshDecks();
    if (m_cardBrowser)
        m_cardBrowser->reload(); // decks and cards have changed
}

QString MainWindow::deckName(qint64 deckId) const
{
    for (int i = 0; i < m_deckList->topLevelItemCount(); ++i)
    {
        const QTreeWidgetItem *item = m_deckList->topLevelItem(i);
        if (item->data(NameColumn, Qt::UserRole).toLongLong() == deckId)
            return item->text(NameColumn);
    }
    return QString();
}

void MainWindow::refreshDecks()
{
    QList<DeckSummary> decks;
    QString error;
    if (!Decks::list(m_db.connection(), QDateTime::currentMSecsSinceEpoch(), decks, &error))
    {
        statusBar()->showMessage(tr("Could not load decks: %1").arg(error));
        return;
    }

    const QTreeWidgetItem *current = m_deckList->currentItem();
    const QVariant selectedId = current ? current->data(NameColumn, Qt::UserRole) : QVariant();

    m_deckList->clear();
    for (const DeckSummary &deck : decks)
    {
        auto *item = new QTreeWidgetItem(m_deckList);
        item->setData(NameColumn, Qt::UserRole, deck.id);
        item->setText(NameColumn, deck.name);
        item->setText(NewColumn, QString::number(deck.newCount));
        item->setText(DueColumn, QString::number(deck.dueCount));
        item->setText(TotalColumn, QString::number(deck.totalCount));
        for (int column : {NewColumn, DueColumn, TotalColumn})
            item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
        m_deckList->setItemWidget(item, ActionsColumn, createDeckActions(deck.id));
    }
    QTreeWidgetItem *select = m_deckList->topLevelItem(0);
    for (int i = 0; i < m_deckList->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem *item = m_deckList->topLevelItem(i);
        if (selectedId.isValid() && item->data(NameColumn, Qt::UserRole) == selectedId)
            select = item;
    }
    if (select)
        m_deckList->setCurrentItem(select);

    statusBar()->showMessage(decks.size() == 1 ? tr("1 deck") : tr("%1 decks").arg(decks.size()));
}

QWidget *MainWindow::createDeckActions(qint64 deckId)
{
    auto *container = new QWidget;
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(4);

    auto *study = new QPushButton(tr("Study"), container);
    study->setToolTip(tr("Study this deck"));
    connect(study, &QPushButton::clicked, this, [this, deckId]
            { emit studyRequested(deckId); });

    auto *browse = new QPushButton(tr("Cards"), container);
    browse->setToolTip(tr("View the cards in this deck"));
    connect(browse, &QPushButton::clicked, this, [this, deckId]
            { emit browseRequested(deckId); });

    auto *remove = new QPushButton(tr("Delete"), container);
    remove->setToolTip(tr("Delete this deck (Del)"));
    connect(remove, &QPushButton::clicked, this, [this, deckId]
            { deleteDeck(deckId); });

    // Keep keyboard focus on the list rather than tabbing through every row's buttons.
    for (QPushButton *button : {study, browse, remove})
    {
        button->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(button);
    }
    return container;
}
