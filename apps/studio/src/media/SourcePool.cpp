#include "media/SourcePool.h"

#include "control/BroadcastGateway.h"
#include "control/BroadcastHub.h"

#include "data/Library.h"
#include "media/SrtReceiver.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QUrlQuery>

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
    m_clock.start();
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
    QList<Camera> all = m_cameraCache;
    for (const NetworkSource &network : m_network)
        all.append({ network.id, network.name });
    for (const BroadcastSource &phone : m_broadcast)
        all.append({ phone.id, phone.name });
    return all;
}

const SourcePool::BroadcastSource *SourcePool::broadcastSource(const QString &idOrKey) const
{
    for (const BroadcastSource &phone : m_broadcast) {
        if (phone.id == idOrKey || QStringLiteral("srtc:") + phone.id == idOrKey)
            return &phone;
    }
    return nullptr;
}

void SourcePool::setBroadcastSources(const QList<BroadcastSource> &sources)
{
    if (sources == m_broadcast)
        return;
    // Les téléphones retirés : leur relecture s'arrête.
    for (const BroadcastSource &old : std::as_const(m_broadcast)) {
        if (!sources.contains(old))
            close(QStringLiteral("srtc:") + old.id);
    }
    m_broadcast = sources;
    for (const BroadcastSource &phone : sources) {
        const QString key = QStringLiteral("srtc:") + phone.id;
        Source *source = m_sources.value(key);
        if (!source)
            source = open(key, QUrl(key));
        source->pinned = true;
    }
    if (!m_watch && !sources.isEmpty()) {
        m_watch = new QTimer(this);
        m_watch->setInterval(250);
        connect(m_watch, &QTimer::timeout, this, [this] {
            bool changed = false;
            for (auto it = m_sources.constBegin(); it != m_sources.constEnd(); ++it) {
                if (!it.value()->receiver)
                    continue;
                const bool shown = it.value()->receiver->visible();
                changed = changed || m_shown.value(it.key(), !shown) != shown;
                m_shown.insert(it.key(), shown);
            }
            if (changed) {
                ++m_revision;
                emit statesChanged();
            }
        });
    }
    if (m_watch && !sources.isEmpty())
        m_watch->start();
    m_cameraCacheValid = false;
    ++m_revision;
    emit camerasChanged();
    emit statesChanged();
}

QString SourcePool::sourceFor(const QString &id) const
{
    if (broadcastSource(id))
        return QStringLiteral("srtc:") + id;
    if (const NetworkSource *network = networkSource(id))
        return QStringLiteral("srt:%1").arg(network->port);
    return sourceOf(id);
}

// --- Téléphones en SRT ----------------------------------------------------------------------------------------

const SourcePool::NetworkSource *SourcePool::networkSource(const QString &idOrKey) const
{
    for (const NetworkSource &network : m_network) {
        if (network.id == idOrKey || QStringLiteral("srt:%1").arg(network.port) == idOrKey)
            return &network;
    }
    return nullptr;
}

bool SourcePool::srtAvailable() const
{
    return SrtReceiver::available();
}

void SourcePool::setLibrary(Library *library)
{
    m_library = library;
    if (!m_library || !m_library->isOpen())
        return;
    for (const QJsonValue &value : m_library->settingObject(QStringLiteral("sources.network")).value(QStringLiteral("sources")).toArray()) {
        const QJsonObject json = value.toObject();
        NetworkSource network { json.value(QStringLiteral("id")).toString(), json.value(QStringLiteral("name")).toString(),
                                json.value(QStringLiteral("port")).toInt(9000), json.value(QStringLiteral("latencyMs")).toInt(200),
                                json.value(QStringLiteral("passphrase")).toString() };
        if (network.id.isEmpty() || networkSource(network.id))
            continue;
        m_network.append(network);
        arm(network);
    }
    if (!m_network.isEmpty()) {
        m_cameraCacheValid = false;
        emit camerasChanged();
    }
}

void SourcePool::saveNetwork()
{
    if (!m_library || !m_library->isOpen())
        return;
    QJsonArray list;
    for (const NetworkSource &network : std::as_const(m_network)) {
        list.append(QJsonObject { { QStringLiteral("id"), network.id }, { QStringLiteral("name"), network.name },
                                  { QStringLiteral("port"), network.port }, { QStringLiteral("latencyMs"), network.latencyMs },
                                  { QStringLiteral("passphrase"), network.passphrase } });
    }
    m_library->setSettingObject(QStringLiteral("sources.network"), { { QStringLiteral("sources"), list } });
}

