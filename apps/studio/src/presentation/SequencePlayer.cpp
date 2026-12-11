#include "presentation/SequencePlayer.h"

#include "core/Journal.h"
#include "media/MediaEngine.h"

#include <QJsonObject>
#include <QSet>
#include <QUrl>

namespace lyne {

namespace {

QStringList layerRoles()
{
    return { QStringLiteral("clipId"), QStringLiteral("trackId"), QStringLiteral("layer"), QStringLiteral("kind"),
             QStringLiteral("mediaId"), QStringLiteral("mediaKind"), QStringLiteral("source"), QStringLiteral("missing"),
             QStringLiteral("text"), QStringLiteral("style"), QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("w"),
             QStringLiteral("h"), QStringLiteral("opacity"), QStringLiteral("volume"), QStringLiteral("fit"),
             QStringLiteral("zoom"), QStringLiteral("focusX"), QStringLiteral("focusY"),
             QStringLiteral("visible"), QStringLiteral("audible"), QStringLiteral("mediaTime"), QStringLiteral("local"),
             QStringLiteral("loop") };
}

QString clock(qint64 ms)
{
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2.%3").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0')).arg((ms % 1000) / 100);
}

}  // namespace

SequencePlayer::SequencePlayer(QObject *parent)
    : QObject(parent)
    , m_layers(layerRoles(), QStringLiteral("clipId"), this)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &SequencePlayer::tick);
}

SequencePlayer::~SequencePlayer()
{
    releaseVoices();
}

qint64 SequencePlayer::position() const
{
    const qint64 t = m_playing ? m_base + m_clock.elapsed() : m_base;
    return qBound<qint64>(0, t, m_duration);
}

void SequencePlayer::setPositionBase(qint64 positionMs)
{
    m_base = qBound<qint64>(0, positionMs, m_duration);
    m_clock.restart();
}

void SequencePlayer::setLooping(bool looping)
{
    if (m_looping == looping)
        return;
    m_looping = looping;
    emit stateChanged();
}

void SequencePlayer::setAudible(bool audible)
{
    if (m_audible == audible)
        return;
    m_audible = audible;
    update(false);
    emit stateChanged();
}

void SequencePlayer::setSilenced(bool silenced)
{
    if (m_silenced == silenced)
        return;
    m_silenced = silenced;
    update(false);
    emit stateChanged();
}

QVariantMap SequencePlayer::stats() const
{
    return {
        { QStringLiteral("maxDriftMs"), m_maxDrift },
        { QStringLiteral("resyncs"), m_resyncs },
        { QStringLiteral("samples"), m_driftSamples },
        { QStringLiteral("voices"), int(m_voices.size()) },
    };
}

SequenceMediaInfo SequencePlayer::media(const QString &mediaId) const
{
    return m_media.value(mediaId, SequenceMediaInfo { {}, {}, {}, 0, true });
}

void SequencePlayer::load(const QVariantMap &resolvedSlide, bool keepPosition)
{
    const QString slideId = resolvedSlide.value(QStringLiteral("id")).toString();
    const bool sameSequence = keepPosition && m_loaded && slideId == m_slideId;
    const qint64 keep = sameSequence ? position() : 0;
    const bool wasPlaying = sameSequence && m_playing;

    m_sequence = Sequence::fromJson(QJsonObject::fromVariantMap(resolvedSlide.value(QStringLiteral("sequence")).toMap()));
    m_media.clear();
    const QVariantMap media = resolvedSlide.value(QStringLiteral("sequenceMedia")).toMap();
    for (auto it = media.constBegin(); it != media.constEnd(); ++it) {
        const QVariantMap info = it.value().toMap();
        m_media.insert(it.key(), { info.value(QStringLiteral("kind")).toString(), info.value(QStringLiteral("name")).toString(),
                                   info.value(QStringLiteral("source")).toString(), info.value(QStringLiteral("durationMs")).toLongLong(),
                                   info.value(QStringLiteral("missing")).toBool() });
    }
    m_missing = resolvedSlide.value(QStringLiteral("missingMedia")).toStringList();
    m_slideId = slideId;
    m_duration = m_sequence.duration();
    m_looping = m_sequence.loop;
    m_loaded = true;
    if (!sameSequence) {
        releaseVoices();
        m_maxDrift = 0;
        m_resyncs = 0;
        m_driftSamples = 0;
    }
    m_ended = false;
    m_playing = wasPlaying;
    setPositionBase(qMin(keep, m_duration));
    if (m_playing)
        m_timer.start();
    else
        m_timer.stop();
    emit loadedChanged();
    emit stateChanged();
    update(true);
}

