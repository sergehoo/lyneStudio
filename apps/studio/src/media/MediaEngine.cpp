#include "media/MediaEngine.h"

#include "core/Journal.h"

#include <QAudioOutput>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMediaPlayer>
#include <QVideoFrameFormat>
#include <QVideoSink>

namespace lyne {

namespace {
const QString kDefaultCategory = QStringLiteral("média");

// Traces de mise au point : QT_LOGGING_RULES="lyne.media.debug=true"
Q_LOGGING_CATEGORY(lcMedia, "lyne.media", QtWarningMsg)
}

MediaEngine::MediaEngine(QObject *parent)
    : QObject(parent)
    , m_audio(new QAudioOutput(this))
    , m_masterSink(new QVideoSink(this))
{
    // Connexion avec contexte : onFrame s'exécute sur le fil principal, même
    // si le backend publie les images depuis un fil de décodage.
    connect(m_masterSink, &QVideoSink::videoFrameChanged, this, &MediaEngine::onFrame);
    connect(m_audio, &QAudioOutput::volumeChanged, this, &MediaEngine::volumeChanged);
    connect(m_audio, &QAudioOutput::mutedChanged, this, &MediaEngine::mutedChanged);
}

MediaEngine::~MediaEngine()
{
    destroyPlayer();
}

void MediaEngine::createPlayer()
{
    // Un lecteur neuf par média chargé. Constat de la Phase 0 (Qt 6.12,
    // backend AVFoundation) : après la fin naturelle d'un clip, un lecteur
    // réutilisé « joue » le média suivant sans plus livrer d'images. Repartir
    // d'un lecteur propre supprime ce cas et prépare le préchargement du
    // média suivant.
    m_player = new QMediaPlayer(this);
    m_player->setAudioOutput(m_audio);
    m_player->setVideoSink(m_masterSink);
    m_player->setLoops(m_looping ? QMediaPlayer::Infinite : QMediaPlayer::Once);

    connect(m_player, &QMediaPlayer::positionChanged, this, &MediaEngine::positionChanged);
    connect(m_player, &QMediaPlayer::durationChanged, this, &MediaEngine::durationChanged);

    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        qCDebug(lcMedia) << "état de lecture" << state << "position" << m_player->position();
        emit stateChanged();
    });

    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        qCDebug(lcMedia) << "statut du média" << status << sourceName();
        if (status == QMediaPlayer::InvalidMedia && m_error.isEmpty())
            setError(tr("Média invalide ou format non pris en charge sur ce poste."));

        const bool loaded = (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::BufferedMedia
                             || status == QMediaPlayer::BufferingMedia || status == QMediaPlayer::EndOfMedia);
        if (loaded != m_loaded) {
            m_loaded = loaded;
            if (loaded)
                info(tr("Média prêt : %1").arg(sourceName()));
            // Point d'entrée : le média se place là avant de démarrer.
            if (loaded && m_startPending) {
                m_startPending = false;
                if (m_startPosition > 0 && m_player->isSeekable())
                    m_player->setPosition(qMin(m_startPosition, qMax<qint64>(0, m_player->duration() - 1)));
            }
            emit loadedChanged();
        }
        if (status == QMediaPlayer::EndOfMedia) {
            info(tr("Fin du média : %1").arg(sourceName()));
            if (!m_looping) {
                setEnded(true);
                emit finished();
            }
        }
    });

    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &text) {
        if (error == QMediaPlayer::NoError)
            return;
        if (error == QMediaPlayer::FormatError || error == QMediaPlayer::ResourceError)
            setError(tr("Média illisible sur ce poste : format non pris en charge ou fichier endommagé (%1).").arg(text));
        else
            setError(text.isEmpty() ? tr("Erreur de lecture sans description.") : text);
    });
}

void MediaEngine::destroyPlayer()
{
    if (!m_player)
        return;

    QMediaPlayer *player = m_player;
    m_player = nullptr;
    player->disconnect(this);
    player->stop();
    player->setVideoSink(nullptr);
    player->setAudioOutput(nullptr);
    player->deleteLater();
}

QString MediaEngine::sourceName() const
{
    if (m_source.isEmpty())
        return {};
    return m_source.isLocalFile() ? QFileInfo(m_source.toLocalFile()).fileName() : m_source.toString();
}

QString MediaEngine::stateName() const
{
    if (m_player) {
        switch (m_player->playbackState()) {
        case QMediaPlayer::PlayingState:
            return QStringLiteral("playing");
        case QMediaPlayer::PausedState:
            return QStringLiteral("paused");
        case QMediaPlayer::StoppedState:
            break;
        }
    }
    return QStringLiteral("stopped");
}

bool MediaEngine::isPlaying() const
{
    return m_player && m_player->playbackState() == QMediaPlayer::PlayingState;
}

bool MediaEngine::hasVideo() const
{
    return m_loaded && m_player && m_player->hasVideo();
}

qint64 MediaEngine::position() const
{
    return m_player ? m_player->position() : 0;
}

qint64 MediaEngine::duration() const
{
    return m_player ? m_player->duration() : 0;
}

qreal MediaEngine::volume() const
{
    return m_audio->volume();
}

bool MediaEngine::isMuted() const
{
    return m_audio->isMuted();
}

void MediaEngine::setVolume(qreal volume)
{
    m_audio->setVolume(float(qBound(0.0, volume, 1.0)));
}

void MediaEngine::setMuted(bool muted)
{
    if (m_audio->isMuted() == muted)
        return;
    m_audio->setMuted(muted);
    info(muted ? tr("Son du média coupé.") : tr("Son du média rétabli."));
}

