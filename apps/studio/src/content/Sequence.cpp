#include "content/Sequence.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace lyne {

namespace {

constexpr qint64 kMinimumClip = 100;   // un clip dure au moins un dixième de seconde

QString tr(const char *text)
{
    return QCoreApplication::translate("Sequence", text);
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

QString failId(QString *error, const QString &message)
{
    fail(error, message);
    return {};
}

QString lockedMessage(const SequenceTrack &track)
{
    return tr("Piste « %1 » verrouillée : déverrouillez-la pour la modifier.").arg(track.name);
}

void sortClips(SequenceTrack &track)
{
    std::sort(track.clips.begin(), track.clips.end(), [](const SequenceClip &a, const SequenceClip &b) { return a.start < b.start; });
}

// Le clip de la piste qui recouvre [start, end[, hors `ignore` ; nullptr si la place est libre.
const SequenceClip *overlapping(const SequenceTrack &track, qint64 start, qint64 end, const QString &ignore = {})
{
    for (const SequenceClip &clip : track.clips) {
        if (clip.id != ignore && clip.start < end && start < clip.end())
            return &clip;
    }
    return nullptr;
}

// Le premier début libre à partir de `start` pour un clip de cette durée.
qint64 firstFreeStart(const SequenceTrack &track, qint64 start, qint64 duration, const QString &ignore = {})
{
    qint64 candidate = qMax<qint64>(0, start);
    for (int guard = 0; guard < 10000; ++guard) {
        const SequenceClip *other = overlapping(track, candidate, candidate + duration, ignore);
        if (!other)
            return candidate;
        candidate = other->end();
    }
    return candidate;
}

QString clipLabel(const SequenceClip &clip)
{
    if (clip.isTextual())
        return clip.text.section(QLatin1Char('\n'), 0, 0).left(30);
    return SequenceOps::trackKindLabel(clip.kind);
}

QJsonObject defaultStyle(const QString &kind)
{
    if (kind == QLatin1String("title"))
        return { { QStringLiteral("size"), 52 }, { QStringLiteral("weight"), 700 }, { QStringLiteral("color"), QStringLiteral("#ffffff") },
                 { QStringLiteral("align"), QStringLiteral("left") }, { QStringLiteral("bandColor"), QStringLiteral("#cc0b132b") } };
    return { { QStringLiteral("size"), 64 }, { QStringLiteral("weight"), 600 }, { QStringLiteral("color"), QStringLiteral("#ffffff") },
             { QStringLiteral("align"), QStringLiteral("center") } };
}

void defaultFrame(SequenceClip &clip)
{
    if (clip.kind == QLatin1String("text")) {
        clip.x = 0.08, clip.y = 0.12, clip.w = 0.84, clip.h = 0.70;
    } else if (clip.kind == QLatin1String("title")) {
        clip.x = 0.05, clip.y = 0.74, clip.w = 0.55, clip.h = 0.14;
    } else {
        clip.x = 0, clip.y = 0, clip.w = 1, clip.h = 1;
    }
}

QJsonObject clipToJson(const SequenceClip &clip)
{
    QJsonObject keyframes;
    for (auto it = clip.keyframes.constBegin(); it != clip.keyframes.constEnd(); ++it) {
        QJsonArray points;
        for (const SequenceKeyframe &point : it.value())
            points.append(QJsonArray { point.t, point.value });
        if (!points.isEmpty())
            keyframes.insert(it.key(), points);
    }
    QJsonObject object {
        { QStringLiteral("id"), clip.id }, { QStringLiteral("kind"), clip.kind },
        { QStringLiteral("start"), clip.start }, { QStringLiteral("duration"), clip.duration }, { QStringLiteral("in"), clip.in },
        { QStringLiteral("x"), clip.x }, { QStringLiteral("y"), clip.y }, { QStringLiteral("w"), clip.w }, { QStringLiteral("h"), clip.h },
        { QStringLiteral("fit"), clip.fit }, { QStringLiteral("zoom"), clip.zoom }, { QStringLiteral("focusX"), clip.focusX },
        { QStringLiteral("focusY"), clip.focusY }, { QStringLiteral("opacity"), clip.opacity }, { QStringLiteral("scale"), clip.scale },
        { QStringLiteral("volume"), clip.volume }, { QStringLiteral("fadeIn"), clip.fadeIn }, { QStringLiteral("fadeOut"), clip.fadeOut },
        { QStringLiteral("loop"), clip.loop },
    };
    if (!clip.mediaId.isEmpty())
        object.insert(QStringLiteral("mediaId"), clip.mediaId);
    if (clip.isTextual()) {
        object.insert(QStringLiteral("text"), clip.text);
        object.insert(QStringLiteral("style"), clip.style);
    }
    if (!keyframes.isEmpty())
        object.insert(QStringLiteral("keyframes"), keyframes);
    return object;
}

SequenceClip clipFromJson(const QJsonObject &object)
{
    SequenceClip clip;
    clip.id = object.value(QStringLiteral("id")).toString();
    if (clip.id.isEmpty())
        clip.id = newId();
    clip.kind = object.value(QStringLiteral("kind")).toString(QStringLiteral("text"));
    clip.start = qMax<qint64>(0, object.value(QStringLiteral("start")).toInteger());
    clip.duration = qMax<qint64>(kMinimumClip, object.value(QStringLiteral("duration")).toInteger(5000));
    clip.in = qMax<qint64>(0, object.value(QStringLiteral("in")).toInteger());
    clip.mediaId = object.value(QStringLiteral("mediaId")).toString();
    clip.text = object.value(QStringLiteral("text")).toString();
    if (clip.isTextual()) {
        clip.style = defaultStyle(clip.kind);
        const QJsonObject style = object.value(QStringLiteral("style")).toObject();
        for (auto it = style.constBegin(); it != style.constEnd(); ++it)
            clip.style.insert(it.key(), it.value());
    }
    defaultFrame(clip);
    clip.x = object.value(QStringLiteral("x")).toDouble(clip.x);
    clip.y = object.value(QStringLiteral("y")).toDouble(clip.y);
    clip.w = qBound(0.01, object.value(QStringLiteral("w")).toDouble(clip.w), 4.0);
    clip.h = qBound(0.01, object.value(QStringLiteral("h")).toDouble(clip.h), 4.0);
    const QString fit = object.value(QStringLiteral("fit")).toString(QStringLiteral("contain"));
    clip.fit = (fit == QLatin1String("cover") || fit == QLatin1String("stretch")) ? fit : QStringLiteral("contain");
    clip.zoom = qBound(1.0, object.value(QStringLiteral("zoom")).toDouble(1.0), 4.0);
    clip.focusX = qBound(0.0, object.value(QStringLiteral("focusX")).toDouble(0.5), 1.0);
    clip.focusY = qBound(0.0, object.value(QStringLiteral("focusY")).toDouble(0.5), 1.0);
    clip.opacity = qBound(0.0, object.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    clip.scale = qBound(0.05, object.value(QStringLiteral("scale")).toDouble(1.0), 10.0);
    clip.volume = qBound(0.0, object.value(QStringLiteral("volume")).toDouble(1.0), 1.0);
    clip.fadeIn = qBound<qint64>(0, object.value(QStringLiteral("fadeIn")).toInteger(), clip.duration);
    clip.fadeOut = qBound<qint64>(0, object.value(QStringLiteral("fadeOut")).toInteger(), clip.duration);
    clip.loop = object.value(QStringLiteral("loop")).toBool(false);
    const QJsonObject keyframes = object.value(QStringLiteral("keyframes")).toObject();
    for (const QString &property : SequenceOps::keyframeProperties()) {
        QList<SequenceKeyframe> points;
        for (const QJsonValue &value : keyframes.value(property).toArray()) {
            const QJsonArray pair = value.toArray();
            if (pair.size() == 2)
                points.append({ qBound<qint64>(0, pair.at(0).toInteger(), clip.duration), pair.at(1).toDouble() });
        }
        std::sort(points.begin(), points.end(), [](const SequenceKeyframe &a, const SequenceKeyframe &b) { return a.t < b.t; });
        if (!points.isEmpty())
            clip.keyframes.insert(property, points);
    }
    return clip;
}

double interpolate(const QList<SequenceKeyframe> &points, qint64 local)
{
    if (local <= points.constFirst().t)
        return points.constFirst().value;
    if (local >= points.constLast().t)
        return points.constLast().value;
    for (qsizetype i = 1; i < points.size(); ++i) {
        const SequenceKeyframe &a = points.at(i - 1);
        const SequenceKeyframe &b = points.at(i);
        if (local <= b.t) {
            const double span = double(b.t - a.t);
            return span <= 0 ? b.value : a.value + (b.value - a.value) * double(local - a.t) / span;
        }
    }
    return points.constLast().value;
}

double fadeFactor(const SequenceClip &clip, qint64 local)
{
    double factor = 1.0;
    if (clip.fadeIn > 0)
        factor = qMin(factor, double(local) / double(clip.fadeIn));
    if (clip.fadeOut > 0)
        factor = qMin(factor, double(clip.duration - local) / double(clip.fadeOut));
    return qBound(0.0, factor, 1.0);
}

}  // namespace

// --- Séquence ----------------------------------------------------------------------------------------------------

qint64 Sequence::duration() const
{
    qint64 end = 0;
    for (const SequenceTrack &track : tracks) {
        for (const SequenceClip &clip : track.clips)
            end = qMax(end, clip.end());
    }
    return end;
}

const SequenceTrack *Sequence::track(const QString &id) const
{
    for (const SequenceTrack &candidate : tracks) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

SequenceTrack *Sequence::track(const QString &id)
{
    return const_cast<SequenceTrack *>(std::as_const(*this).track(id));
}

const SequenceClip *Sequence::clip(const QString &id, const SequenceTrack **owner) const
{
    for (const SequenceTrack &candidate : tracks) {
        for (const SequenceClip &clip : candidate.clips) {
            if (clip.id == id) {
                if (owner)
                    *owner = &candidate;
                return &clip;
            }
        }
    }
    return nullptr;
}

SequenceClip *Sequence::clip(const QString &id, SequenceTrack **owner)
{
    const SequenceTrack *found = nullptr;
    const SequenceClip *clip = std::as_const(*this).clip(id, &found);
    if (owner)
        *owner = const_cast<SequenceTrack *>(found);
    return const_cast<SequenceClip *>(clip);
}

bool Sequence::anySolo() const
{
    return std::any_of(tracks.cbegin(), tracks.cend(), [](const SequenceTrack &track) { return track.solo; });
}

QJsonObject Sequence::toJson() const
{
    QJsonArray trackArray;
    for (const SequenceTrack &track : tracks) {
        QJsonArray clips;
        for (const SequenceClip &clip : track.clips)
            clips.append(clipToJson(clip));
        trackArray.append(QJsonObject {
            { QStringLiteral("id"), track.id }, { QStringLiteral("kind"), track.kind }, { QStringLiteral("name"), track.name },
            { QStringLiteral("visible"), track.visible }, { QStringLiteral("muted"), track.muted },
            { QStringLiteral("solo"), track.solo }, { QStringLiteral("locked"), track.locked }, { QStringLiteral("clips"), clips },
        });
    }
    QJsonArray markerArray;
    for (const SequenceMarker &marker : markers)
        markerArray.append(QJsonObject { { QStringLiteral("id"), marker.id }, { QStringLiteral("t"), marker.t }, { QStringLiteral("label"), marker.label } });
    return {
        { QStringLiteral("tracks"), trackArray },
        { QStringLiteral("markers"), markerArray },
        { QStringLiteral("loop"), loop },
        { QStringLiteral("endAction"), endAction },
    };
}

Sequence Sequence::fromJson(const QJsonObject &object)
{
    Sequence sequence;
    for (const QJsonValue &value : object.value(QStringLiteral("tracks")).toArray()) {
        const QJsonObject trackObject = value.toObject();
        SequenceTrack track;
        track.id = trackObject.value(QStringLiteral("id")).toString();
        if (track.id.isEmpty())
            track.id = newId();
        track.kind = trackObject.value(QStringLiteral("kind")).toString(QStringLiteral("video"));
        if (!SequenceOps::trackKinds().contains(track.kind))
            track.kind = QStringLiteral("video");
        track.name = trackObject.value(QStringLiteral("name")).toString(SequenceOps::trackKindLabel(track.kind));
        track.visible = trackObject.value(QStringLiteral("visible")).toBool(true);
        track.muted = trackObject.value(QStringLiteral("muted")).toBool(false);
        track.solo = trackObject.value(QStringLiteral("solo")).toBool(false);
        track.locked = trackObject.value(QStringLiteral("locked")).toBool(false);
        for (const QJsonValue &clipValue : trackObject.value(QStringLiteral("clips")).toArray()) {
            SequenceClip clip = clipFromJson(clipValue.toObject());
            // Un clip qui chevaucherait ou n'irait pas sur cette piste est écarté : la séquence reste lisible.
            if (SequenceOps::accepts(track.kind, clip.kind) && !overlapping(track, clip.start, clip.end()))
                track.clips.append(clip);
        }
        sortClips(track);
        sequence.tracks.append(track);
    }
    for (const QJsonValue &value : object.value(QStringLiteral("markers")).toArray()) {
        const QJsonObject marker = value.toObject();
        sequence.markers.append({ marker.value(QStringLiteral("id")).toString(newId()), qMax<qint64>(0, marker.value(QStringLiteral("t")).toInteger()),
                                  marker.value(QStringLiteral("label")).toString() });
    }
    std::sort(sequence.markers.begin(), sequence.markers.end(), [](const SequenceMarker &a, const SequenceMarker &b) { return a.t < b.t; });
    sequence.loop = object.value(QStringLiteral("loop")).toBool(false);
    const QString end = object.value(QStringLiteral("endAction")).toString(QStringLiteral("hold"));
    sequence.endAction = (end == QLatin1String("black") || end == QLatin1String("next")) ? end : QStringLiteral("hold");
    return sequence;
}

Sequence Sequence::withDefaultTracks()
{
    Sequence sequence;
    for (const char *kind : { "video", "image", "text", "title", "audio" })
        SequenceOps::addTrack(sequence, QString::fromLatin1(kind));
    return sequence;
}

// --- Opérations ----------------------------------------------------------------------------------------------------

namespace SequenceOps {

QStringList trackKinds()
{
    return { QStringLiteral("video"), QStringLiteral("image"), QStringLiteral("text"), QStringLiteral("title"), QStringLiteral("audio") };
}

QString trackKindLabel(const QString &kind)
{
    if (kind == QLatin1String("video"))
        return tr("Vidéo");
    if (kind == QLatin1String("image"))
        return tr("Images");
    if (kind == QLatin1String("text"))
        return tr("Textes");
    if (kind == QLatin1String("title"))
        return tr("Titres");
    if (kind == QLatin1String("audio"))
        return tr("Son");
    return kind;
}

bool accepts(const QString &trackKind, const QString &clipKind)
{
    if (trackKind == QLatin1String("video"))
        return clipKind == QLatin1String("video") || clipKind == QLatin1String("image");
    return trackKind == clipKind;
}

QStringList keyframeProperties()
{
    return { QStringLiteral("opacity"), QStringLiteral("scale"), QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("volume") };
}

qint64 snap(const Sequence &sequence, qint64 t, qint64 threshold, qint64 playhead, const QString &ignoreClip)
{
    QList<qint64> candidates { 0 };
    if (playhead >= 0)
        candidates << playhead;
    for (const SequenceMarker &marker : sequence.markers)
        candidates << marker.t;
    for (const SequenceTrack &track : sequence.tracks) {
        for (const SequenceClip &clip : track.clips) {
            if (clip.id != ignoreClip)
                candidates << clip.start << clip.end();
        }
    }
    qint64 best = t;
    qint64 bestGap = threshold + 1;
    for (const qint64 candidate : std::as_const(candidates)) {
        const qint64 gap = qAbs(candidate - t);
        if (gap <= threshold && gap < bestGap) {
            best = candidate;
            bestGap = gap;
        }
    }
    return best;
}

QString addTrack(Sequence &sequence, const QString &kind, QString *error)
{
    if (!trackKinds().contains(kind))
        return failId(error, tr("Genre de piste inconnu : %1.").arg(kind));
    SequenceTrack track;
    track.id = newId();
    track.kind = kind;
    int same = 0;
    for (const SequenceTrack &other : sequence.tracks)
        same += other.kind == kind ? 1 : 0;
    track.name = same == 0 ? trackKindLabel(kind) : QStringLiteral("%1 %2").arg(trackKindLabel(kind)).arg(same + 1);
    // Une piste d'image ou de texte se pose par-dessus les autres ; le son reste en bas de la liste.
    qsizetype at = sequence.tracks.size();
    if (kind != QLatin1String("audio")) {
        while (at > 0 && sequence.tracks.at(at - 1).kind == QLatin1String("audio"))
            --at;
    }
    sequence.tracks.insert(at, track);
    return track.id;
}

bool removeTrack(Sequence &sequence, const QString &trackId, QString *error)
{
    for (qsizetype i = 0; i < sequence.tracks.size(); ++i) {
        if (sequence.tracks.at(i).id != trackId)
            continue;
        if (sequence.tracks.at(i).locked)
            return fail(error, lockedMessage(sequence.tracks.at(i)));
        sequence.tracks.removeAt(i);
        return true;
    }
    return fail(error, tr("Piste introuvable."));
}

bool moveTrack(Sequence &sequence, const QString &trackId, int delta, QString *error)
{
    for (qsizetype i = 0; i < sequence.tracks.size(); ++i) {
        if (sequence.tracks.at(i).id != trackId)
            continue;
        const qsizetype target = i + delta;
        if (target < 0 || target >= sequence.tracks.size())
            return fail(error, delta > 0 ? tr("La piste est déjà tout en haut.") : tr("La piste est déjà tout en bas."));
        sequence.tracks.swapItemsAt(i, target);
        return true;
    }
    return fail(error, tr("Piste introuvable."));
}

bool setTrackFlag(Sequence &sequence, const QString &trackId, const QString &flag, bool on, QString *error)
{
    SequenceTrack *track = sequence.track(trackId);
    if (!track)
        return fail(error, tr("Piste introuvable."));
    if (flag == QLatin1String("visible"))
        track->visible = on;
    else if (flag == QLatin1String("muted"))
        track->muted = on;
    else if (flag == QLatin1String("solo"))
        track->solo = on;
    else if (flag == QLatin1String("locked"))
        track->locked = on;
    else
        return fail(error, tr("Réglage de piste inconnu : %1.").arg(flag));
    return true;
}

bool renameTrack(Sequence &sequence, const QString &trackId, const QString &name, QString *error)
{
    SequenceTrack *track = sequence.track(trackId);
    if (!track)
        return fail(error, tr("Piste introuvable."));
    if (name.trimmed().isEmpty())
        return fail(error, tr("Le nom d'une piste ne peut pas être vide."));
    track->name = name.trimmed();
    return true;
}

QString addClip(Sequence &sequence, const QString &trackId, SequenceClip clip, QString *error)
{
    SequenceTrack *track = sequence.track(trackId);
    if (!track)
        return failId(error, tr("Piste introuvable."));
    if (track->locked)
        return failId(error, lockedMessage(*track));
    if (!accepts(track->kind, clip.kind))
        return failId(error, tr("La piste « %1 » n'accepte pas ce genre de clip (%2).").arg(track->name, trackKindLabel(clip.kind)));
    clip.id = newId();
    clip.duration = qMax(kMinimumClip, clip.duration);
    if (clip.style.isEmpty() && clip.isTextual())
        clip.style = defaultStyle(clip.kind);
    // Un texte ou un titre sans cadre prend celui de son genre (le titre en bas à gauche, par exemple).
    if (clip.isTextual() && clip.x == 0 && clip.y == 0 && clip.w == 1 && clip.h == 1)
        defaultFrame(clip);
    clip.start = firstFreeStart(*track, clip.start, clip.duration);
    track->clips.append(clip);
    sortClips(*track);
    return clip.id;
}

bool moveClip(Sequence &sequence, const QString &clipId, qint64 start, const QString &trackId, QString *error)
{
    SequenceTrack *from = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &from);
    if (!clip)
        return fail(error, tr("Clip introuvable."));
    SequenceTrack *to = trackId.isEmpty() ? from : sequence.track(trackId);
    if (!to)
        return fail(error, tr("Piste introuvable."));
    if (from->locked)
        return fail(error, lockedMessage(*from));
    if (to->locked)
        return fail(error, lockedMessage(*to));
    if (!accepts(to->kind, clip->kind))
        return fail(error, tr("La piste « %1 » n'accepte pas ce genre de clip (%2).").arg(to->name, trackKindLabel(clip->kind)));
    start = qMax<qint64>(0, start);
    if (const SequenceClip *other = overlapping(*to, start, start + clip->duration, clip->id))
        return fail(error, tr("La place est prise par « %1 » sur la piste « %2 ».").arg(clipLabel(*other), to->name));
    SequenceClip moved = *clip;
    moved.start = start;
    from->clips.removeIf([&](const SequenceClip &c) { return c.id == clipId; });
    to->clips.append(moved);
    sortClips(*to);
    return true;
}

bool trimClip(Sequence &sequence, const QString &clipId, const QString &edge, qint64 time, qint64 mediaDuration, QString *error)
{
    SequenceTrack *track = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return fail(error, tr("Clip introuvable."));
    if (track->locked)
        return fail(error, lockedMessage(*track));
    const bool bounded = clip->isTimed() && !clip->loop && mediaDuration > 0;
    if (edge == QLatin1String("start")) {
        qint64 newStart = qBound<qint64>(0, time, clip->end() - kMinimumClip);
        if (clip->isTimed() && !clip->loop)
            newStart = qMax(newStart, clip->start - clip->in);   // pas avant le début du média
        if (const SequenceClip *other = overlapping(*track, newStart, clip->end(), clip->id))
            newStart = qMax(newStart, other->end());
        const qint64 delta = newStart - clip->start;
        if (delta == 0)
            return true;
        clip->start = newStart;
        clip->duration -= delta;
        if (clip->isTimed())
            clip->in = qMax<qint64>(0, clip->in + delta);
        for (auto it = clip->keyframes.begin(); it != clip->keyframes.end(); ++it) {
            for (SequenceKeyframe &point : it.value())
                point.t = qBound<qint64>(0, point.t - delta, clip->duration);
        }
        clip->fadeIn = qMin(clip->fadeIn, clip->duration);
        clip->fadeOut = qMin(clip->fadeOut, clip->duration);
        return true;
    }
    if (edge == QLatin1String("end")) {
        qint64 newEnd = qMax(time, clip->start + kMinimumClip);
        if (bounded)
            newEnd = qMin(newEnd, clip->start + (mediaDuration - clip->in));
        for (const SequenceClip &other : track->clips) {
            if (other.id != clip->id && other.start >= clip->start)
                newEnd = qMin(newEnd, other.start);
        }
        if (newEnd - clip->start < kMinimumClip)
            return fail(error, tr("Pas de place pour prolonger ce clip."));
        clip->duration = newEnd - clip->start;
        for (auto it = clip->keyframes.begin(); it != clip->keyframes.end(); ++it)
            it.value().removeIf([&](const SequenceKeyframe &point) { return point.t > clip->duration; });
        clip->fadeIn = qMin(clip->fadeIn, clip->duration);
        clip->fadeOut = qMin(clip->fadeOut, clip->duration);
        return true;
    }
    return fail(error, tr("Bord inconnu : %1.").arg(edge));
}

QString splitClip(Sequence &sequence, const QString &clipId, qint64 at, QString *error)
{
    SequenceTrack *track = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return failId(error, tr("Clip introuvable."));
    if (track->locked)
        return failId(error, lockedMessage(*track));
    if (at - clip->start < kMinimumClip || clip->end() - at < kMinimumClip)
        return failId(error, tr("Placez le curseur à l'intérieur du clip pour le couper."));
    const qint64 offset = at - clip->start;
    SequenceClip second = *clip;
    second.id = newId();
    second.start = at;
    second.duration = clip->end() - at;
    if (second.isTimed())
        second.in = clip->in + offset;
    second.fadeIn = 0;
    clip->fadeOut = 0;
    // Les images clés se partagent ; à la coupe, chaque moitié garde la valeur exacte de cet instant.
    for (auto it = clip->keyframes.begin(); it != clip->keyframes.end(); ++it) {
        const double cutValue = interpolate(it.value(), offset);
        QList<SequenceKeyframe> before, after;
        for (const SequenceKeyframe &point : it.value()) {
            if (point.t < offset)
                before.append(point);
            else if (point.t > offset)
                after.append({ point.t - offset, point.value });
        }
        before.append({ offset, cutValue });
        after.prepend({ 0, cutValue });
        it.value() = before;
        second.keyframes[it.key()] = after;
    }
    clip->duration = offset;
    clip->fadeIn = qMin(clip->fadeIn, clip->duration);
    second.fadeOut = qMin(second.fadeOut, second.duration);
    track->clips.append(second);
    sortClips(*track);
    return second.id;
}

QString duplicateClip(Sequence &sequence, const QString &clipId, QString *error)
{
    SequenceTrack *track = nullptr;
    const SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return failId(error, tr("Clip introuvable."));
    if (track->locked)
        return failId(error, lockedMessage(*track));
    SequenceClip copy = *clip;
    copy.id = newId();
    copy.start = firstFreeStart(*track, clip->end(), clip->duration);
    track->clips.append(copy);
    sortClips(*track);
    return copy.id;
}

bool removeClip(Sequence &sequence, const QString &clipId, QString *error)
{
    SequenceTrack *track = nullptr;
    if (!sequence.clip(clipId, &track))
        return fail(error, tr("Clip introuvable."));
    if (track->locked)
        return fail(error, lockedMessage(*track));
    track->clips.removeIf([&](const SequenceClip &c) { return c.id == clipId; });
    return true;
}

bool setClipValue(Sequence &sequence, const QString &clipId, const QString &field, const QVariant &value, QString *error)
{
    SequenceTrack *track = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return fail(error, tr("Clip introuvable."));
    if (track->locked)
        return fail(error, lockedMessage(*track));
    if (field == QLatin1String("opacity"))
        clip->opacity = qBound(0.0, value.toDouble(), 1.0);
    else if (field == QLatin1String("scale"))
        clip->scale = qBound(0.05, value.toDouble(), 10.0);
    else if (field == QLatin1String("volume"))
        clip->volume = qBound(0.0, value.toDouble(), 1.0);
    else if (field == QLatin1String("x"))
        clip->x = qBound(-1.0, value.toDouble(), 2.0);
    else if (field == QLatin1String("y"))
        clip->y = qBound(-1.0, value.toDouble(), 2.0);
    else if (field == QLatin1String("w"))
        clip->w = qBound(0.01, value.toDouble(), 4.0);
    else if (field == QLatin1String("h"))
        clip->h = qBound(0.01, value.toDouble(), 4.0);
    else if (field == QLatin1String("fit")) {
        const QString fit = value.toString();
        if (fit != QLatin1String("contain") && fit != QLatin1String("cover") && fit != QLatin1String("stretch"))
            return fail(error, tr("Mise à l'échelle inconnue : %1.").arg(fit));
        clip->fit = fit;
    } else if (field == QLatin1String("zoom"))
        clip->zoom = qBound(1.0, value.toDouble(), 4.0);
    else if (field == QLatin1String("focusX"))
        clip->focusX = qBound(0.0, value.toDouble(), 1.0);
    else if (field == QLatin1String("focusY"))
        clip->focusY = qBound(0.0, value.toDouble(), 1.0);
    else if (field == QLatin1String("fadeIn"))
        clip->fadeIn = qBound<qint64>(0, value.toLongLong(), clip->duration);
    else if (field == QLatin1String("fadeOut"))
        clip->fadeOut = qBound<qint64>(0, value.toLongLong(), clip->duration);
    else if (field == QLatin1String("loop"))
        clip->loop = value.toBool();
    else if (field == QLatin1String("text") && clip->isTextual())
        clip->text = value.toString();
    else if (field == QLatin1String("in") && clip->isTimed())
        clip->in = qMax<qint64>(0, value.toLongLong());
    else if (field == QLatin1String("duration")) {
        return trimClip(sequence, clipId, QStringLiteral("end"), clip->start + value.toLongLong(), 0, error);
    } else if (field.startsWith(QLatin1String("style.")) && clip->isTextual())
        clip->style.insert(field.mid(6), QJsonValue::fromVariant(value));
    else
        return fail(error, tr("Réglage de clip inconnu : %1.").arg(field));
    return true;
}

bool setKeyframe(Sequence &sequence, const QString &clipId, const QString &property, qint64 t, double value, QString *error)
{
    SequenceTrack *track = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return fail(error, tr("Clip introuvable."));
    if (track->locked)
        return fail(error, lockedMessage(*track));
    if (!keyframeProperties().contains(property))
        return fail(error, tr("Cette propriété ne s'anime pas : %1.").arg(property));
    if (t < 0 || t > clip->duration)
        return fail(error, tr("Une image clé se pose dans la durée du clip."));
    QList<SequenceKeyframe> &points = clip->keyframes[property];
    for (SequenceKeyframe &point : points) {
        if (qAbs(point.t - t) <= 1) {
            point.value = value;
            return true;
        }
    }
    points.append({ t, value });
    std::sort(points.begin(), points.end(), [](const SequenceKeyframe &a, const SequenceKeyframe &b) { return a.t < b.t; });
    return true;
}

bool removeKeyframe(Sequence &sequence, const QString &clipId, const QString &property, qint64 t, QString *error)
{
    SequenceTrack *track = nullptr;
    SequenceClip *clip = sequence.clip(clipId, &track);
    if (!clip)
        return fail(error, tr("Clip introuvable."));
    if (track->locked)
        return fail(error, lockedMessage(*track));
    QList<SequenceKeyframe> &points = clip->keyframes[property];
    const qsizetype removed = points.removeIf([&](const SequenceKeyframe &point) { return qAbs(point.t - t) <= 1; });
    if (points.isEmpty())
        clip->keyframes.remove(property);
    return removed > 0 || fail(error, tr("Aucune image clé à cet instant."));
}

QString addMarker(Sequence &sequence, qint64 t, const QString &label)
{
    SequenceMarker marker { newId(), qMax<qint64>(0, t), label.isEmpty() ? tr("Repère %1").arg(sequence.markers.size() + 1) : label };
    sequence.markers.append(marker);
    std::sort(sequence.markers.begin(), sequence.markers.end(), [](const SequenceMarker &a, const SequenceMarker &b) { return a.t < b.t; });
    return marker.id;
}

bool removeMarker(Sequence &sequence, const QString &markerId, QString *error)
{
    const qsizetype removed = sequence.markers.removeIf([&](const SequenceMarker &marker) { return marker.id == markerId; });
    return removed > 0 || fail(error, tr("Repère introuvable."));
}

double valueAt(const SequenceClip &clip, const QString &property, qint64 local)
{
    const auto points = clip.keyframes.constFind(property);
    if (points != clip.keyframes.constEnd() && !points->isEmpty())
        return interpolate(*points, local);
    if (property == QLatin1String("opacity"))
        return clip.opacity;
    if (property == QLatin1String("scale"))
        return clip.scale;
    if (property == QLatin1String("x"))
        return clip.x;
    if (property == QLatin1String("y"))
        return clip.y;
    if (property == QLatin1String("volume"))
        return clip.volume;
    return 0;
}

QVariantList layersAt(const Sequence &sequence, qint64 t, const SequenceMediaLookup &lookup)
{
    QVariantList layers;
    const bool soloing = sequence.anySolo();
    for (qsizetype index = 0; index < sequence.tracks.size(); ++index) {
        const SequenceTrack &track = sequence.tracks.at(index);
        const bool soloedOut = soloing && !track.solo;
        for (const SequenceClip &clip : track.clips) {
            if (t < clip.start || t >= clip.end())
                continue;
            const qint64 local = t - clip.start;
            const SequenceMediaInfo media = clip.isMedia() && lookup ? lookup(clip.mediaId) : SequenceMediaInfo();
            const bool audioTrack = track.kind == QLatin1String("audio");
            const bool visible = !audioTrack && clip.kind != QLatin1String("audio") && track.visible && !soloedOut;
            const bool audible = clip.isTimed() && !track.muted && !soloedOut && !media.missing;
            const double fade = fadeFactor(clip, local);
            const double scale = valueAt(clip, QStringLiteral("scale"), local);
            const double w = clip.w * scale;
            const double h = clip.h * scale;
            const double x = valueAt(clip, QStringLiteral("x"), local) + (clip.w - w) / 2.0;
            const double y = valueAt(clip, QStringLiteral("y"), local) + (clip.h - h) / 2.0;
            qint64 mediaTime = clip.in + local;
            if (clip.loop && media.durationMs > 0)
                mediaTime %= media.durationMs;
            QVariantMap layer {
                { QStringLiteral("clipId"), clip.id },
                { QStringLiteral("trackId"), track.id },
                { QStringLiteral("layer"), int(index) },
                { QStringLiteral("kind"), clip.kind },
                { QStringLiteral("mediaId"), clip.mediaId },
                { QStringLiteral("mediaKind"), media.kind },
                { QStringLiteral("source"), media.source },
                { QStringLiteral("missing"), clip.isMedia() && (media.missing || media.source.isEmpty()) },
                { QStringLiteral("text"), clip.text },
                { QStringLiteral("style"), clip.style.toVariantMap() },
                { QStringLiteral("x"), x }, { QStringLiteral("y"), y }, { QStringLiteral("w"), w }, { QStringLiteral("h"), h },
                { QStringLiteral("opacity"), qBound(0.0, valueAt(clip, QStringLiteral("opacity"), local), 1.0) * fade },
                { QStringLiteral("volume"), audible ? qBound(0.0, valueAt(clip, QStringLiteral("volume"), local), 1.0) * fade : 0.0 },
                { QStringLiteral("fit"), clip.fit },
                { QStringLiteral("zoom"), clip.zoom },
                { QStringLiteral("focusX"), clip.focusX },
                { QStringLiteral("focusY"), clip.focusY },
                { QStringLiteral("visible"), visible },
                { QStringLiteral("audible"), audible },
                { QStringLiteral("mediaTime"), mediaTime },
                { QStringLiteral("local"), local },
                { QStringLiteral("loop"), clip.loop },
            };
            layers.append(layer);
        }
    }
    return layers;
}

}  // namespace SequenceOps

}  // namespace lyne