void SequencePlayer::unload()
{
    if (!m_loaded)
        return;
    m_timer.stop();
    m_playing = false;
    m_ended = false;
    m_loaded = false;
    m_slideId.clear();
    m_sequence = {};
    m_media.clear();
    m_missing.clear();
    m_duration = 0;
    m_base = 0;
    releaseVoices();
    m_layers.sync({});
    emit loadedChanged();
    emit stateChanged();
    emit positionChanged();
}

void SequencePlayer::play()
{
    if (!m_loaded || m_duration <= 0)
        return;
    if (m_ended || position() >= m_duration)
        m_base = 0;
    m_ended = false;
    m_playing = true;
    m_clock.restart();
    m_timer.start();
    logInfo(m_category, tr("Lecture de la séquence à %1.").arg(clock(m_base)));
    emit stateChanged();
    update(true);
}

void SequencePlayer::pause()
{
    if (!m_playing)
        return;
    m_base = position();
    m_playing = false;
    m_timer.stop();
    logInfo(m_category, tr("Séquence en pause à %1.").arg(clock(m_base)));
    emit stateChanged();
    update(true);
}

void SequencePlayer::togglePlay()
{
    m_playing ? pause() : play();
}

void SequencePlayer::stop()
{
    if (!m_loaded)
        return;
    m_playing = false;
    m_ended = false;
    m_timer.stop();
    m_base = 0;
    logInfo(m_category, tr("Séquence arrêtée, revenue au début."));
    emit stateChanged();
    update(true);
}

void SequencePlayer::seek(qint64 positionMs)
{
    if (!m_loaded)
        return;
    m_ended = false;
    setPositionBase(positionMs);
    emit stateChanged();
    update(true);
}

QObject *SequencePlayer::voice(const QString &clipId) const
{
    return m_voices.value(clipId).data();
}

void SequencePlayer::tick()
{
    if (!m_playing)
        return;
    const qint64 t = m_base + m_clock.elapsed();
    if (t >= m_duration) {
        if (m_looping && m_duration > 0) {
            setPositionBase(t % m_duration);
            update(true);
            return;
        }
        m_base = m_duration;
        m_playing = false;
        m_ended = true;
        m_timer.stop();
        update(true);
        emit stateChanged();
        logInfo(m_category, tr("Fin de la séquence."));
        emit finished();
        return;
    }
    update(false);
}

void SequencePlayer::update(bool seeking)
{
    if (!m_loaded)
        return;
    const auto lookup = [this](const QString &id) { return media(id); };
    QVariantList layers;
    if (m_ended && m_sequence.endAction == QLatin1String("black"))
        layers = {};
    else if (m_ended)
        layers = SequenceOps::layersAt(m_sequence, qMax<qint64>(0, m_duration - 1), lookup);   // la dernière image reste
    else
        layers = SequenceOps::layersAt(m_sequence, position(), lookup);
    syncVoices(m_ended ? qMax<qint64>(0, m_duration - 1) : position(), seeking);
    // Volume réel : celui de la couche, coupé si l'aperçu est muet ou si le média est effacé du programme.
    for (const QVariant &value : std::as_const(layers)) {
        const QVariantMap layer = value.toMap();
        if (MediaEngine *voice = m_voices.value(layer.value(QStringLiteral("clipId")).toString())) {
            voice->setVolume(layer.value(QStringLiteral("volume")).toDouble());
            voice->setMuted(!m_audible || m_silenced || !layer.value(QStringLiteral("audible")).toBool());
        }
    }
    m_layers.sync(layers);
    emit positionChanged();
}

