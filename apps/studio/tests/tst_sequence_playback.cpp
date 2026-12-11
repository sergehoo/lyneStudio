// Lecture d'une séquence sur l'horloge commune, avec de vrais médias : chaque clip a son lecteur, démarré à
// l'instant du clip au bon point du média, tenu à l'horloge ; pause, recherche, fin, boucle ; et dans la régie,
// envoi au programme, retouche hors antenne et règle de fin du conducteur.

#include "content/SlideBuilder.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "media/MediaWaveform.h"
#include "presentation/LiveSession.h"
#include "presentation/SequencePlayer.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <QThreadPool>

using namespace lyne;

namespace {

QString sample(const QString &name)
{
    return QDir(QStringLiteral(LYNE_SAMPLES_DIR)).filePath(name);
}

// Une diapositive résolue comme le ferait la régie, sans bibliothèque : les médias sont donnés directement.
QVariantMap resolved(const Sequence &sequence, const QVariantMap &media, const QString &id = QStringLiteral("s1"))
{
    return {
        { QStringLiteral("id"), id },
        { QStringLiteral("layout"), QStringLiteral("sequence") },
        { QStringLiteral("sequence"), sequence.toJson().toVariantMap() },
        { QStringLiteral("sequenceMedia"), media },
    };
}

QVariantMap mediaInfo(const QString &kind, const QString &file, qint64 duration)
{
    return { { QStringLiteral("kind"), kind }, { QStringLiteral("name"), file },
             { QStringLiteral("source"), QUrl::fromLocalFile(sample(file)).toString() },
             { QStringLiteral("durationMs"), duration }, { QStringLiteral("missing"), false } };
}

QString trackOf(const Sequence &sequence, const QString &kind)
{
    for (const SequenceTrack &track : sequence.tracks) {
        if (track.kind == kind)
            return track.id;
    }
    return {};
}

SequenceClip clipOf(const QString &kind, const QString &mediaId, qint64 start, qint64 duration, qint64 in = 0)
{
    SequenceClip clip;
    clip.kind = kind;
    clip.mediaId = mediaId;
    clip.start = start;
    clip.duration = duration;
    clip.in = in;
    return clip;
}

MediaEngine *voiceOf(const SequencePlayer &player, const QString &clipId)
{
    return qobject_cast<MediaEngine *>(player.voice(clipId));
}

} // namespace

class SequencePlaybackTest : public QObject
{
    Q_OBJECT

private slots:
    void eachClipPlaysOnTheCommonClockAtItsOwnPoint()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString video = SequenceOps::addClip(sequence, trackOf(sequence, "video"), clipOf("video", "mire", 0, 3500, 500));
        const QString tone = SequenceOps::addClip(sequence, trackOf(sequence, "audio"), clipOf("audio", "la", 1000, 2500));
        SequencePlayer player;
        player.load(resolved(sequence, { { "mire", mediaInfo("video", "lyne-mire-h264-aac.mp4", 4000) },
                                         { "la", mediaInfo("audio", "lyne-la-440.m4a", 5000) } }));
        QVERIFY(player.isLoaded());
        QCOMPARE(player.duration(), qint64(3500));
        QVERIFY(voiceOf(player, video));                   // préparé avant même la lecture
        QTRY_VERIFY_WITH_TIMEOUT(voiceOf(player, video)->isLoaded(), 5000);
        QVERIFY(!voiceOf(player, tone) || !voiceOf(player, tone)->isPlaying());

        player.play();
        QTest::qWait(1600);
        MediaEngine *picture = voiceOf(player, video);
        MediaEngine *sound = voiceOf(player, tone);
        QVERIFY(picture && picture->isPlaying());
        QVERIFY(sound && sound->isPlaying());               // le son a démarré à son instant (1 s)
        const qint64 t = player.position();
        // Chaque lecteur est au point attendu : vidéo à t + 500 ms (point d'entrée), son à t − 1 s.
        QVERIFY2(qAbs(picture->position() - (t + 500)) < 250, qPrintable(QString("vidéo %1, attendu %2").arg(picture->position()).arg(t + 500)));
        QVERIFY2(qAbs(sound->position() - (t - 1000)) < 250, qPrintable(QString("son %1, attendu %2").arg(sound->position()).arg(t - 1000)));
        QVERIFY(!sound->isMuted());
        QVERIFY2(player.stats().value("maxDriftMs").toLongLong() <= SequencePlayer::kResyncMs + 40,
                 qPrintable(QString("écart maximal %1 ms").arg(player.stats().value("maxDriftMs").toLongLong())));

