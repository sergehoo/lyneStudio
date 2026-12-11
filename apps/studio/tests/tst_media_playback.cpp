// Lecture réelle des échantillons de samples/media sur ce poste : point d'entrée, fin du clip,
// relecture, changement de média, enchaînement par la session de direct. Aucune image ne doit rester
// figée : à chaque étape, de nouvelles images arrivent du décodeur.

#include "app/StudioController.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

class MediaPlaybackTest : public QObject
{
    Q_OBJECT

private:
    static QString sample(const char *name) { return QStringLiteral(LYNE_SAMPLES_DIR "/") + QLatin1String(name); }
    static bool newFrames(const MediaEngine &engine, int count = 5, int timeoutMs = 5000)
    {
        const qint64 start = engine.framesDelivered();
        return QTest::qWaitFor([&] { return engine.framesDelivered() >= start + count; }, timeoutMs);
    }

private slots:
    void initTestCase()
    {
        if (!QFile::exists(sample("lyne-mire-h264-aac.mp4")) || !QFile::exists(sample("lyne-mire-hevc-aac.mp4")))
            QSKIP("Échantillons absents : lancer tools/make-samples.sh");
    }

    void startPointStopAndReplayAfterTheEnd()
    {
        MediaEngine engine;
        engine.setMuted(true);
        engine.setStartPosition(2000);
        QSignalSpy finished(&engine, &MediaEngine::finished);
        engine.load(QUrl::fromLocalFile(sample("lyne-mire-h264-aac.mp4")));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        // Le média se place sur son point d'entrée avant de démarrer.
        QTRY_VERIFY_WITH_TIMEOUT(engine.position() >= 1900, 3000);
        QVERIFY(engine.play());
        QVERIFY(newFrames(engine));
        QVERIFY(engine.position() >= 2000);
        // Arrêt : retour au point d'entrée.
        engine.stop();
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(engine.position() - 2000) < 300, 3000);

        // Fin du clip : signalée une fois, l'état « terminé » est visible.
        QVERIFY(engine.play());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 8000);
        QVERIFY(engine.hasEnded());
        const qint64 framesAtEnd = engine.framesDelivered();
        // Relire : repart du point d'entrée, et les images arrivent de nouveau — rien de figé.
        QVERIFY(engine.play());
        QVERIFY(!engine.hasEnded());
        QVERIFY(newFrames(engine));
        QVERIFY(engine.framesDelivered() > framesAtEnd);
        QVERIFY(engine.position() >= 1900 && engine.position() < 3900);
    }

    void changingMediaWhilePlayingNeverKeepsTheOldPicture()
    {
        MediaEngine engine;
        engine.setMuted(true);
        engine.load(QUrl::fromLocalFile(sample("lyne-mire-h264-aac.mp4")));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        QVERIFY(engine.play());
        QVERIFY(newFrames(engine));
        const QString firstInfo = engine.frameInfo();
        // Un autre média, en pleine lecture : nouveau lecteur, nouvelles images, autre format décodé.
        engine.load(QUrl::fromLocalFile(sample("lyne-mire-hevc-aac.mp4")));
        QCOMPARE(engine.framesDelivered(), 0);            // compteur remis à zéro : aucune image ancienne n'est comptée
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        QVERIFY(engine.play());
        QVERIFY(newFrames(engine));
        QVERIFY(engine.error().isEmpty());
        QVERIFY2(!engine.frameInfo().isEmpty(), qPrintable(firstInfo));
        // Après la fin du second, revenir au premier : il joue aussitôt.
        engine.seek(engine.duration() - 300);
        QTRY_VERIFY_WITH_TIMEOUT(engine.hasEnded(), 6000);
        engine.load(QUrl::fromLocalFile(sample("lyne-mire-h264-aac.mp4")));
        QVERIFY(!engine.hasEnded());
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        QVERIFY(engine.play());
        QVERIFY(newFrames(engine));
    }

    // La session de direct applique la fin du clip prévue : noir, ou passage au suivant qui joue aussitôt.
    void theLiveSessionAppliesTheEndOfClipAndChainsTheNextMedia()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        StudioController studio(&library, &document, &live);
        MediaEngine engine;
        engine.setMuted(true);
        live.setMediaEngine(&engine);

        QStringList ids;
        for (const char *name : { "lyne-mire-h264-aac.mp4", "lyne-mire-hevc-aac.mp4" }) {
            MediaAsset asset;
            asset.name = QString::fromLatin1(name);
            asset.kind = "video";
            asset.path = sample(name);
            QVERIFY(library.saveMedia(asset));
            ids << asset.id;
        }
        QVERIFY(studio.newService("Enchaînement"));
        QCOMPARE(studio.addMedia(ids.at(0)), 0);
        QCOMPARE(studio.addMedia(ids.at(1)), 1);
        // Le premier passe au suivant à sa fin ; le second finit au noir (défaut d'un élément média).
        QVERIFY(studio.setBackgroundOption(0, 0, "endAction", "next"));
        QVERIFY(studio.setBackgroundOption(0, 0, "startMs", 2600));

        QVERIFY(live.goTo(0, 0));
        QCOMPARE(live.mediaEndAction(), QString("next"));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isPlaying(), 8000);
        QVERIFY(newFrames(engine));
        // Fin du premier : la session passe d'elle-même au second, qui joue.
        QTRY_COMPARE_WITH_TIMEOUT(live.liveItem(), 1, 8000);
        QCOMPARE(engine.source(), QUrl::fromLocalFile(sample("lyne-mire-hevc-aac.mp4")));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isPlaying(), 8000);
        QVERIFY(newFrames(engine));
        QCOMPARE(live.mediaEndAction(), QString("black"));
        QVERIFY(!live.isMediaEnded());

        // Fin du second : noir (le calque média est masqué), le programme reste.
        engine.seek(engine.duration() - 300);
        QTRY_VERIFY_WITH_TIMEOUT(live.isMediaEnded(), 6000);
        QVERIFY(live.isOnAir());
        // Relire : le calque revient, les images aussi.
        QVERIFY(engine.play());
        QTRY_VERIFY_WITH_TIMEOUT(!live.isMediaEnded(), 3000);
        QVERIFY(newFrames(engine));
        live.setMediaEngine(nullptr);
    }
};

QTEST_MAIN(MediaPlaybackTest)
#include "tst_media_playback.moc"
