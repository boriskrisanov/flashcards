#include "AppSettings.h"

#include <QTemporaryDir>
#include <QTest>

#include <limits>

class TestSettings : public QObject
{
    Q_OBJECT

  private:
    QTemporaryDir m_dir;

  private slots:
    void initTestCase()
    {
        // Keep the user's real settings out of it.
        QVERIFY(m_dir.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
    }

    void init()
    {
        QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("flashcards"),
                  QStringLiteral("settings"))
            .clear();
    }

    void defaultScaleIsOne()
    {
        QCOMPARE(AppSettings().uiScale(), 1.0);
    }

    void scaleIsSaved()
    {
        AppSettings().setUiScale(1.25);
        QCOMPARE(AppSettings().uiScale(), 1.25);
        QVERIFY(QFile::exists(m_dir.filePath(QStringLiteral("flashcards/settings.ini"))));
    }

    void scaleIsClamped()
    {
        AppSettings().setUiScale(10.0);
        QCOMPARE(AppSettings().uiScale(), AppSettings::MaxUiScale);
        AppSettings().setUiScale(0.1);
        QCOMPARE(AppSettings().uiScale(), AppSettings::MinUiScale);
        AppSettings().setUiScale(std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(AppSettings().uiScale(), 1.0);
    }

    void invalidStoredValueIsIgnored()
    {
        QSettings raw(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("flashcards"),
                      QStringLiteral("settings"));
        raw.setValue(QStringLiteral("appearance/uiScale"), QStringLiteral("big"));
        raw.sync();
        QCOMPARE(AppSettings().uiScale(), 1.0);

        raw.setValue(QStringLiteral("appearance/uiScale"), 50);
        raw.sync();
        QCOMPARE(AppSettings().uiScale(), AppSettings::MaxUiScale);
    }

    void environmentValue_data()
    {
        QTest::addColumn<QByteArray>("existing");
        QTest::addColumn<double>("scale");
        QTest::addColumn<QByteArray>("expected");
        QTest::newRow("default, unset") << QByteArray() << 1.0 << QByteArray();
        QTest::newRow("default keeps user's") << QByteArray("1.5") << 1.0 << QByteArray("1.5");
        QTest::newRow("scaled") << QByteArray() << 1.25 << QByteArray("1.25");
        QTest::newRow("multiplies user's") << QByteArray("2") << 1.25 << QByteArray("2.5");
        QTest::newRow("bad user value") << QByteArray("x") << 1.5 << QByteArray("1.5");
        QTest::newRow("no float noise") << QByteArray() << 1.1 << QByteArray("1.1");
    }

    void environmentValue()
    {
        QFETCH(QByteArray, existing);
        QFETCH(double, scale);
        QFETCH(QByteArray, expected);
        QCOMPARE(UiScale::environmentValue(existing, scale), expected);
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