        // Pause : l'horloge et les lecteurs s'arrêtent ensemble.
        player.pause();
        const qint64 paused = player.position();
        QTest::qWait(300);
        QCOMPARE(player.position(), paused);
        QVERIFY(!picture->isPlaying() && !sound->isPlaying());
        // Recherche en pause vers un instant dont le lecteur n'est pas encore prêt : il s'y place dès qu'il l'est,
        // et l'image de cet instant arrive (sinon, l'aperçu resterait noir jusqu'à la lecture).
        {
            SequencePlayer cold;
            cold.load(resolved(sequence, { { "mire", mediaInfo("video", "lyne-mire-h264-aac.mp4", 4000) },
                                           { "la", mediaInfo("audio", "lyne-la-440.m4a", 5000) } }, QStringLiteral("froid")));
            cold.seek(2000);
            QTRY_VERIFY_WITH_TIMEOUT(voiceOf(cold, video) && voiceOf(cold, video)->isLoaded(), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(qAbs(voiceOf(cold, video)->position() - 2500) < 120, 3000);
            QTRY_VERIFY_WITH_TIMEOUT(voiceOf(cold, video)->framesDelivered() > 0, 3000);
            QVERIFY(!voiceOf(cold, video)->isPlaying());
        }
        // Recherche : chaque lecteur va au point correspondant.
        player.seek(2500);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(voiceOf(player, video)->position() - 3000) < 120, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(voiceOf(player, tone)->position() - 1500) < 120, 3000);

