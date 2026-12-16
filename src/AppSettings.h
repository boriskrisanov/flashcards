#pragma once

#include <QByteArray>
#include <QSettings>

// User preferences, stored in <config>/flashcards/settings.ini (on Linux,
// ~/.config/flashcards/settings.ini). Separate from the database: these
// belong to this computer, not to the collection.
class AppSettings
{
  public:
    AppSettings();

    // Interface scale on top of the system's display scaling: 1.0 = 100 %.
    // Applied at startup, so a change needs a restart.
    double uiScale() const;
    void setUiScale(double scale);

    // Whether new cards are also asked back to front.
    bool addReversePrompt() const;
    void setAddReversePrompt(bool reverse);

    static constexpr double MinUiScale = 0.5;
    static constexpr double MaxUiScale = 3.0;

  private:
    QSettings m_settings;
};

namespace UiScale
{

// The value to give QT_SCALE_FACTOR: the user's own QT_SCALE_FACTOR (if any,
// e.g. from their environment) multiplied by `scale`. Empty if nothing needs
// setting.
QByteArray environmentValue(const QByteArray &existing, double scale);

// Sets QT_SCALE_FACTOR from the saved setting. Must run before the
// QApplication is created; remembers the original value for restart().
void applyBeforeApplication();

// The scale this process was started with.
double active();

// Starts a new copy of the app, with the environment it was started with (so
// the scale is not applied twice). Call after the event loop has finished.
bool restart(const QStringList &arguments);

} // namespace UiScale
