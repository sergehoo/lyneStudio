#include "media/SourcePool.h"

#include <QAudioOutput>
#include <QLoggingCategory>
#include <QMediaPlayer>
#include <QTimer>
#include <QVideoSink>

namespace lyne {

namespace {
Q_LOGGING_CATEGORY(lcSources, "lyne.sources", QtWarningMsg)
}

SourcePool::SourcePool(QObject *parent)
    : QObject(parent)
{
}

SourcePool::~SourcePool()
{
    const QStringList keys = m_sources.keys();
    for (const QString &key : keys)
        close(key);
}

SourcePool::Source *SourcePool::open(const QString &key, const QUrl &url)
{
    auto *source = new Source;
    source->player = new QMediaPlayer(this);
    // Une sortie audio coupée : sans elle, le moteur du système reste en chargement ; l'incrustation reste muette.
    source->audio = new QAudioOutput(this);
    source->audio->setMuted(true);
    source->player->setAudioOutput(source->audio);
    source->master = new QVideoSink(this);
    source->release = new QTimer(this);
    source->release->setSingleShot(true);
    source->release->setInterval(kReleaseDelayMs);
    connect(source->release, &QTimer::timeout, this, [this, key] {
        const Source *current = m_sources.value(key);
        if (current && current->sinks.isEmpty())
            close(key);
    });
    // Connexion avec contexte : la distribution se fait sur le fil principal, même si le décodeur publie ailleurs.
    connect(source->master, &QVideoSink::videoFrameChanged, this, [this, key](const QVideoFrame &frame) {
        Source *current = m_sources.value(key);
        if (!current)
            return;
        current->last = frame;
        ++current->frames;
        for (const QPointer<QVideoSink> &sink : std::as_const(current->sinks)) {
            if (sink)
                sink->setVideoFrame(frame);
        }
    });
    connect(source->player, &QMediaPlayer::errorOccurred, this, [this, key](QMediaPlayer::Error, const QString &text) {
        Source *current = m_sources.value(key);
        if (!current)
            return;
        current->error = text;
        qCWarning(lcSources) << "Source vidéo" << key << ":" << text;
    });
    // La lecture part une fois le média chargé : demandée avant, le moteur du système l'ignore.
    connect(source->player, &QMediaPlayer::mediaStatusChanged, this, [this, key](QMediaPlayer::MediaStatus status) {
        Source *current = m_sources.value(key);
        qCDebug(lcSources) << "Source vidéo" << key << "état" << status;
        if (current && status == QMediaPlayer::LoadedMedia && current->player->playbackState() != QMediaPlayer::PlayingState)
            current->player->play();
    });
    source->player->setVideoSink(source->master);
    source->player->setLoops(QMediaPlayer::Infinite);
    source->player->setSource(url);
    m_sources.insert(key, source);
    emit activeChanged();
    return source;
}

void SourcePool::close(const QString &key)
{
    Source *source = m_sources.take(key);
    if (!source)
        return;
    source->player->stop();
    source->player->setVideoSink(nullptr);
    source->player->deleteLater();
    source->audio->deleteLater();
    source->master->deleteLater();
    source->release->deleteLater();
    delete source;
    emit activeChanged();
}

void SourcePool::attach(const QUrl &url, QObject *object)
{
    auto *sink = qobject_cast<QVideoSink *>(object);
    const QString key = url.toString();
    if (!sink || key.isEmpty())
        return;
    Source *source = m_sources.value(key);
    if (!source)
        source = open(key, url);
    source->release->stop();
    if (!source->sinks.contains(sink)) {
        source->sinks.append(sink);
        connect(sink, &QObject::destroyed, this, [this, key] {
            Source *current = m_sources.value(key);
            if (!current)
                return;
            current->sinks.removeAll(nullptr);
            if (current->sinks.isEmpty())
                current->release->start();
        });
    }
    if (source->last.isValid())
        sink->setVideoFrame(source->last);   // une vue ouverte en cours de lecture reçoit tout de suite la dernière image
}

void SourcePool::detach(const QUrl &url, QObject *object)
{
    auto *sink = qobject_cast<QVideoSink *>(object);
    Source *source = m_sources.value(url.toString());
    if (!sink || !source)
        return;
    sink->disconnect(this);
    source->sinks.removeAll(sink);
    source->sinks.removeAll(nullptr);
    if (source->sinks.isEmpty())
        source->release->start();
}

int SourcePool::framesOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    return source ? source->frames : -1;
}

QString SourcePool::errorOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    return source ? source->error : QString();
}

int SourcePool::sinksOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    return source ? int(source->sinks.size()) : 0;
}

} // namespace lyne
