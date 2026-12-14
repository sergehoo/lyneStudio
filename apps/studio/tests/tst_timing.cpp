// Les instruments de mesure de la phase 1 : cadence d'une sortie et retard du fil principal.

#include "core/MainThreadWatchdog.h"
#include "outputs/FrameClock.h"

#include <QThread>
#include <QtTest>

using namespace lyne;

class TimingTest : public QObject
{
    Q_OBJECT

private slots:
    void aRegularCadenceHasNoLateFrameAndHitchesAreCounted()
    {
        const double period = 1000.0 / 60.0;
        QList<qint64> stamps { 0 };
        for (int i = 0; i < 120; ++i)
            stamps << stamps.constLast() + qint64(period * 1e6);
        FrameClock::Stats steady = FrameClock::compute(stamps, period);
        QCOMPARE(steady.frames, 121);
        QCOMPARE(steady.late, 0);
        QCOMPARE(steady.over50, 0);
        QVERIFY(qAbs(steady.fps - 60.0) < 0.1);
        QVERIFY(qAbs(steady.p99Ms - period) < 0.01);

        // Une image tardive (40 ms) et un à-coup (70 ms).
        stamps << stamps.constLast() + 40'000'000;
        stamps << stamps.constLast() + 70'000'000;
        const FrameClock::Stats hitchy = FrameClock::compute(stamps, period);
        QCOMPARE(hitchy.late, 2);
        QCOMPARE(hitchy.over50, 1);
        QVERIFY(qAbs(hitchy.maxMs - 70.0) < 0.01);
        QVERIFY(hitchy.lateShare > 0.015 && hitchy.lateShare < 0.02);
        QCOMPARE(FrameClock::compute({}, period).frames, 0);
        QCOMPARE(FrameClock::compute({ 5 }, period).p99Ms, 0.0);
    }

    void theWatchdogSeesAFreeMainThreadAndABlockedOne()
    {
        MainThreadWatchdog watchdog;
        watchdog.start(5);
        QTest::qWait(300);
        const MainThreadWatchdog::Stats free = watchdog.stats();
        QVERIFY2(free.samples >= 20, qPrintable(QString::number(free.samples)));
        QVERIFY2(free.p50Ms < 20, qPrintable(QString::number(free.p50Ms)));

        // Le fil principal bloqué 150 ms (comme une lecture de fichier sur ce fil) : le retard se voit.
        QThread::msleep(150);
        QTest::qWait(100);
        watchdog.stop();
        const MainThreadWatchdog::Stats blocked = watchdog.stats();
        QVERIFY2(blocked.maxMs >= 140, qPrintable(QString::number(blocked.maxMs)));
        QVERIFY(blocked.over100 >= 1 && blocked.over50 >= blocked.over100);
        QVERIFY(!watchdog.isRunning());
        // Arrêté, plus rien ne s'ajoute.
        const int samples = watchdog.stats().samples;
        QTest::qWait(60);
        QCOMPARE(watchdog.stats().samples, samples);
    }
};

QTEST_MAIN(TimingTest)
#include "tst_timing.moc"
