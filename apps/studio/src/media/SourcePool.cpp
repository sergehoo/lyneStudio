#include "media/SourcePool.h"

#include <QAudioOutput>
#include <QCamera>
#include <QCameraDevice>
#include <QCoreApplication>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QPermissions>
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

void SourcePool::watchCameras() const
{
    // L'annuaire des caméras du système ne s'éveille qu'à la première question (espace Régie, incrustation) : le
    // suivre en permanence coûte au fil principal. Ensuite, une caméra branchée, débranchée, un iPhone qui s'approche :
    // la liste suit.
    if (m_devices)
        return;
    auto *self = const_cast<SourcePool *>(this);
    self->m_devices = new QMediaDevices(self);
    connect(m_devices, &QMediaDevices::videoInputsChanged, self, [self] {
        self->m_cameraCache.clear();
        self->m_cameraCacheValid = false;
        emit self->camerasChanged();
    });
}

QString SourcePool::cameraPermission() const
{
    if (!qApp)
        return QStringLiteral("undetermined");
    switch (qApp->checkPermission(QCameraPermission {})) {
    case Qt::PermissionStatus::Granted: return QStringLiteral("granted");
    case Qt::PermissionStatus::Denied: return QStringLiteral("denied");
    case Qt::PermissionStatus::Undetermined: break;
    }
    return QStringLiteral("undetermined");
}

void SourcePool::requestCameraPermission()
{
    if (!qApp)
        return;
    qApp->requestPermission(QCameraPermission {}, this, [this](const QPermission &) { emit camerasChanged(); });
}

QList<CameraDirectory::Camera> SourcePool::availableCameras() const
{
    // Demander la liste au système est lent : elle est gardée jusqu'au prochain changement d'appareils.
    watchCameras();
    if (!m_cameraCacheValid) {
        m_cameraCache.clear();
        for (const QCameraDevice &device : QMediaDevices::videoInputs())
            m_cameraCache.append({ QString::fromUtf8(device.id()), device.description() });
        m_cameraCacheValid = true;
    }
    return m_cameraCache;
}

QVariantList SourcePool::cameraList() const
{
    QVariantList list;
    for (const Camera &camera : availableCameras()) {
        list.append(QVariantMap { { QStringLiteral("id"), camera.id }, { QStringLiteral("name"), camera.name },
                                  { QStringLiteral("source"), sourceOf(camera.id) } });
    }
    return list;
}

QString SourcePool::cameraRefusal(const QString &id) const
{
    bool present = false;
    for (const Camera &camera : availableCameras())
        present = present || camera.id == id;
    if (!present)
        return tr("Cette caméra n'est plus proposée par le poste (débranchée, ou iPhone trop loin).");
    const QString permission = cameraPermission();
    if (permission == QLatin1String("denied"))
        return tr("Accès aux caméras refusé : autorisez Lyne Studio dans Réglages Système › Confidentialité et sécurité › Caméra.");
    if (permission != QLatin1String("granted"))
        return tr("Accès aux caméras pas encore autorisé : « Autoriser les caméras » dans l'espace Régie.");
    return {};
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
    source->master = new QVideoSink(this);
    source->release = new QTimer(this);
    if (url.scheme() == QLatin1String("camera")) {
        // Une caméra : capture partagée, sans son. Refusée en clair si elle est absente ou non autorisée.
        const QString id = url.path();
        source->error = cameraRefusal(id);
        if (source->error.isEmpty()) {
            for (const QCameraDevice &device : QMediaDevices::videoInputs()) {
                if (QString::fromUtf8(device.id()) == id) {
                    source->camera = new QCamera(device, this);
                    break;
                }
            }
        }
    } else {
        source->player = new QMediaPlayer(this);
    }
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
    m_sources.insert(key, source);
    if (source->camera) {
        source->capture = new QMediaCaptureSession(this);
        source->capture->setCamera(source->camera);
        source->capture->setVideoSink(source->master);
        connect(source->camera, &QCamera::errorOccurred, this, [this, key](QCamera::Error, const QString &text) {
            if (Source *current = m_sources.value(key)) {
                current->error = text;
                qCWarning(lcSources) << "Caméra" << key << ":" << text;
            }
        });
        source->camera->start();
    }
    if (!source->player) {
        emit activeChanged();
        return source;
    }
    // Une sortie audio coupée : sans elle, le moteur du système reste en chargement ; l'incrustation reste muette.
    source->audio = new QAudioOutput(this);
    source->audio->setMuted(true);
    source->player->setAudioOutput(source->audio);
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
    emit activeChanged();
    return source;
}

void SourcePool::close(const QString &key)
{
    Source *source = m_sources.take(key);
    if (!source)
        return;
    if (source->player) {
        source->player->stop();
        source->player->setVideoSink(nullptr);
        source->player->deleteLater();
        source->audio->deleteLater();
    }
    if (source->camera) {
        source->camera->stop();
        source->capture->setVideoSink(nullptr);
        source->capture->deleteLater();
        source->camera->deleteLater();
    }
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
