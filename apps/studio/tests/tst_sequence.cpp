// Séquence de montage : pistes, clips, opérations de montage et ce qui se voit et s'entend à chaque instant.

#include "content/Sequence.h"

#include <QtTest>

using namespace lyne;

namespace {

SequenceClip mediaClip(const QString &kind, const QString &mediaId, qint64 start, qint64 duration, qint64 in = 0)
{
    SequenceClip clip;
    clip.kind = kind;
    clip.mediaId = mediaId;
    clip.start = start;
    clip.duration = duration;
    clip.in = in;
    return clip;
}

SequenceClip textClip(const QString &text, qint64 start, qint64 duration, const QString &kind = QStringLiteral("text"))
{
    SequenceClip clip;
    clip.kind = kind;
    clip.text = text;
    clip.start = start;
    clip.duration = duration;
    return clip;
}

QString trackOf(const Sequence &sequence, const QString &kind)
{
    for (const SequenceTrack &track : sequence.tracks) {
        if (track.kind == kind)
            return track.id;
    }
    return {};
}

SequenceMediaInfo lookup(const QString &id)
{
    if (id == QLatin1String("clip"))
        return { QStringLiteral("video"), QStringLiteral("Clip"), QStringLiteral("file:///clip.mp4"), 4000, false };
    if (id == QLatin1String("photo"))
        return { QStringLiteral("image"), QStringLiteral("Photo"), QStringLiteral("file:///photo.png"), 0, false };
    if (id == QLatin1String("music"))
        return { QStringLiteral("audio"), QStringLiteral("Musique"), QStringLiteral("file:///music.m4a"), 10000, false };
    return { QStringLiteral("video"), QStringLiteral("Absent"), QString(), 0, true };
}

QVariantMap layerOf(const QVariantList &layers, const QString &clipId)
{
    for (const QVariant &layer : layers) {
        if (layer.toMap().value("clipId").toString() == clipId)
            return layer.toMap();
    }
    return {};
}

} // namespace

class SequenceTest : public QObject
{
    Q_OBJECT

private slots:
    void tracksAreStackedAndTheSequenceSurvivesItsJson()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        QStringList kinds;
        for (const SequenceTrack &track : sequence.tracks)
            kinds << track.kind;
        QCOMPARE(kinds, QStringList({ "video", "image", "text", "title", "audio" }));   // du bas vers le haut, le son à part
        // Une nouvelle piste d'image passe par-dessus les autres images, sous la liste du son.
        const QString second = SequenceOps::addTrack(sequence, "video");
        QCOMPARE(sequence.tracks.at(4).id, second);
        QCOMPARE(sequence.tracks.at(4).name, QString("Vidéo 2"));
        QCOMPARE(sequence.tracks.constLast().kind, QString("audio"));
        QVERIFY(SequenceOps::moveTrack(sequence, second, -1));
        QCOMPARE(sequence.tracks.at(3).id, second);
        QString error;
        QVERIFY(!SequenceOps::moveTrack(sequence, sequence.tracks.at(0).id, -1, &error));
        QVERIFY(error.contains("tout en bas"));

