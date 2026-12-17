#include "CardBrowser.h"

#include "AddCardDialog.h"
#include "CardInfoView.h"
#include "CardTableModel.h"
#include "Database.h"
#include "Decks.h"

#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

CardBrowser::CardBrowser(Database &db, QWidget *parent)
    : QWidget(parent), m_db(db)
{
    // Toolbar: scope and search.
    m_deckCombo = new QComboBox(this);
    m_deckCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_deckCombo->setToolTip(tr("Which deck to show"));

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search front and back"));
    m_search->setClearButtonEnabled(true);

    m_countLabel = new QLabel(this);

    m_addButton = new QPushButton(tr("Add Card"), this);
    m_addButton->setToolTip(tr("Add a card (Ctrl+N)"));
    m_addButton->setShortcut(QKeySequence::New);
    connect(m_addButton, &QPushButton::clicked, this, &CardBrowser::openAddCard);

    m_infoButton = new QPushButton(tr("Info"), this);
    m_infoButton->setToolTip(tr("Show or hide the selected card's review history and FSRS values (Ctrl+I)"));
    m_infoButton->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_I));
    m_infoButton->setCheckable(true);
    m_infoButton->setChecked(true);

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(m_deckCombo);
    toolbar->addWidget(m_search, 1);
    toolbar->addWidget(m_countLabel);
    toolbar->addWidget(m_infoButton);
    toolbar->addWidget(m_addButton);

    // Table.
    m_model = new CardTableModel(this);
    m_proxy = new QSortFilterProxyModel(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(CardTableModel::SortRole);

    m_table = new QTableView(this);
    m_table->setModel(m_proxy);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(CardTableModel::CreatedColumn, Qt::AscendingOrder);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);
    m_table->setShowGrid(false);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);

    QHeaderView *header = m_table->horizontalHeader();
    header->setHighlightSections(false);
    header->setSectionResizeMode(CardTableModel::FrontColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(CardTableModel::BackColumn, QHeaderView::Stretch);
    for (int column : {CardTableModel::DeckColumn, CardTableModel::PromptsColumn,
                       CardTableModel::StateColumn,
                       CardTableModel::DueColumn, CardTableModel::CreatedColumn})
        header->setSectionResizeMode(column, QHeaderView::ResizeToContents);

    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &CardBrowser::updateInfoPanel);
    connect(m_table, &QTableView::doubleClicked, this, &CardBrowser::openEditCard);

    // Shown instead of the table when nothing matches.
    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setEnabled(false); // greyed-out text

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_table);
    m_stack->addWidget(m_emptyLabel);

    // Side panel with the selected card's details.
    m_info = new CardInfoView(m_db, this);
    m_info->setMinimumWidth(280);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->addWidget(m_stack);
    m_splitter->addWidget(m_info);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setCollapsible(0, false);
    connect(m_infoButton, &QPushButton::toggled, m_info, &QWidget::setVisible);
    connect(m_infoButton, &QPushButton::toggled, this, &CardBrowser::updateInfoPanel);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbar);
    layout->addWidget(m_splitter, 1);

    // Search runs shortly after typing stops rather than on every key.
    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(200);
    connect(m_search, &QLineEdit::textChanged, m_searchTimer, qOverload<>(&QTimer::start));
    connect(m_searchTimer, &QTimer::timeout, this, [this]
            {
        CardFilter next = m_filter;
        next.search = m_search->text();
        setFilter(next); });

    connect(m_deckCombo, &QComboBox::activated, this, [this](int index)
            {
        CardFilter next = m_filter;
        const QVariant data = m_deckCombo->itemData(index);
        next.deckId = data.isValid() ? std::optional<qint64>(data.toLongLong()) : std::nullopt;
        setFilter(next); });

    reload();
}

void CardBrowser::setFilter(const CardFilter &filter)
{
    const CardFilter previous = m_filter;
    m_filter = filter;

    // Reflect the filter in the controls without triggering them again.
    const int comboIndex = m_filter.deckId ? m_deckCombo->findData(*m_filter.deckId) : 0;
    if (comboIndex < 0)
        m_filter.deckId.reset(); // the deck is gone (deleted): show all decks
    m_deckCombo->setCurrentIndex(comboIndex >= 0 ? comboIndex : 0);
    if (m_search->text() != m_filter.search)
    {
        const QSignalBlocker blocker(m_search);
        m_search->setText(m_filter.search);
        m_searchTimer->stop();
    }

    reloadCards();
    if (m_filter != previous)
        emit filterChanged(m_filter);
}

