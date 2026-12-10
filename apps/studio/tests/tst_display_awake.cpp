// Maintien des écrans allumés : la demande est tenue seulement quand elle est
// nécessaire, et c'est le système lui-même (« pmset -g assertions ») qui dit
// si elle l'est.

#include "core/DisplayAwake.h"
#include "core/PowerAssertion.h"

#include <QCoreApplication>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>

using namespace lyne;

namespace {

// Nombre de demandes « ne pas éteindre l'écran » que le système attribue à CE programme sous le nom de Lyne.
int assertionsSeenBySystem()
{
    QProcess pmset;
    pmset.start("/usr/bin/pmset", { "-g", "assertions" });
    if (!pmset.waitForFinished(5000))
        return -1;
    const QString needle = QStringLiteral("pid %1(").arg(QCoreApplication::applicationPid());
    int count = 0;
    const QStringList lines = QString::fromUtf8(pmset.readAllStandardOutput()).split('\n');
    for (const QString &line : lines) {
        if (line.contains(needle) && line.contains("PreventUserIdleDisplaySleep") && line.contains(DisplayAwake::assertionName()))
            ++count;
    }
    return count;
}

} // namespace

class DisplayAwakeTest : public QObject
{
    Q_OBJECT

private slots:
    void nothingIsHeldAtRest()
    {
        DisplayAwake awake;
        QVERIFY(!awake.isNeeded());
        QVERIFY(!awake.isActive());
        QVERIFY(awake.statusText().isEmpty());
        if (awake.isSupported())
            QCOMPARE(assertionsSeenBySystem(), 0);
    }

    void theSystemHoldsTheRequestOnlyWhileNeeded()
    {
        DisplayAwake awake;
        if (!awake.isSupported())
            QSKIP("Pas de maintien des écrans écrit pour cette plateforme : non vérifié ici.");
        QSignalSpy changes(&awake, &DisplayAwake::changed);

        awake.setNeeded(true);
        QVERIFY(awake.isActive());
        QCOMPARE(assertionsSeenBySystem(), 1);
        QVERIFY(!awake.statusText().isEmpty());
        QCOMPARE(changes.count(), 1);

        // Redemander ne cumule pas les demandes.
        awake.setNeeded(true);
        QCOMPARE(assertionsSeenBySystem(), 1);
        QCOMPARE(changes.count(), 1);

        // Plus nécessaire : rendue aussitôt, le poste retrouve sa veille habituelle.
        awake.setNeeded(false);
        QVERIFY(!awake.isActive());
        QCOMPARE(assertionsSeenBySystem(), 0);
        QVERIFY(awake.statusText().isEmpty());
        QCOMPARE(changes.count(), 2);

        // Et elle se reprend proprement.
        awake.setNeeded(true);
        QCOMPARE(assertionsSeenBySystem(), 1);
        awake.setNeeded(false);
        QCOMPARE(assertionsSeenBySystem(), 0);
    }

    void theRequestDoesNotOutliveTheProgramObject()
    {
        if (!native::displaySleepInhibitionSupported())
            QSKIP("Pas de maintien des écrans écrit pour cette plateforme : non vérifié ici.");
        {
            DisplayAwake awake;
            awake.setNeeded(true);
            QCOMPARE(assertionsSeenBySystem(), 1);
        }
        QCOMPARE(assertionsSeenBySystem(), 0);
    }

    void aPlatformThatCannotDoItSaysSo()
    {
        DisplayAwake awake;
        if (awake.isSupported()) {
            // Sur ce poste la demande est possible : on vérifie au moins que l'inactivité se mesure.
            QVERIFY(native::secondsSinceUserInput() >= 0.0);
            return;
        }
        awake.setNeeded(true);
        QVERIFY(awake.isNeeded());
        QVERIFY(!awake.isActive());
        // L'opérateur est prévenu : rien ne laisse croire que la veille est empêchée.
        QVERIFY(awake.statusText().contains("Jamais"));
    }
};

QTEST_GUILESS_MAIN(DisplayAwakeTest)
#include "tst_display_awake.moc"