void SourcePool::arm(const NetworkSource &network)
{
    const QString key = QStringLiteral("srt:%1").arg(network.port);
    Source *source = m_sources.value(key);
    if (!source)
        source = open(key, QUrl(key));
    source->pinned = true;
    // Le passage « montrée » → « perdue » arrive avec le temps, sans changement d'état : on le surveille.
    if (!m_watch) {
        m_watch = new QTimer(this);
        m_watch->setInterval(250);
        connect(m_watch, &QTimer::timeout, this, [this] {
            bool changed = false;
            for (auto it = m_sources.constBegin(); it != m_sources.constEnd(); ++it) {
                if (!it.value()->receiver)
                    continue;
                const bool shown = it.value()->receiver->visible();
                changed = changed || m_shown.value(it.key(), !shown) != shown;
                m_shown.insert(it.key(), shown);
            }
            if (changed) {
                ++m_revision;
                emit statesChanged();
            }
        });
    }
    m_watch->start();
}

QVariantMap SourcePool::addSrtSource(const QString &name, int port, int latencyMs, const QString &passphrase)
{
    const auto refuse = [](const QString &message) { return QVariantMap { { QStringLiteral("ok"), false }, { QStringLiteral("message"), message } }; };
    if (!SrtReceiver::available())
        return refuse(tr("La réception SRT n'est pas dans cette construction de Lyne (tools/build-media-deps.sh)."));
    if (port < 1024 || port > 65535)
        return refuse(tr("Port invalide : choisissez entre 1024 et 65535 (9000 par exemple)."));
    if (networkSource(QStringLiteral("srt:%1").arg(port)))
        return refuse(tr("Un téléphone écoute déjà sur le port %1.").arg(port));
    if (!passphrase.isEmpty() && (passphrase.size() < 10 || passphrase.size() > 79))
        return refuse(tr("Le mot de passe SRT fait de 10 à 79 caractères (ou rien, sans chiffrement)."));
    NetworkSource network { QStringLiteral("srt-%1").arg(port), name.trimmed().isEmpty() ? tr("Téléphone") : name.trimmed(), port,
                            qBound(80, latencyMs, 2000), passphrase };
    m_network.append(network);
    arm(network);
    saveNetwork();
    m_cameraCacheValid = false;
    ++m_revision;
    emit camerasChanged();
    emit statesChanged();
    return { { QStringLiteral("ok"), true }, { QStringLiteral("id"), network.id },
             { QStringLiteral("message"), tr("« %1 » écoute sur le port %2 : réglez le téléphone sur l'adresse affichée.").arg(network.name).arg(port) } };
}

bool SourcePool::removeNetworkSource(const QString &id)
{
    for (qsizetype i = 0; i < m_network.size(); ++i) {
        if (m_network.at(i).id != id)
            continue;
        close(QStringLiteral("srt:%1").arg(m_network.at(i).port));
        m_network.removeAt(i);
        saveNetwork();
        m_cameraCacheValid = false;
        ++m_revision;
        emit camerasChanged();
        emit statesChanged();
        return true;
    }
    return false;
}

QString SourcePool::generatePassphrase() const
{
    // Lisible à recopier sur un téléphone : sans 0/O ni 1/l/I.
    static const QString alphabet = QStringLiteral("abcdefghjkmnpqrstuvwxyz23456789");
    QString passphrase;
    for (int i = 0; i < 16; ++i) {
        passphrase += alphabet.at(int(QRandomGenerator::system()->bounded(alphabet.size())));
        if (i == 7)
            passphrase += QLatin1Char('-');
    }
    return passphrase;
}

QString SourcePool::lanAddress() const
{
    // L'adresse du poste sur le réseau local : celle que le téléphone appelle.
    for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback() && address.isPrivateUse())
            return address.toString();
    }
    return QStringLiteral("(adresse du poste)");
}

