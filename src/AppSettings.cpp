#include "AppSettings.h"

#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>

#include <algorithm>
#include <cmath>
#include <optional>

namespace
{

const QString UiScaleKey = QStringLiteral("appearance/uiScale");
const QString AddReverseKey = QStringLiteral("cards/addReversePrompt");
constexpr char ScaleVariable[] = "QT_SCALE_FACTOR";

double clampScale(double scale)
{
    if (!std::isfinite(scale))
        return 1.0;
    return std::clamp(scale, AppSettings::MinUiScale, AppSettings::MaxUiScale);
}

// QT_SCALE_FACTOR as it was before this process changed it; nullopt if unset.
std::optional<QByteArray> originalVariable;
double activeScale = 1.0;

} // namespace

AppSettings::AppSettings()
    : m_settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("flashcards"),
                 QStringLiteral("settings"))
{
}

double AppSettings::uiScale() const
{
    bool ok = false;
    const double scale = m_settings.value(UiScaleKey, 1.0).toDouble(&ok);
    return ok ? clampScale(scale) : 1.0;
}

bool AppSettings::addReversePrompt() const
{
    return m_settings.value(AddReverseKey, false).toBool();
}

void AppSettings::setAddReversePrompt(bool reverse)
{
    m_settings.setValue(AddReverseKey, reverse);
    m_settings.sync();
}

void AppSettings::setUiScale(double scale)
{
    m_settings.setValue(UiScaleKey, clampScale(scale));
    m_settings.sync();
}

namespace UiScale
{

QByteArray environmentValue(const QByteArray &existing, double scale)
{
    bool ok = false;
    double base = existing.toDouble(&ok);
    if (!ok || !(base > 0.0))
        base = 1.0;
    if (scale == 1.0)
        return existing; // leave the user's own setting, or its absence, alone
    return QByteArray::number(base * scale, 'g', 6);
}

void applyBeforeApplication()
{
    Q_ASSERT(!QCoreApplication::instance());
    if (qEnvironmentVariableIsSet(ScaleVariable))
        originalVariable = qgetenv(ScaleVariable);

    activeScale = AppSettings().uiScale();
    const QByteArray value = environmentValue(originalVariable.value_or(QByteArray()), activeScale);
    if (!value.isEmpty())
        qputenv(ScaleVariable, value);
}

double active()
{
    return activeScale;
}

bool restart(const QStringList &arguments)
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    if (originalVariable)
        environment.insert(QString::fromLatin1(ScaleVariable), QString::fromLocal8Bit(*originalVariable));
    else
        environment.remove(QString::fromLatin1(ScaleVariable));

    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());
    process.setArguments(arguments);
    process.setProcessEnvironment(environment);
    return process.startDetached();
}

} // namespace UiScale
