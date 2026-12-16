#include "Database.h"
#include "MainWindow.h"

#include <QApplication>
#include <QMessageBox>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("flashcards"));

    Database db;
    if (!db.open(Database::defaultPath())) {
        QMessageBox::critical(nullptr, QObject::tr("Flashcards"),
                              QObject::tr("Could not open the database.\n\n%1").arg(db.lastError()));
        return 1;
    }

    MainWindow window;
    window.show();
    return app.exec();
}
