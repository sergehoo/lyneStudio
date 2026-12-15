#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVideoFrame>

class QAudioOutput;
class QMediaPlayer;
class QTimer;
class QVideoSink;

namespace lyne {

// Les vidéos du direct autres que le média du programme (incrustations, PiP ; plus tard caméras et sources réseau) :
// un lecteur par fichier, partagé par toutes les surfaces qui l'affichent (moniteurs, sorties). Muet, en boucle. Le
// décodage se fait hors du fil principal (moteur multimédia du système) ; les images sont distribuées sur le fil
// principal, la même image à toutes les surfaces.
class SourcePool : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int activeCount READ activeCount NOTIFY activeChanged)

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

    static constexpr int kReleaseDelayMs = 1500;

signals:
    void activeChanged();

private:
    struct Source {
        QMediaPlayer *player = nullptr;
        QAudioOutput *audio = nullptr;
        QVideoSink *master = nullptr;
        QTimer *release = nullptr;
        QList<QPointer<QVideoSink>> sinks;
        QVideoFrame last;
        int frames = 0;
        QString error;
    };

    Source *open(const QString &key, const QUrl &source);
    void close(const QString &key);

    QHash<QString, Source *> m_sources;
};

} // namespace lyne
