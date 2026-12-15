#pragma once

#include "core/CameraDirectory.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVideoFrame>

class QAudioOutput;
class QCamera;
class QMediaCaptureSession;
class QMediaDevices;
class QMediaPlayer;
class QTimer;
class QVideoSink;

namespace lyne {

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
    Q_INVOKABLE QString errorOf(const QUrl &source) const;
    Q_INVOKABLE int sinksOf(const QUrl &source) const;

    QVariantList cameraList() const;
    QString cameraPermission() const;
    // Demande l'accès aux caméras (macOS affiche sa propre fenêtre) ; jamais appelé par l'autotest.
    Q_INVOKABLE void requestCameraPermission();
    QList<Camera> availableCameras() const override;
    QString cameraRefusal(const QString &id) const override;

    static constexpr int kReleaseDelayMs = 1500;

signals:
    void activeChanged();
    void camerasChanged();

private:
    struct Source {
        QMediaPlayer *player = nullptr;
        QAudioOutput *audio = nullptr;
        QCamera *camera = nullptr;                  // caméra : capture au lieu d'un lecteur
        QMediaCaptureSession *capture = nullptr;
        QVideoSink *master = nullptr;
        QTimer *release = nullptr;
        QList<QPointer<QVideoSink>> sinks;
        QVideoFrame last;
        int frames = 0;
        QString error;
    };

    Source *open(const QString &key, const QUrl &source);
    void watchCameras() const;
    void close(const QString &key);

    QHash<QString, Source *> m_sources;
    QMediaDevices *m_devices = nullptr;
    mutable QList<Camera> m_cameraCache;
    mutable bool m_cameraCacheValid = false;
};

} // namespace lyne
