#include "Database.h"
#include "Decks.h"
#include "MainWindow.h"

#include <QApplication>
#include <QDateTime>
#include <QMessageBox>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("flashcards"));

    Database db;
    QString error;
    if (!db.open(Database::defaultPath()))
        error = db.lastError();
    else if (!Decks::seedIfEmpty(db.connection(), QDateTime::currentMSecsSinceEpoch(), &error))
        error = QObject::tr("Could not create the default deck: %1").arg(error);

    if (!error.isEmpty()) {
        QMessageBox::critical(nullptr, QObject::tr("Flashcards"),
                              QObject::tr("Could not open the database.\n\n%1").arg(error));
        return 1;
    }

    MainWindow window(db);
    window.show();
    return app.exec();
}