QVariantList SourcePool::networkSources() const
{
    QVariantList list;
    const QString address = lanAddress();
    for (const NetworkSource &network : m_network) {
        const QString key = QStringLiteral("srt:%1").arg(network.port);
        const Source *source = m_sources.value(key);
        const SrtReceiver *receiver = source ? source->receiver : nullptr;
        list.append(QVariantMap {
            { QStringLiteral("id"), network.id }, { QStringLiteral("name"), network.name }, { QStringLiteral("port"), network.port },
            { QStringLiteral("latencyMs"), network.latencyMs }, { QStringLiteral("passphrase"), network.passphrase },
            { QStringLiteral("address"), QStringLiteral("srt://%1:%2").arg(address).arg(network.port) },
            { QStringLiteral("source"), key },
            { QStringLiteral("state"), receiver ? receiver->stateName() : QStringLiteral("stopped") },
            { QStringLiteral("label"), receiver ? receiver->stateLabel() : tr("Arrêtée") },
            { QStringLiteral("visible"), receiver && receiver->visible() },
            { QStringLiteral("frames"), receiver ? receiver->frames() : 0 },
            { QStringLiteral("decoder"), receiver ? receiver->decoder() : QString() } });
    }
    return list;
}

QVariantMap SourcePool::stateOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    if (!source || !source->receiver)
        return { { QStringLiteral("state"), QStringLiteral("live") }, { QStringLiteral("visible"), true } };
    return { { QStringLiteral("state"), source->receiver->stateName() }, { QStringLiteral("label"), source->receiver->stateLabel() },
             { QStringLiteral("visible"), source->receiver->visible() } };
}

QVariantList SourcePool::cameraList() const
{
    QVariantList list;
    for (const Camera &camera : availableCameras()) {
        list.append(QVariantMap { { QStringLiteral("id"), camera.id }, { QStringLiteral("name"), camera.name },
                                  { QStringLiteral("source"), sourceFor(camera.id) },
                                  { QStringLiteral("network"), networkSource(camera.id) != nullptr || broadcastSource(camera.id) != nullptr },
                                  { QStringLiteral("kind"), broadcastSource(camera.id) ? QStringLiteral("broadcast")
                                                                                         : (networkSource(camera.id) ? QStringLiteral("srt") : QStringLiteral("camera")) } });
    }
    return list;
}

