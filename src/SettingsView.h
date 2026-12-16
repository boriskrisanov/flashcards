#pragma once

#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

// The settings page of the main window. Changes are saved as soon as they
// are made; there is no OK or Cancel.
class SettingsView : public QWidget
{
    Q_OBJECT

  public:
    explicit SettingsView(QWidget *parent = nullptr);

  signals:
    // The user asked to go back to the deck list.
    void closeRequested();
    // The user asked to restart the app to apply a change.
    void restartRequested();

  private:
    void scaleChosen(int index);
    void updateRestartNotice();

    QComboBox *m_scale = nullptr;
    QLabel *m_restartNotice = nullptr;
    QPushButton *m_restartButton = nullptr;
};
