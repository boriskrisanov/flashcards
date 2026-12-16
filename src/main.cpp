#include "AppSettings.h"
#include "Database.h"
#include "Decks.h"
#include "MainWindow.h"

#include <QApplication>
#include <QDateTime>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    // The interface scale can only be set before the application exists.
    UiScale::applyBeforeApplication();

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("flashcards"));

    Database db;
    QString error;
    if (!db.open(Database::defaultPath()))
        error = db.lastError();
    else if (!Decks::seedIfEmpty(db.connection(), QDateTime::currentMSecsSinceEpoch(), &error))
        error = QObject::tr("Could not create the default deck: %1").arg(error);

    if (!error.isEmpty())
    {
        QMessageBox::critical(nullptr, QObject::tr("Flashcards"),
                              QObject::tr("Could not open the database.\n\n%1").arg(error));
        return 1;
    }

    bool restart = false;
    MainWindow window(db);
    QObject::connect(&window, &MainWindow::restartRequested, &app, [&]
                     {
        restart = true;
        QApplication::closeAllWindows();
        QApplication::quit(); });
    window.show();
    const int status = app.exec();

    // Restart once this copy has let go of the database.
    if (restart)
    {
        db.close();
        if (!UiScale::restart(QApplication::arguments().mid(1)))
            qWarning("Could not restart the app");
    }
    return status;
}