        // Fin : la séquence s'arrête sur sa dernière image et le dit ; rien ne la fait recommencer seule.
        QSignalSpy finished(&player, &SequencePlayer::finished);
        player.play();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
        QVERIFY(player.hasEnded() && !player.isPlaying());
        QCOMPARE(player.position(), qint64(3500));
        QCOMPARE(player.layers()->count(), 2);              // la dernière image reste (vidéo, et le son qui finit avec elle)…
        QVERIFY(!voiceOf(player, video)->isPlaying());      // … mais plus rien ne joue
        QVERIFY(!voiceOf(player, tone)->isPlaying());
        QTest::qWait(300);
        QCOMPARE(finished.count(), 1);
    }

    void aLoopingSequenceStartsAgainAndPastClipsReleaseTheirPlayer()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString first = SequenceOps::addClip(sequence, trackOf(sequence, "video"), clipOf("video", "mire", 0, 1000));
        SequenceOps::addClip(sequence, trackOf(sequence, "image"), clipOf("image", "photo", 1500, 1000));
        sequence.loop = true;
        SequencePlayer player;
        player.load(resolved(sequence, { { "mire", mediaInfo("video", "lyne-mire-h264-aac.mp4", 4000) },
                                         { "photo", mediaInfo("image", "lyne-mire.png", 0) } }));
        QVERIFY(player.isLooping());
        QTRY_VERIFY_WITH_TIMEOUT(voiceOf(player, first) && voiceOf(player, first)->isLoaded(), 5000);
        QSignalSpy finished(&player, &SequencePlayer::finished);
        player.play();
        // Après le premier clip, son lecteur est rendu.
        QTRY_VERIFY_WITH_TIMEOUT(player.position() > 1800 && player.position() < 2400, 3000);
        QVERIFY(!voiceOf(player, first));
        // La boucle repart : le premier clip retrouve un lecteur, et la fin n'est jamais annoncée.
        QTRY_VERIFY_WITH_TIMEOUT(player.position() < 600 && player.isPlaying(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(voiceOf(player, first) && voiceOf(player, first)->isPlaying(), 3000);
        QCOMPARE(finished.count(), 0);
        player.stop();
        QCOMPARE(player.position(), qint64(0));
    }

    void aSoundShowsItsWaveformAndAFileWithoutSoundShowsNone()
    {
        const QVector<float> tone = MediaWaveformProvider::levels(sample("lyne-la-440.m4a"), 100);
        QCOMPARE(tone.size(), 100);
        // Un « la » continu : un niveau franc et régulier d'un bout à l'autre.
        const float loudest = *std::max_element(tone.begin(), tone.end());
        const float quietest = *std::min_element(tone.begin() + 2, tone.end() - 2);
        QVERIFY2(loudest > 0.05f && quietest > loudest * 0.6f, qPrintable(QString("niveaux %1 à %2").arg(quietest).arg(loudest)));
        // La vidéo a son son ; une image n'en a pas : pas de forme d'onde inventée.
        QVERIFY(!MediaWaveformProvider::levels(sample("lyne-mire-h264-aac.mp4"), 50).isEmpty());
        QVERIFY(MediaWaveformProvider::levels(sample("lyne-mire.png"), 50, 5000).isEmpty());
        const QImage drawn = MediaWaveformProvider::draw(tone, QSize(200, 40), Qt::white);
        QCOMPARE(drawn.size(), QSize(200, 40));
        QVERIFY(qAlpha(drawn.pixel(100, 20)) > 0);
    }

    void aWaveformReadCanBeCutShortAndRepeatedFromSeveralThreads()
    {
        // Lecture interrompue tout de suite, puis répétée en parallèle : rien ne doit survivre à l'appel
        // (le décodeur de Qt sur macOS plantait quand on le détruisait en pleine lecture).
        QThreadPool pool;
        pool.setMaxThreadCount(4);
        QAtomicInt done = 0;
        for (int i = 0; i < 24; ++i) {
            pool.start([&, i] {
                MediaWaveformProvider::levels(sample(i % 2 ? "lyne-la-440.m4a" : "lyne-mire-h264-aac.mp4"), 64, i % 3 == 0 ? 0 : 1);
                done.fetchAndAddRelaxed(1);
            });
        }
        QVERIFY(pool.waitForDone(60000));
        QCOMPARE(done.loadRelaxed(), 24);
        // Et une lecture entière juste après reste juste.
        QCOMPARE(MediaWaveformProvider::levels(sample("lyne-la-440.m4a"), 100).size(), 100);
    }

    void onAirTheRundownKeepsControlAndEditsWaitForTheOperator()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        MediaAsset video;
        video.name = "Mire";
        video.kind = "video";
        video.path = sample("lyne-mire-h264-aac.mp4");
        video.durationMs = 4000;
        QVERIFY(library.saveMedia(video));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        SequencePlayer player;
        live.setSequencePlayer(&player);
        QVERIFY(document.create("Culte d'essai", QDate(2026, 12, 13)));

        Sequence sequence = Sequence::withDefaultTracks();
        SequenceOps::addClip(sequence, trackOf(sequence, "video"), clipOf("video", video.id, 0, 1200));
        SequenceClip words;
        words.kind = "text";
        words.text = "Bienvenue";
        words.start = 200;
        words.duration = 800;
        const QString text = SequenceOps::addClip(sequence, trackOf(sequence, "text"), words);
        QCOMPARE(document.addItem(SlideBuilder::sequenceItem("Ouverture", sequence)), 0);
        QCOMPARE(document.addItem(SlideBuilder::announcementItem("Accueil", "Bienvenue à tous")), 1);

        // Envoyée au programme : elle part du début et joue.
        QVERIFY(live.goToItem(0));
        QVERIFY(player.isLoaded() && player.isPlaying());
        QVERIFY(player.position() < 200);
        // Retouchée pendant la lecture : rien ne change au programme avant « Appliquer au direct ».
        Sequence edited = sequence;
        QVERIFY(SequenceOps::setClipValue(edited, text, "text", "Bonjour"));
        ServiceItem item = document.service().items.at(0);
        item.slides[0].content.insert("sequence", edited.toJson());
        QTest::qWait(400);
        QVERIFY(document.updateItem(0, item));
        QVERIFY(live.isProgramPending());
        QCOMPARE(player.sequence().clip(text)->text, QString("Bienvenue"));
        const qint64 before = player.position();
        QVERIFY(live.applyProgramEdits());
        QCOMPARE(player.sequence().clip(text)->text, QString("Bonjour"));
        QVERIFY(player.isPlaying());
        QVERIFY(player.position() >= before);                // l'instant est gardé

        // Règle de fin par défaut : la dernière image reste, le conducteur n'avance pas.
        QTRY_VERIFY_WITH_TIMEOUT(player.hasEnded(), 3000);
        QTest::qWait(200);
        QCOMPARE(live.liveItem(), 0);
        // Règle « next », choisie par l'opérateur : à la fin, l'élément suivant passe au programme.
        edited.endAction = "next";
        item = document.service().items.at(0);
        item.slides[0].content.insert("sequence", edited.toJson());
        QVERIFY(document.updateItem(0, item));
        QVERIFY(live.goToItem(0));                            // nouvel envoi : la séquence repart du début
        QVERIFY(player.position() < 200 && player.isPlaying());
        QTRY_COMPARE_WITH_TIMEOUT(live.liveItem(), 1, 3000);
        QVERIFY(!player.isLoaded());                          // une annonce au programme : plus de séquence
    }
};

QTEST_MAIN(SequencePlaybackTest)
#include "tst_sequence_playback.moc"