void SequencePlayer::syncVoices(qint64 t, bool seeking)
{
    static QElapsedTimer wall;
    if (!wall.isValid())
        wall.start();
    const qint64 now = wall.elapsed();
    QSet<QString> wanted;
    bool changed = false;
    for (const SequenceTrack &track : m_sequence.tracks) {
        for (const SequenceClip &clip : track.clips) {
            if (!clip.isTimed())
                continue;
            const SequenceMediaInfo info = media(clip.mediaId);
            if (info.missing || info.source.isEmpty())
                continue;
            if (t < clip.start - kPrerollMs || t >= clip.end())
                continue;
            wanted.insert(clip.id);
            QPointer<MediaEngine> &voice = m_voices[clip.id];
            if (!voice) {
                voice = new MediaEngine(this);
                voice->setQuiet(true);
                voice->setLogCategory(m_category);
                voice->setMuted(true);
                // Prêt après coup (chargement plus long que la préparation) : en pause, rien ne le placerait à
                // l'instant voulu ; on le fait dès qu'il est prêt, pour que l'image de cet instant s'affiche.
                connect(voice, &MediaEngine::loadedChanged, this, [this] {
                    if (m_loaded && !m_playing)
                        update(true);
                });
                changed = true;
            }
            const QUrl source(info.source);
            if (voice->source() != source)
                voice->load(source);
            if (!voice->isLoaded())
                continue;

            const bool active = t >= clip.start;
            qint64 expected = clip.in + qMax<qint64>(0, t - clip.start);
            if (clip.loop && info.durationMs > 0)
                expected %= info.durationMs;
            if (!active)
                voice->setMuted(true);   // préparé, pas encore audible
            if (m_playing && active) {
                if (!voice->isPlaying()) {
                    voice->seek(expected);
                    voice->play();
                    m_settleUntil.insert(clip.id, now + 400);
                    continue;
                }
                const qint64 drift = voice->position() - expected;
                if (now >= m_settleUntil.value(clip.id) && !seeking) {
                    m_maxDrift = qMax(m_maxDrift, qAbs(drift));
                    ++m_driftSamples;
                }
                if (qAbs(drift) > kResyncMs) {
                    voice->seek(expected);
                    ++m_resyncs;
                    m_settleUntil.insert(clip.id, now + 400);
                }
            } else {
                if (voice->isPlaying())
                    voice->pause();
                // Un lecteur jamais démarré ne montre pas d'image quand on le déplace : on le met en pause (sans
                // son), pour que l'image de l'instant voulu s'affiche dans l'aperçu ou sur la sortie.
                if (voice->stateName() == QLatin1String("stopped")) {
                    voice->setMuted(true);
                    voice->play();
                    voice->pause();
                    voice->seek(expected);
                } else if (qAbs(voice->position() - expected) > 40) {
                    voice->seek(expected);
                }
            }
        }
    }
    // Les lecteurs des clips passés ou lointains sont rendus.
    for (auto it = m_voices.begin(); it != m_voices.end();) {
        if (!wanted.contains(it.key())) {
            if (it.value())
                it.value()->deleteLater();
            m_settleUntil.remove(it.key());
            it = m_voices.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) {
        ++m_voiceRevision;
        emit voicesChanged();
    }
}

void SequencePlayer::releaseVoices()
{
    if (m_voices.isEmpty())
        return;
    for (const QPointer<MediaEngine> &voice : std::as_const(m_voices)) {
        if (voice)
            voice->deleteLater();
    }
    m_voices.clear();
    m_settleUntil.clear();
    ++m_voiceRevision;
    emit voicesChanged();
}

}  // namespace lyne
