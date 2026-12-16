#pragma once

#include "core/CameraDirectory.h"

#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVideoFrame>

class QAudioOutput;
class QTimer;
class QCamera;
class QMediaCaptureSession;
class QMediaDevices;
class QMediaPlayer;
class QTimer;
class QVideoSink;

namespace lyne {

class Library;
class SrtReceiver;

// Les vidéos du direct autres que le média du programme (incrustations, PiP ; plus tard caméras et sources réseau) :
// un lecteur par fichier, partagé par toutes les surfaces qui l'affichent (moniteurs, sorties). Muet, en boucle. Le
// décodage se fait hors du fil principal (moteur multimédia du système) ; les images sont distribuées sur le fil
// principal, la même image à toutes les surfaces.
//
// Les caméras (« camera:<identifiant> ») passent par le même pool : une capture par caméra, partagée. L'accès aux
// caméras demande l'autorisation de macOS ; tant qu'elle n'est pas donnée, une caméra est refusée avec la raison.
class SourcePool : public QObject, public CameraDirectory
{
    Q_OBJECT
    Q_PROPERTY(int activeCount READ activeCount NOTIFY activeChanged)
    // Caméras proposées par le poste : [{ id, name, source }] ; « granted », « denied » ou « undetermined ».
    Q_PROPERTY(QVariantList cameras READ cameraList NOTIFY camerasChanged)
    Q_PROPERTY(QString cameraPermission READ cameraPermission NOTIFY camerasChanged)
    // Téléphones en SRT : Lyne écoute sur un port du réseau local, le téléphone (appli comme Larix Broadcaster) s'y
    // connecte. Gardés dans la bibliothèque ; leur écoute reste ouverte tant qu'ils sont configurés.
    // [{ id, name, port, latencyMs, passphrase, address, source, state, label, visible, frames, decoder }]
    Q_PROPERTY(QVariantList networkSources READ networkSources NOTIFY statesChanged)
    Q_PROPERTY(bool srtAvailable READ srtAvailable CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY statesChanged)
    // La seule source dont le son sort (une vidéo incrustée à l'antenne, son activé) ; vide : toutes muettes.
    Q_PROPERTY(QString audibleSource READ audibleSource NOTIFY statesChanged)

public:
    explicit SourcePool(QObject *parent = nullptr);
    ~SourcePool() override;

    // Une surface (VideoOutput.videoSink) affiche la vidéo « source ». Le premier abonné ouvre le lecteur ; quand le
    // dernier part, le lecteur s'arrête après un court délai (une vue recréée ne relance pas la vidéo).
    Q_INVOKABLE void attach(const QUrl &source, QObject *sink);
    Q_INVOKABLE void detach(const QUrl &source, QObject *sink);

    int activeCount() const { return int(m_sources.size()); }
    // Images reçues depuis l'ouverture (-1 : source fermée) ; message d'erreur du lecteur, en clair.
    Q_INVOKABLE int framesOf(const QUrl &source) const;
    // Son : la source à faire entendre (vide : aucune) et son volume ; toutes les autres restent muettes.
    void setAudible(const QUrl &source, qreal volume);
    QString audibleSource() const { return m_audibleKey; }
    Q_INVOKABLE bool isAudible(const QUrl &source) const;
    // La vidéo a-t-elle une piste son ? 1 oui, 0 non, -1 pas encore connu (pas ouverte, ou en chargement).
    Q_INVOKABLE int audioOf(const QUrl &source) const;
    Q_INVOKABLE QString errorOf(const QUrl &source) const;
    Q_INVOKABLE int sinksOf(const QUrl &source) const;

    QVariantList cameraList() const;
    QString cameraPermission() const;
    // Demande l'accès aux caméras (macOS affiche sa propre fenêtre) ; jamais appelé par l'autotest.
    Q_INVOKABLE void requestCameraPermission();
    QList<Camera> availableCameras() const override;
    QString cameraRefusal(const QString &id) const override;
    QString sourceFor(const QString &id) const override;

    void setLibrary(Library *library);
    // Téléphones Lyne Broadcast : relus à la passerelle (SRT, boucle locale), proposés comme des caméras (« lb-<id> »).
    struct BroadcastSource {
        QString id;
        QString name;
        QString readUrl;   // srt://127.0.0.1:<port>?streamid=read:<chemin> (passerelle) ; srt://0.0.0.0:<port> (écoute directe)
        QString passphrase;   // écoute directe : le mot de passe SRT du téléphone
        bool operator==(const BroadcastSource &other) const = default;
    };
    void setBroadcastSources(const QList<BroadcastSource> &sources);
    bool srtAvailable() const;
    QVariantList networkSources() const;
    int revision() const { return m_revision; }
    // Ajoute un téléphone : { ok, id, message }. Port libre (1024 à 65535), mot de passe vide ou de 10 à 79 caractères.
    Q_INVOKABLE QVariantMap addSrtSource(const QString &name, int port, int latencyMs, const QString &passphrase);
    Q_INVOKABLE bool removeNetworkSource(const QString &id);
    Q_INVOKABLE QString generatePassphrase() const;
    // État d'une source pour l'affichage : { state, label, visible } (une vidéo ou une caméra est toujours visible).
    Q_INVOKABLE QVariantMap stateOf(const QUrl &source) const;
    // Des images arrivent-elles ? 1 oui (dernière il y a moins de 1,5 s, ou téléphone visible), 0 non, -1 inconnu
    // (source pas ouverte : rien ne la regarde).
    int deliveringOf(const QUrl &source) const;

    static constexpr int kReleaseDelayMs = 1500;

signals:
    void activeChanged();
    void camerasChanged();
    void statesChanged();

private:
    struct Source {
        QMediaPlayer *player = nullptr;
        QAudioOutput *audio = nullptr;
        QCamera *camera = nullptr;                  // caméra : capture au lieu d'un lecteur
        SrtReceiver *receiver = nullptr;            // téléphone en SRT : réception au lieu d'un lecteur
        bool pinned = false;                        // écoute permanente (téléphone configuré) : jamais relâchée
        QMediaCaptureSession *capture = nullptr;
        QVideoSink *master = nullptr;
        QTimer *release = nullptr;
        QList<QPointer<QVideoSink>> sinks;
        QVideoFrame last;
        int frames = 0;
        qint64 lastFrameMs = 0;                     // horloge monotone : arrivée de la dernière image
        qint64 openedMs = 0;
        QString error;
    };

    Source *open(const QString &key, const QUrl &source);
    void watchCameras() const;
    void close(const QString &key);

    struct NetworkSource {
        QString id;
        QString name;
        int port = 9000;
        int latencyMs = 200;
        QString passphrase;
    };
    const NetworkSource *networkSource(const QString &idOrKey) const;
    void arm(const NetworkSource &source);
    void saveNetwork();
    QString lanAddress() const;

    QHash<QString, Source *> m_sources;
    QList<NetworkSource> m_network;
    QList<BroadcastSource> m_broadcast;
    QElapsedTimer m_clock;
    QString m_audibleKey;
    qreal m_audibleVolume = 1.0;
    void applyAudio(const QString &key, Source *source) const;
    const BroadcastSource *broadcastSource(const QString &idOrKey) const;
    Library *m_library = nullptr;
    int m_revision = 0;
    QTimer *m_watch = nullptr;                      // suit le passage « montrée » → « perdue » des téléphones
    QHash<QString, bool> m_shown;
    QMediaDevices *m_devices = nullptr;
    mutable QList<Camera> m_cameraCache;
    mutable bool m_cameraCacheValid = false;
};

} // namespace lyne
