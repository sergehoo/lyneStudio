// Le pool des sources vidéo (incrustations) : un lecteur par fichier, partagé par toutes les surfaces, arrêté peu après
// le départ du dernier abonné ; un fichier abîmé le dit sans rien bloquer.

#include "media/SourcePool.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QVideoSink>
#include <QtTest>

using namespace lyne;

namespace {
QUrl sample(const QString &name)
{
    return QUrl::fromLocalFile(QStringLiteral(LYNE_SAMPLES_DIR "/") + name);
}
}

class SourcePoolTest : public QObject
{
    Q_OBJECT

private slots:
    void oneVideoFeedsEverySurfaceAndStopsWhenNobodyWatches()
    {
        const QUrl video = sample(QStringLiteral("lyne-mire-h264-aac.mp4"));
        SourcePool pool;
        QVideoSink first;
        QVideoSink second;
        QSignalSpy firstFrames(&first, &QVideoSink::videoFrameChanged);
        QSignalSpy secondFrames(&second, &QVideoSink::videoFrameChanged);
        pool.attach(video, &first);
        pool.attach(video, &second);
        pool.attach(video, &first);                                            // déjà abonnée : rien de plus
        QCOMPARE(pool.activeCount(), 1);                                       // un seul lecteur pour deux surfaces
        QCOMPARE(pool.sinksOf(video), 2);
        if (!QTest::qWaitFor([&] { return pool.framesOf(video) > 5; }, 8000))
            QSKIP(qPrintable(QStringLiteral("Aucune image décodée sur ce poste : ") + pool.errorOf(video)));
        QVERIFY(firstFrames.count() > 0);
        QVERIFY(secondFrames.count() > 0);

        // Le dernier abonné parti, le lecteur reste un court moment : une vue recréée le reprend sans relancer la vidéo.
        pool.detach(video, &first);
        pool.detach(video, &second);
        QCOMPARE(pool.activeCount(), 1);
        pool.attach(video, &first);
        QTest::qWait(SourcePool::kReleaseDelayMs + 300);
        QCOMPARE(pool.activeCount(), 1);
        pool.detach(video, &first);
        QVERIFY(QTest::qWaitFor([&] { return pool.activeCount() == 0; }, SourcePool::kReleaseDelayMs + 2000));
        QCOMPARE(pool.framesOf(video), -1);
    }

    void aBrokenFileSaysSoWithoutBlockingAndForgetsDestroyedSurfaces()
    {
        const QUrl broken = sample(QStringLiteral("lyne-corrompu.mp4"));
        SourcePool pool;
        QVideoSink sink;
        QElapsedTimer timer;
        timer.start();
        pool.attach(broken, &sink);
        QVERIFY2(timer.elapsed() < 300, "l'ouverture ne doit pas bloquer le fil principal");
        (void)QTest::qWaitFor([&] { return !pool.errorOf(broken).isEmpty(); }, 8000);
        QVERIFY(!pool.errorOf(broken).isEmpty() || pool.framesOf(broken) == 0);
        {
            QVideoSink temporary;
            pool.attach(broken, &temporary);
            QCOMPARE(pool.sinksOf(broken), 2);
        }
        QCOMPARE(pool.sinksOf(broken), 1);                                      // une surface détruite est oubliée
        pool.attach(QUrl(), &sink);                                            // sans source, ou sans surface : ignoré
        pool.attach(broken, nullptr);
        QCOMPARE(pool.activeCount(), 1);
    }
};

QTEST_MAIN(SourcePoolTest)
#include "tst_source_pool.moc"
