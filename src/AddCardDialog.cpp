#include "AddCardDialog.h"

#include "AppSettings.h"
#include "Cards.h"
#include "Database.h"
#include "Decks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{

QPlainTextEdit *makeField(QWidget *parent)
{
    auto *edit = new QPlainTextEdit(parent);
    edit->setTabChangesFocus(true); // Tab moves to the next field, as users expect
    edit->setMinimumHeight(edit->fontMetrics().lineSpacing() * 4);
    return edit;
}

} // namespace

AddCardDialog::AddCardDialog(Database &db, std::optional<qint64> deckId, QWidget *parent)
    : QDialog(parent), m_db(db)
{
    setWindowTitle(tr("Add Card"));
    setUpUi(deckId);
}

AddCardDialog::AddCardDialog(Database &db, const CardRow &card, QWidget *parent)
    : QDialog(parent), m_db(db), m_cardId(card.id)
{
    setWindowTitle(tr("Edit Card"));
    setUpUi(card.deckId);
    m_deckCombo->setEnabled(false);
    m_front->setPlainText(card.front);
    m_back->setPlainText(card.back);
    m_front->moveCursor(QTextCursor::End);
}

void AddCardDialog::setUpUi(std::optional<qint64> deckId)
{
    m_deckCombo = new QComboBox(this);
    QList<DeckSummary> decks;
    if (Decks::list(m_db.connection(), QDateTime::currentMSecsSinceEpoch(), decks))
    {
        for (const DeckSummary &deck : decks)
            m_deckCombo->addItem(deck.name, deck.id);
    }
    if (deckId)
    {
        const int index = m_deckCombo->findData(*deckId);
        if (index >= 0)
            m_deckCombo->setCurrentIndex(index);
    }

    m_front = makeField(this);
    m_back = makeField(this);

    auto *form = new QFormLayout;
    form->addRow(tr("&Deck:"), m_deckCombo);
    form->addRow(tr("&Front:"), m_front);
    form->addRow(tr("&Back:"), m_back);
    if (!m_cardId)
    {
        m_reverse = new QCheckBox(tr("Also ask in &reverse (back → front)"), this);
        m_reverse->setToolTip(tr("Adds a second prompt that shows the back and asks for the "
                                 "front. Each direction is scheduled on its own."));
        m_reverse->setChecked(AppSettings().addReversePrompt());
        connect(m_reverse, &QCheckBox::toggled, this,
                [](bool on)
                { AppSettings().setAddReversePrompt(on); });
        form->addRow(QString(), m_reverse);
    }

    m_status = new QLabel(this);
    m_status->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(m_cardId ? QDialogButtonBox::Cancel
                                                  : QDialogButtonBox::Close,
                                         this);
    if (m_cardId)
    {
        m_addButton = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
        m_addButton->setToolTip(tr("Save the changes (Ctrl+Enter)"));
    }
    else
    {
        m_addButton = buttons->addButton(tr("Add"), QDialogButtonBox::AcceptRole);
        m_addButton->setToolTip(tr("Add the card and start the next one (Ctrl+Enter)"));
    }
    m_addButton->setDefault(true);
    // `accepted` is deliberately left unconnected: adding keeps the dialog open.
    connect(m_addButton, &QPushButton::clicked, this, &AddCardDialog::submit);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Plain Enter inserts a new line inside a field, so adding uses Ctrl+Enter,
    // caught on the fields themselves (see eventFilter).
    m_front->installEventFilter(this);
    m_back->installEventFilter(this);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form, 1);
    layout->addWidget(m_status);
    layout->addWidget(buttons);

    connect(m_front, &QPlainTextEdit::textChanged, this, &AddCardDialog::updateAddButton);
    connect(m_back, &QPlainTextEdit::textChanged, this, &AddCardDialog::updateAddButton);

    if (m_deckCombo->count() == 0 && !m_cardId)
        m_status->setText(tr("There are no decks to add cards to."));
    updateAddButton();
    resize(480, 360);
    m_front->setFocus();
}

bool AddCardDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress)
    {
        const auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && key->modifiers().testFlag(Qt::ControlModifier))
        {
            submit();
            return true; // never insert a line break for Ctrl+Enter
        }
    }
    return QDialog::eventFilter(watched, event);
}

void AddCardDialog::updateAddButton()
{
    m_addButton->setEnabled(m_deckCombo->count() > 0 && !m_front->toPlainText().trimmed().isEmpty() && !m_back->toPlainText().trimmed().isEmpty());
}

void AddCardDialog::submit()
{
    if (!m_addButton->isEnabled())
        return; // Ctrl+Enter bypasses the button's enabled state
    if (m_cardId)
        saveCard();
    else
        addCard();
}

void AddCardDialog::saveCard()
{
    const QString front = m_front->toPlainText().trimmed();
    const QString back = m_back->toPlainText().trimmed();

    QString error;
    if (!Cards::update(m_db.connection(), *m_cardId, front, back,
                       QDateTime::currentMSecsSinceEpoch(), &error))
    {
        m_status->setText(tr("Could not save the card: %1").arg(error));
        return;
    }
    emit cardEdited(*m_cardId);
    accept();
}

void AddCardDialog::addCard()
{
    const qint64 deckId = m_deckCombo->currentData().toLongLong();
    // Surrounding blank lines and spaces are never intentional; inner ones are kept.
    const QString front = m_front->toPlainText().trimmed();
    const QString back = m_back->toPlainText().trimmed();

    QString error;
    QList<PromptKind> kinds{PromptKind::Forward};
    if (m_reverse->isChecked())
        kinds << PromptKind::Reverse;
    const std::optional<qint64> id = Cards::create(m_db.connection(), deckId, front, back, kinds,
                                                   QDateTime::currentMSecsSinceEpoch(), &error);
    if (!id)
    {
        m_status->setText(tr("Could not add the card: %1").arg(error));
        return;
    }

    const QString shown = fontMetrics().elidedText(front.simplified(), Qt::ElideRight, 240);
    m_status->setText(kinds.size() > 1
                          ? tr("Added “%1” to %2, asked both ways.").arg(shown, m_deckCombo->currentText())
                          : tr("Added “%1” to %2.").arg(shown, m_deckCombo->currentText()));
    m_front->clear();
    m_back->clear();
    m_front->setFocus();
    emit cardAdded(*id, deckId);
}
