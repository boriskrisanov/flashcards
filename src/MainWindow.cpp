#include "MainWindow.h"

#include "Database.h"
#include "Decks.h"

#include <QDateTime>
#include <QHeaderView>
#include <QStatusBar>
#include <QTreeWidget>

namespace {

enum Column { NameColumn, NewColumn, DueColumn, TotalColumn, ColumnCount };

} // namespace

MainWindow::MainWindow(Database &db, QWidget *parent) : QMainWindow(parent), m_db(db) {
    m_deckList = new QTreeWidget(this);
    m_deckList->setColumnCount(ColumnCount);
    m_deckList->setHeaderLabels({tr("Deck"), tr("New"), tr("Due"), tr("Total")});
    m_deckList->setRootIsDecorated(false); // no sub-decks yet
    m_deckList->setUniformRowHeights(true);
    m_deckList->setAlternatingRowColors(true);
    m_deckList->setSelectionMode(QAbstractItemView::SingleSelection);

    QHeaderView *header = m_deckList->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    for (int column : {NewColumn, DueColumn, TotalColumn}) {
        header->setSectionResizeMode(column, QHeaderView::ResizeToContents);
        m_deckList->headerItem()->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }

    setCentralWidget(m_deckList);
    setWindowTitle(tr("Flashcards"));
    resize(640, 420);

    refreshDecks();
}

void MainWindow::refreshDecks() {
    QList<DeckSummary> decks;
    QString error;
    if (!Decks::list(m_db.connection(), QDateTime::currentMSecsSinceEpoch(), decks, &error)) {
        statusBar()->showMessage(tr("Could not load decks: %1").arg(error));
        return;
    }

    m_deckList->clear();
    for (const DeckSummary &deck : decks) {
        auto *item = new QTreeWidgetItem(m_deckList);
        item->setData(NameColumn, Qt::UserRole, deck.id);
        item->setText(NameColumn, deck.name);
        item->setText(NewColumn, QString::number(deck.newCount));
        item->setText(DueColumn, QString::number(deck.dueCount));
        item->setText(TotalColumn, QString::number(deck.totalCount));
        for (int column : {NewColumn, DueColumn, TotalColumn})
            item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }
    if (m_deckList->topLevelItemCount() > 0)
        m_deckList->setCurrentItem(m_deckList->topLevelItem(0));

    statusBar()->showMessage(decks.size() == 1 ? tr("1 deck") : tr("%1 decks").arg(decks.size()));
}