void MediaEngine::setLooping(bool looping)
{
    if (m_looping == looping)
        return;
    m_looping = looping;
    if (m_player)
        m_player->setLoops(looping ? QMediaPlayer::Infinite : QMediaPlayer::Once);
    emit loopingChanged();
}

void MediaEngine::setStartPosition(qint64 positionMs)
{
    positionMs = qMax<qint64>(0, positionMs);
    if (m_startPosition == positionMs)
        return;
    m_startPosition = positionMs;
    emit startPositionChanged();
}

void MediaEngine::setEnded(bool ended)
{
    if (m_ended == ended)
        return;
    m_ended = ended;
    emit endedChanged();
}

bool MediaEngine::isSeekable() const
{
    return m_player && m_loaded && m_player->isSeekable();
}

void MediaEngine::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    if (!error.isEmpty())
        logError(m_category, tr("%1 — %2").arg(sourceName().isEmpty() ? tr("média") : sourceName(), error));
    emit errorChanged();
}

void MediaEngine::resetFrameState()
{
    m_lastFrame = QVideoFrame();
    m_framesDelivered = 0;
    if (!m_frameInfo.isEmpty()) {
        m_frameInfo.clear();
        emit frameInfoChanged();
    }
    for (const auto &sink : std::as_const(m_sinks)) {
        if (sink)
            sink->setVideoFrame(QVideoFrame());
    }
}

void MediaEngine::load(const QUrl &source)
{
    destroyPlayer();
    resetFrameState();
    setError({});

    m_source = source;
    m_startPending = !source.isEmpty();
    setEnded(false);
    if (m_loaded) {
        m_loaded = false;
        emit loadedChanged();
    }
    emit sourceChanged();
    emit stateChanged();
    emit positionChanged();
    emit durationChanged();

    if (source.isEmpty())
        return;

    if (source.isLocalFile()) {
        const QFileInfo info(source.toLocalFile());
        if (!info.exists()) {
            setError(tr("Fichier introuvable : %1").arg(info.absoluteFilePath()));
            return;
        }
        if (!info.isReadable()) {
            setError(tr("Fichier inaccessible en lecture : %1").arg(info.absoluteFilePath()));
            return;
        }
    }

    info(tr("Chargement du média : %1").arg(sourceName()));
    createPlayer();
    m_player->setSource(source);
}

void MediaEngine::unload()
{
    load(QUrl());
}

bool MediaEngine::play()
{
    if (!m_player || m_source.isEmpty() || !m_error.isEmpty() || !m_loaded) {
        logWarning(m_category, tr("Lecture refusée : aucun média prêt."));
        return false;
    }
    // Après la fin du clip : une nouvelle lecture repart du point d'entrée, jamais d'une image figée.
    if (m_ended) {
        if (m_player->isSeekable())
            m_player->setPosition(m_startPosition);
        setEnded(false);
    }
    m_player->play();
    info(tr("Lecture : %1").arg(sourceName()));
    return true;
}

void MediaEngine::pause()
{
    if (!isPlaying())
        return;
    m_player->pause();
    info(tr("Pause : %1").arg(sourceName()));
}

void MediaEngine::stop()
{
    if (!m_player || (m_player->playbackState() == QMediaPlayer::StoppedState && !m_ended))
        return;
    m_player->stop();
    // « Arrêt » revient au point d'entrée.
    if (m_startPosition > 0 && m_player->isSeekable())
        m_player->setPosition(m_startPosition);
    setEnded(false);
    info(tr("Arrêt : %1").arg(sourceName()));
}

void MediaEngine::seek(qint64 positionMs)
{
    if (m_player && m_loaded && m_player->isSeekable()) {
        m_player->setPosition(qBound<qint64>(0, positionMs, m_player->duration()));
        if (positionMs < m_player->duration())
            setEnded(false);
    }
}

void MediaEngine::info(const QString &message) const
{
    if (!m_quiet)
        logInfo(m_category, message);
}

void MediaEngine::attachSink(QObject *object)
{
    auto *sink = qobject_cast<QVideoSink *>(object);
    if (!sink || m_sinks.contains(sink))
        return;

    m_sinks.append(sink);
    connect(sink, &QObject::destroyed, this, [this] { m_sinks.removeAll(nullptr); });

    // Une vue ouverte en cours de lecture (ou en pause) reçoit tout de suite
    // la dernière image connue.
    if (m_lastFrame.isValid())
        sink->setVideoFrame(m_lastFrame);
}

void MediaEngine::detachSink(QObject *object)
{
    auto *sink = qobject_cast<QVideoSink *>(object);
    if (!sink)
        return;
    sink->disconnect(this);
    m_sinks.removeAll(sink);
}

void MediaEngine::onFrame(const QVideoFrame &frame)
{
    m_lastFrame = frame;

    for (const auto &sink : std::as_const(m_sinks)) {
        if (sink)
            sink->setVideoFrame(frame);
    }

    if (!frame.isValid())
        return;

    ++m_framesDelivered;

    const QString storage = (frame.handleType() == QVideoFrame::RhiTextureHandle)
        ? tr("texture GPU")
        : tr("mémoire centrale");
    const QString info = tr("%1 × %2 · %3 · %4")
                             .arg(frame.width())
                             .arg(frame.height())
                             .arg(QVideoFrameFormat::pixelFormatToString(frame.pixelFormat()), storage);
    if (info != m_frameInfo) {
        m_frameInfo = info;
        emit frameInfoChanged();
    }
}

} // namespace lyne
