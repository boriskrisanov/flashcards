#include "MainWindow.h"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);

    m_label = new QLabel(central);
    m_label->setAlignment(Qt::AlignCenter);
    QFont font = m_label->font();
    font.setPointSize(20);
    m_label->setFont(font);

    auto *button = new QPushButton(tr("Increment"), central);
    connect(button, &QPushButton::clicked, this, &MainWindow::increment);

    layout->addStretch();
    layout->addWidget(m_label);
    layout->addWidget(button, 0, Qt::AlignHCenter);
    layout->addStretch();

    setCentralWidget(central);
    setWindowTitle(tr("Flashcards"));
    resize(400, 300);

    m_label->setText(tr("Count: %1").arg(m_count));
}

void MainWindow::increment() {
    ++m_count;
    m_label->setText(tr("Count: %1").arg(m_count));
}
