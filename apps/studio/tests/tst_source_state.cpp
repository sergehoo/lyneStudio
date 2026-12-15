// Une source réseau (téléphone en SRT) : ses états sur une horloge simulée, et la file qui absorbe la gigue du Wi-Fi.

#include "media/FrameQueue.h"
#include "media/SourceState.h"

#include <QtTest>

using namespace lyne;

class SourceStateTest : public QObject
{
    Q_OBJECT

private slots:
    void aSourceGoesLiveFreezesThenIsLost()
    {
        SourceState source;
        QCOMPARE(source.name(), QString("stopped"));
        source.start(0);
        QCOMPARE(source.name(), QString("waiting"));
        QVERIFY(!source.visibleAt(0));
        source.frame(100);
        QCOMPARE(source.name(), QString("live"));
        source.tick(500);                                       // 400 ms sans image : encore en direct
        QCOMPARE(source.name(), QString("live"));
        source.tick(650);                                       // 550 ms : figée, la dernière image reste
        QCOMPARE(source.name(), QString("stalled"));
        QVERIFY(source.visibleAt(650));
        source.frame(700);                                      // elle repart
        QCOMPARE(source.name(), QString("live"));
        source.tick(3800);                                      // 3,1 s sans image : perdue, plus montrée
        QCOMPARE(source.name(), QString("lost"));
        QVERIFY(!source.visibleAt(3800));
        QCOMPARE(source.label(), QString("Signal perdu"));
        source.frame(4000);
        QCOMPARE(source.name(), QString("live"));
        QCOMPARE(source.frames(), 3);
    }

    void aCutReopensTheListeningWithGrowingWaitsAndAnImageResetsThem()
    {
        SourceState source;
        source.start(0);
        source.frame(10);
        source.disconnected(100);
        QCOMPARE(source.name(), QString("reconnecting"));
        QVERIFY(source.visibleAt(1000));                       // coupure brève : l'image figée reste
        QVERIFY(!source.visibleAt(3100));
        QVERIFY(!source.retryDue(599));
        QVERIFY(source.retryDue(600));                          // 0,5 s
        source.retrying(600);
        QCOMPARE(source.name(), QString("waiting"));
        QCOMPARE(source.attempts(), 1);
        QVERIFY(source.label().contains("reconnexion 1"));
        const QList<qint64> waits { 1000, 2000, 4000, 5000, 5000 };
        qint64 now = 600;
        for (qint64 wait : waits) {
            source.disconnected(now);
            QCOMPARE(source.nextRetryAt(), now + wait);         // attentes croissantes, plafonnées à 5 s
            now += wait;
            source.retrying(now);
        }
        source.frame(now + 10);                                 // une image : on repart de l'attente la plus courte
        QCOMPARE(source.attempts(), 0);
        source.disconnected(now + 20);
        QCOMPARE(source.nextRetryAt(), now + 20 + 500);
    }

    void aFatalErrorStopsAndSaysWhy()
    {
        SourceState source;
        source.start(0);
        source.failed(10, "Le port 9000 est déjà pris.", false);    // non fatale : on réessaiera
        QCOMPARE(source.name(), QString("reconnecting"));
        QCOMPARE(source.reason(), QString("Le port 9000 est déjà pris."));
        source.failed(20, "Mot de passe SRT refusé.", true);
        QCOMPARE(source.name(), QString("error"));
        QVERIFY(source.label().contains("Mot de passe"));
        QVERIFY(!source.retryDue(100000));
        source.frame(30);                                       // rien ne la relance seule
        QCOMPARE(source.name(), QString("error"));
        source.start(40);
        QCOMPARE(source.name(), QString("waiting"));
        source.stop();
        source.tick(100000);
        QCOMPARE(source.name(), QString("stopped"));
        QVERIFY(!source.visibleAt(100000));
    }

    // Images à 30 i/s qui arrivent avec ±15 ms de gigue : toutes montrées, dans l'ordre, à intervalle régulier.
    void theQueueAbsorbsJitterAndShowsEveryFrameInOrder()
    {
        FrameQueue queue(80, 4);
        const qint64 jitter[] = { 0, 12, -9, 15, -14, 3, 8, -15, 11, -4 };
        QList<qint64> shownAt;
        QList<int> shownIds;
        int next = 0;
        for (qint64 now = 0; now < 700; ++now) {
            while (next < 10 && now >= next * 33 + 15 + jitter[next]) {
                queue.push(next * 33, next, now);
                ++next;
            }
            if (const auto entry = queue.take(now)) {
                shownAt << now;
                shownIds << entry->id;
            }
        }
        QCOMPARE(shownIds, QList<int>({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }));
        QCOMPARE(queue.dropped(), 0);
        for (qsizetype i = 1; i < shownAt.size(); ++i)
            QVERIFY2(qAbs(shownAt.at(i) - shownAt.at(i - 1) - 33) <= 15, qPrintable(QString::number(shownAt.at(i) - shownAt.at(i - 1))));
    }

    // Une rafale (le Wi-Fi rend d'un coup ce qu'il retenait) : on rattrape en sautant les plus anciennes ; jamais une
    // image plus ancienne que la précédente.
    void aBurstIsCaughtUpWithoutEverGoingBack()
    {
        FrameQueue queue(80, 4);
        queue.push(5000, 0, 0);
        QVERIFY(!queue.take(50));
        QCOMPARE(queue.take(80)->id, 0);
        for (int i = 1; i <= 10; ++i)
            queue.push(5000 + i * 33, i, 500);                   // dix images arrivent ensemble, en retard
        QCOMPARE(queue.size(), 4);                               // bornée : les six plus anciennes sautées
        QCOMPARE(queue.dropped(), 6);
        QVERIFY(queue.showAt(5000 + 10 * 33) <= 500 + 80 + 40);  // la plus récente part au retard réglé (à une image près)
        const auto first = queue.take(520);
        QVERIFY(first.has_value());
        QVERIFY(first->id >= 7);
        queue.push(5000 + 5 * 33, 5, 510);                       // plus ancienne que ce qui est montré : refusée
        QVERIFY(queue.dropped() >= 7);
        int last = first->id;
        for (qint64 now = 501; now < 900; ++now) {
            if (const auto entry = queue.take(now)) {
                QVERIFY(entry->id > last);
                last = entry->id;
            }
        }
        QCOMPARE(last, 10);
        // La source redémarre (horodatage qui recule beaucoup) : nouvelle base, elle repart.
        queue.push(0, 100, 2000);
        QCOMPARE(queue.take(2080)->id, 100);
    }
};

QTEST_APPLESS_MAIN(SourceStateTest)
#include "tst_source_state.moc"