void CardBrowser::reload()
{
    reloadDecks();
    setFilter(m_filter);
}

void CardBrowser::reloadDecks()
{
    m_deckCombo->clear();
    m_deckCombo->addItem(tr("All decks")); // no data = no deck filter

    QList<DeckSummary> decks;
    if (Decks::list(m_db.connection(), QDateTime::currentMSecsSinceEpoch(), decks))
    {
        for (const DeckSummary &deck : decks)
            m_deckCombo->addItem(deck.name, deck.id);
    }
}

void CardBrowser::reloadCards()
{
    // Keep the selection across the reload, for the cards still listed.
    const QList<qint64> selected = selectedCardIds();

    QList<CardRow> cards;
    QString error;
    const bool ok = Cards::list(m_db.connection(), m_filter, cards, &error);
    m_model->setCards(ok ? std::move(cards) : QList<CardRow>{});

    // The deck column is only informative when showing more than one deck.
    m_table->setColumnHidden(CardTableModel::DeckColumn, m_filter.deckId.has_value());

    const int count = m_model->rowCount();
    m_countLabel->setText(count == 1 ? tr("1 card") : tr("%1 cards").arg(count));

    if (!ok)
    {
        m_emptyLabel->setText(tr("Could not load cards: %1").arg(error));
    }
    else if (count == 0)
    {
        m_emptyLabel->setText(!m_filter.search.trimmed().isEmpty()
                                  ? tr("No cards match “%1”.").arg(m_filter.search.trimmed())
                              : m_filter.deckId ? tr("This deck has no cards yet.")
                                                : tr("There are no cards yet."));
    }
    m_stack->setCurrentWidget(ok && count > 0 ? static_cast<QWidget *>(m_table) : m_emptyLabel);
    selectCards(selected);
    updateInfoPanel();

    updateTitle();
}

void CardBrowser::updateTitle()
{
    const QString scope = m_filter.deckId ? m_deckCombo->currentText() : tr("All decks");
    setWindowTitle(tr("Cards: %1").arg(scope));
}

void CardBrowser::openAddCard()
{
    // Non-modal, so the list stays usable and shows each card as it is added.
    auto *dialog = new AddCardDialog(m_db, m_filter.deckId, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &AddCardDialog::cardAdded, this, [this]
            {
        reloadCards();
        emit cardsChanged(); });
    dialog->show();
}

void CardBrowser::openEditCard(const QModelIndex &index)
{
    if (!index.isValid())
        return;
    const CardRow &card = m_model->card(m_proxy->mapToSource(index).row());
    // Window-modal: the dialog holds a copy of the card, so the list must not
    // change underneath it.
    auto *dialog = new AddCardDialog(m_db, card, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &AddCardDialog::cardEdited, this, [this]
            {
        reloadCards();
        emit cardsChanged(); });
    dialog->open();
}

QList<qint64> CardBrowser::selectedCardIds() const
{
    QList<qint64> ids;
    for (const QModelIndex &index : m_table->selectionModel()->selectedRows())
        ids << index.data(CardTableModel::CardIdRole).toLongLong();
    return ids;
}

void CardBrowser::selectCards(const QList<qint64> &ids)
{
    const QSet<qint64> wanted(ids.cbegin(), ids.cend());
    QItemSelection selection;
    QModelIndex first;
    for (int row = 0; row < m_proxy->rowCount(); ++row)
    {
        const QModelIndex index = m_proxy->index(row, 0);
        if (wanted.contains(index.data(CardTableModel::CardIdRole).toLongLong()))
        {
            selection.select(index, index);
            if (!first.isValid())
                first = index;
        }
    }
    m_table->selectionModel()->select(
        selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (first.isValid())
        m_table->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
}

void CardBrowser::updateInfoPanel()
{
    if (!m_info->isVisibleTo(this))
        return; // hidden: nothing to keep up to date
    const QList<qint64> ids = selectedCardIds();
    if (ids.size() == 1)
        m_info->setCard(ids.first());
    else if (ids.isEmpty())
        m_info->setCard(std::nullopt, tr("Select a card to see its review history and FSRS values."));
    else
        m_info->setCard(std::nullopt, tr("%1 cards selected.").arg(ids.size()));
}