QString SourcePool::cameraRefusal(const QString &id) const
{
    if (const BroadcastSource *phone = broadcastSource(id)) {
        const Source *source = m_sources.value(QStringLiteral("srtc:") + phone->id);
        if (!source || !source->receiver || !source->receiver->visible())
            return tr("« %1 » ne diffuse pas encore : sur le téléphone, ouvrez Lyne Broadcast et lancez la diffusion.").arg(phone->name);
        return {};
    }
    if (const NetworkSource *network = networkSource(id)) {
        if (!SrtReceiver::available())
            return tr("La réception SRT n'est pas dans cette construction de Lyne.");
        const Source *source = m_sources.value(QStringLiteral("srt:%1").arg(network->port));
        if (!source || !source->receiver || !source->receiver->visible())
            return tr("« %1 » n'envoie rien pour l'instant (%2).").arg(network->name, source && source->receiver ? source->receiver->stateLabel() : tr("arrêté"));
        return {};
    }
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
    if (url.scheme() == QLatin1String("srtc")) {
        // Un téléphone Lyne Broadcast : Lyne le relit à la passerelle (SRT en mode « caller »).
        if (const BroadcastSource *phone = broadcastSource(key)) {
            const QUrl read(phone->readUrl);
            SrtReceiver::Settings settings;
            settings.port = read.port(8890);
            if (read.host() == QLatin1String("0.0.0.0")) {
                // SRT direct : Lyne écoute, le téléphone appelle, sur le Wi-Fi (marge de retransmission comme Larix).
                settings.latencyMs = BroadcastHub::kSrtLatencyMs;
                settings.passphrase = phone->passphrase;
            } else {
                settings.latencyMs = BroadcastGateway::kReadLatencyMs;   // passerelle sur ce poste : pas de perte à rattraper
                settings.host = read.host();
                settings.streamId = QUrlQuery(read).queryItemValue(QStringLiteral("streamid"));
            }
            source->receiver = new SrtReceiver(settings, source->master, this);
            connect(source->receiver, &SrtReceiver::stateChanged, this, [this] {
                ++m_revision;
                emit statesChanged();
            });
        } else {
            source->error = tr("Ce téléphone Lyne Broadcast n'est plus appairé.");
        }
    } else if (url.scheme() == QLatin1String("srt")) {
        // Un téléphone : réception SRT sur son propre fil, vers la surface maîtresse.
        if (const NetworkSource *network = networkSource(key)) {
            source->receiver = new SrtReceiver({ network->port, network->latencyMs, network->passphrase }, source->master, this);
            connect(source->receiver, &SrtReceiver::stateChanged, this, [this] {
                ++m_revision;
                emit statesChanged();
            });
        } else {
            source->error = tr("Ce téléphone n'est pas configuré.");
        }
    } else if (url.scheme() == QLatin1String("camera")) {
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
    } else if (url.scheme() != QLatin1String("srt") && url.scheme() != QLatin1String("srtc")) {
        source->player = new QMediaPlayer(this);
    }
    source->release->setSingleShot(true);
    source->release->setInterval(kReleaseDelayMs);
    connect(source->release, &QTimer::timeout, this, [this, key] {
        const Source *current = m_sources.value(key);
        if (current && current->sinks.isEmpty() && !current->pinned)
            close(key);
    });
    // Connexion avec contexte : la distribution se fait sur le fil principal, même si le décodeur publie ailleurs.
    connect(source->master, &QVideoSink::videoFrameChanged, this, [this, key](const QVideoFrame &frame) {
        Source *current = m_sources.value(key);
        if (!current)
            return;
        current->last = frame;
        ++current->frames;
        current->lastFrameMs = m_clock.elapsed();
        for (const QPointer<QVideoSink> &sink : std::as_const(current->sinks)) {
            if (sink)
                sink->setVideoFrame(frame);
        }
    });
    source->openedMs = m_clock.elapsed();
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
    if (source->receiver)
        source->receiver->start();
    if (!source->player) {
        emit activeChanged();
        return source;
    }
    // Une sortie audio, coupée sauf pour la source à faire entendre (setAudible) : sans sortie audio, le moteur du
    // système reste en chargement.
    source->audio = new QAudioOutput(this);
    applyAudio(key, source);
    source->player->setAudioOutput(source->audio);
    connect(source->player, &QMediaPlayer::hasAudioChanged, this, [this] {
        ++m_revision;
        emit statesChanged();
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
    if (source->receiver) {
        source->receiver->stop();   // attend la fin de son fil : plus aucune image n'est envoyée ensuite
        delete source->receiver;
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

void SourcePool::applyAudio(const QString &key, Source *source) const
{
    if (!source->audio)
        return;
    const bool audible = !m_audibleKey.isEmpty() && key == m_audibleKey;
    source->audio->setVolume(float(audible ? m_audibleVolume : 0.0));
    source->audio->setMuted(!audible);
}

void SourcePool::setAudible(const QUrl &url, qreal volume)
{
    const QString key = url.isEmpty() ? QString() : url.toString();
    const qreal bounded = qBound(0.0, volume, 1.0);
    if (key == m_audibleKey && qFuzzyCompare(bounded + 1, m_audibleVolume + 1))
        return;
    if (key != m_audibleKey)
        qCInfo(lcSources) << "Son de l'incrustation :" << (key.isEmpty() ? QStringLiteral("aucun") : key);
    m_audibleKey = key;
    m_audibleVolume = bounded;
    for (auto it = m_sources.begin(); it != m_sources.end(); ++it)
        applyAudio(it.key(), it.value());
    ++m_revision;
    emit statesChanged();
}

bool SourcePool::isAudible(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    return source && source->audio && !source->audio->isMuted() && source->audio->volume() > 0 && url.toString() == m_audibleKey;
}

int SourcePool::audioOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    if (!source || !source->player)
        return -1;
    const QMediaPlayer::MediaStatus status = source->player->mediaStatus();
    if (status == QMediaPlayer::LoadingMedia || status == QMediaPlayer::NoMedia)
        return -1;
    return source->player->hasAudio() ? 1 : 0;
}

int SourcePool::deliveringOf(const QUrl &url) const
{
    const Source *source = m_sources.value(url.toString());
    if (!source)
        return -1;
    if (source->receiver)
        return source->receiver->visible() ? 1 : 0;
    const qint64 now = m_clock.elapsed();
    if (source->lastFrameMs > 0 && now - source->lastFrameMs < 1500)
        return 1;
    // Ouverte depuis peu : la première image peut encore venir.
    return now - source->openedMs < 2000 ? -1 : 0;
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