        const QString text = SequenceOps::addClip(sequence, trackOf(sequence, "text"), textClip("Bienvenue", 1000, 3000));
        QVERIFY(SequenceOps::setKeyframe(sequence, text, "opacity", 0, 0.0));
        QVERIFY(SequenceOps::setKeyframe(sequence, text, "opacity", 1000, 1.0));
        SequenceOps::addMarker(sequence, 2500, "Refrain");
        sequence.endAction = "next";
        // Recadrage : la partie gardée grossit dans le cadre, bornée.
        const QString photo = SequenceOps::addClip(sequence, trackOf(sequence, "image"), mediaClip("image", "photo", 0, 2000));
        QVERIFY(SequenceOps::setClipValue(sequence, photo, "zoom", 2.0));
        QVERIFY(SequenceOps::setClipValue(sequence, photo, "focusX", 0.2));
        QVERIFY(SequenceOps::setClipValue(sequence, photo, "zoom", 9.0));
        QCOMPARE(sequence.clip(photo)->zoom, 4.0);
        const QVariantMap cropped = layerOf(SequenceOps::layersAt(sequence, 500, lookup), photo);
        QCOMPARE(cropped.value("zoom").toDouble(), 4.0);
        QCOMPARE(cropped.value("focusX").toDouble(), 0.2);
        QCOMPARE(Sequence::fromJson(sequence.toJson()), sequence);
        QCOMPARE(sequence.duration(), qint64(4000));
    }

    void clipsNeverOverlapAndGoOnlyWhereTheyBelong()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString video = trackOf(sequence, "video");
        const QString text = trackOf(sequence, "text");
        QString error;
        const QString first = SequenceOps::addClip(sequence, video, mediaClip("video", "clip", 0, 3000));
        // Posé sur un clip existant : placé juste après lui.
        const QString second = SequenceOps::addClip(sequence, video, mediaClip("image", "photo", 1000, 2000));
        QCOMPARE(sequence.clip(second)->start, qint64(3000));
        // Un texte ne va pas sur une piste vidéo.
        QVERIFY(SequenceOps::addClip(sequence, video, textClip("Non", 0, 1000), &error).isEmpty());
        QVERIFY(error.contains("n'accepte pas"));
        // Déplacer sur une place prise est refusé, avec le nom de ce qui l'occupe.
        QVERIFY(!SequenceOps::moveClip(sequence, second, 2000, {}, &error));
        QVERIFY(error.contains("place est prise"));
        QCOMPARE(sequence.clip(second)->start, qint64(3000));
        QVERIFY(SequenceOps::moveClip(sequence, second, 5000, {}));
        // Vers une autre piste du même genre.
        const QString video2 = SequenceOps::addTrack(sequence, "video");
        QVERIFY(SequenceOps::moveClip(sequence, first, 500, video2));
        const SequenceTrack *owner = nullptr;
        QCOMPARE(sequence.clip(first, &owner)->start, qint64(500));
        QCOMPARE(owner->id, video2);
        QVERIFY(!SequenceOps::moveClip(sequence, first, 0, text, &error));

        // Une piste verrouillée refuse toute retouche, et le dit.
        QVERIFY(SequenceOps::setTrackFlag(sequence, video2, "locked", true));
        QVERIFY(!SequenceOps::moveClip(sequence, first, 0, {}, &error));
        QVERIFY(error.contains("verrouillée"));
        QVERIFY(!SequenceOps::removeClip(sequence, first, &error));
        QVERIFY(!SequenceOps::splitClip(sequence, first, 1000, &error).size());
        QVERIFY(!SequenceOps::setClipValue(sequence, first, "opacity", 0.5, &error));
        QVERIFY(SequenceOps::setTrackFlag(sequence, video2, "locked", false));
        QVERIFY(SequenceOps::removeClip(sequence, first));
    }

    void snappingFindsTheNearestEdgeMarkerOrPlayhead()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        SequenceOps::addClip(sequence, trackOf(sequence, "video"), mediaClip("video", "clip", 1000, 2000));
        SequenceOps::addMarker(sequence, 5000, {});
        QCOMPARE(SequenceOps::snap(sequence, 2950, 100, -1), qint64(3000));    // fin d'un clip
        QCOMPARE(SequenceOps::snap(sequence, 5080, 100, -1), qint64(5000));    // repère
        QCOMPARE(SequenceOps::snap(sequence, 4020, 100, 4000), qint64(4000));  // curseur
        QCOMPARE(SequenceOps::snap(sequence, 4300, 100, 4000), qint64(4300));  // trop loin : inchangé
        QCOMPARE(SequenceOps::snap(sequence, 60, 100, -1), qint64(0));
    }

    void trimmingMovesTheInPointAndRespectsTheMedia()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString video = trackOf(sequence, "video");
        const QString clip = SequenceOps::addClip(sequence, video, mediaClip("video", "clip", 1000, 2000, 500));
        QVERIFY(SequenceOps::setKeyframe(sequence, clip, "opacity", 1000, 0.5));
        // Par le début : le point d'entrée suit, les images clés restent au même instant de la séquence.
        QVERIFY(SequenceOps::trimClip(sequence, clip, "start", 1400, 4000));
        QCOMPARE(sequence.clip(clip)->start, qint64(1400));
        QCOMPARE(sequence.clip(clip)->duration, qint64(1600));
        QCOMPARE(sequence.clip(clip)->in, qint64(900));
        QCOMPARE(sequence.clip(clip)->keyframes.value("opacity").constFirst().t, qint64(600));
        // Pas avant le début du fichier.
        QVERIFY(SequenceOps::trimClip(sequence, clip, "start", 0, 4000));
        QCOMPARE(sequence.clip(clip)->start, qint64(500));
        QCOMPARE(sequence.clip(clip)->in, qint64(0));
        // Par la fin : pas au-delà de la fin du média (4 s)…
        QVERIFY(SequenceOps::trimClip(sequence, clip, "end", 9000, 4000));
        QCOMPARE(sequence.clip(clip)->end(), qint64(4500));
        // … sauf s'il boucle ; et jamais sur le clip suivant.
        SequenceOps::addClip(sequence, video, mediaClip("image", "photo", 7000, 1000));
        QVERIFY(SequenceOps::setClipValue(sequence, clip, "loop", true));
        QVERIFY(SequenceOps::trimClip(sequence, clip, "end", 9000, 4000));
        QCOMPARE(sequence.clip(clip)->end(), qint64(7000));
    }

    void splittingKeepsTheMediaTimeAndTheAnimation()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString clip = SequenceOps::addClip(sequence, trackOf(sequence, "video"), mediaClip("video", "clip", 0, 4000, 200));
        QVERIFY(SequenceOps::setClipValue(sequence, clip, "fadeIn", 500));
        QVERIFY(SequenceOps::setClipValue(sequence, clip, "fadeOut", 500));
        QVERIFY(SequenceOps::setKeyframe(sequence, clip, "x", 0, 0.0));
        QVERIFY(SequenceOps::setKeyframe(sequence, clip, "x", 4000, 0.4));
        const QVariantList before = SequenceOps::layersAt(sequence, 2500, lookup);
        const QString second = SequenceOps::splitClip(sequence, clip, 1500);
        QVERIFY(!second.isEmpty());
        QCOMPARE(sequence.clip(clip)->duration, qint64(1500));
        QCOMPARE(sequence.clip(second)->start, qint64(1500));
        QCOMPARE(sequence.clip(second)->in, qint64(1700));
        QCOMPARE(sequence.clip(clip)->fadeOut, qint64(0));
        QCOMPARE(sequence.clip(second)->fadeIn, qint64(0));
        // Coupé, le montage montre exactement la même chose qu'avant à chaque instant.
        const QVariantMap a = before.constFirst().toMap();
        const QVariantMap b = SequenceOps::layersAt(sequence, 2500, lookup).constFirst().toMap();
        QCOMPARE(b.value("mediaTime").toLongLong(), a.value("mediaTime").toLongLong());
        QVERIFY(qAbs(b.value("x").toDouble() - a.value("x").toDouble()) < 1e-9);
        const double cutX = SequenceOps::layersAt(sequence, 1500, lookup).constFirst().toMap().value("x").toDouble();
        QVERIFY(qAbs(cutX - 0.15) < 1e-9);
        QString error;
        QVERIFY(SequenceOps::splitClip(sequence, clip, 20, &error).isEmpty());          // trop près du bord
        // Dupliquer : la copie se place juste après.
        const QString copy = SequenceOps::duplicateClip(sequence, second);
        QCOMPARE(sequence.clip(copy)->start, qint64(4000));
    }

    void eachInstantShowsTheRightLayersInTheRightOrder()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString video = SequenceOps::addClip(sequence, trackOf(sequence, "video"), mediaClip("video", "clip", 0, 6000, 500));
        const QString title = SequenceOps::addClip(sequence, trackOf(sequence, "title"), textClip("Awa Koné", 1000, 2000, "title"));
        const QString text = SequenceOps::addClip(sequence, trackOf(sequence, "text"), textClip("Bienvenue", 2000, 2000));
        const QString music = SequenceOps::addClip(sequence, trackOf(sequence, "audio"), mediaClip("audio", "music", 0, 6000));
        QVERIFY(SequenceOps::setClipValue(sequence, video, "loop", true));
        QVERIFY(SequenceOps::setClipValue(sequence, text, "fadeIn", 1000));
        QVERIFY(SequenceOps::setKeyframe(sequence, music, "volume", 0, 0.0));
        QVERIFY(SequenceOps::setKeyframe(sequence, music, "volume", 2000, 1.0));
        QVERIFY(SequenceOps::setClipValue(sequence, title, "scale", 0.5));

        QVariantList layers = SequenceOps::layersAt(sequence, 2500, lookup);
        QStringList order;
        for (const QVariant &layer : layers)
            order << layer.toMap().value("kind").toString();
        QCOMPARE(order, QStringList({ "video", "text", "title", "audio" }));            // de bas en haut
        QCOMPARE(layerOf(layers, video).value("mediaTime").toLongLong(), qint64(3000));
        QVERIFY(qAbs(layerOf(layers, text).value("opacity").toDouble() - 0.5) < 1e-9);   // à mi-fondu
        QVERIFY(qAbs(layerOf(layers, music).value("volume").toDouble() - 1.0) < 1e-9);
        QVERIFY(!layerOf(layers, music).value("visible").toBool());                       // le son ne se voit pas
        QVERIFY(layerOf(layers, music).value("audible").toBool());
        // Le titre réduit de moitié reste centré sur son cadre.
        const QVariantMap titleLayer = layerOf(layers, title);
        QVERIFY(qAbs(titleLayer.value("w").toDouble() - 0.275) < 1e-9);
        QVERIFY(qAbs(titleLayer.value("x").toDouble() - (0.05 + 0.1375)) < 1e-9);
        // La vidéo boucle sur la durée du fichier (4 s).
        QCOMPARE(layerOf(SequenceOps::layersAt(sequence, 5000, lookup), video).value("mediaTime").toLongLong(), qint64(1500));
        QVERIFY(qAbs(layerOf(SequenceOps::layersAt(sequence, 500, lookup), music).value("volume").toDouble() - 0.25) < 1e-9);

        // Piste masquée, muette, en solo.
        QVERIFY(SequenceOps::setTrackFlag(sequence, trackOf(sequence, "text"), "visible", false));
        QVERIFY(!layerOf(SequenceOps::layersAt(sequence, 2500, lookup), text).value("visible").toBool());
        QVERIFY(SequenceOps::setTrackFlag(sequence, trackOf(sequence, "audio"), "muted", true));
        layers = SequenceOps::layersAt(sequence, 2500, lookup);
        QCOMPARE(layerOf(layers, music).value("volume").toDouble(), 0.0);
        QVERIFY(SequenceOps::setTrackFlag(sequence, trackOf(sequence, "title"), "solo", true));
        layers = SequenceOps::layersAt(sequence, 2500, lookup);
        QVERIFY(layerOf(layers, title).value("visible").toBool());
        QVERIFY(!layerOf(layers, video).value("visible").toBool());
        QVERIFY(!layerOf(layers, video).value("audible").toBool());
        // Hors de tout clip : rien.
        QVERIFY(SequenceOps::layersAt(sequence, 9000, lookup).isEmpty());
    }

    void aMissingMediaIsFlaggedAndStaysSilent()
    {
        Sequence sequence = Sequence::withDefaultTracks();
        const QString gone = SequenceOps::addClip(sequence, trackOf(sequence, "video"), mediaClip("video", "perdu", 0, 2000));
        const QVariantMap layer = SequenceOps::layersAt(sequence, 100, lookup).constFirst().toMap();
        QCOMPARE(layer.value("clipId").toString(), gone);
        QVERIFY(layer.value("missing").toBool());
        QVERIFY(!layer.value("audible").toBool());
    }
};

QTEST_GUILESS_MAIN(SequenceTest)
#include "tst_sequence.moc"
