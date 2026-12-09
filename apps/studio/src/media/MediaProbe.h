#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QUrl>

class QAudioDecoder;
class QMediaPlayer;
class QVideoFrame;
class QVideoSink;

namespace lyne {

struct MediaProbeResult {
    bool ok = false;
    QString kind;        // "video", "audio", "image" ou vide si indéterminé
    QString error;       // message lisible quand ok == false
    QString path;
    QString container;
    QString videoCodec;
    QString audioCodec;
    QSize resolution;
    double frameRate = 0.0;
    qint64 durationMs = 0;
    bool hasVideo = false;
    bool hasAudio = false;
    int framesDecoded = 0;
    qint64 firstFrameMs = -1;  // délai entre la demande et la première image
    QString frameStorage;      // où vivent les images décodées (GPU ou mémoire)
    QString pixelFormat;
    int audioSampleRate = 0;
    int audioChannels = 0;

    // Décodage matériel disponible sur ce poste pour ce codec vidéo :
    // -1 inconnu, 0 non, 1 oui. Dit ce que le système sait faire, pas ce que
    // la lecture en cours utilise effectivement.
    int hardwareDecode = -1;

    QJsonObject toJson() const;
    QString summary() const;
};

// Test de décodage réel d'un fichier : on n'annonce un média « lisible »
// qu'après avoir obtenu des images (vidéo), un tampon audio (audio seul) ou
// une image décodée. Silencieux : aucune sortie audio n'est branchée.
class MediaProbe : public QObject
{
    Q_OBJECT

public:
    explicit MediaProbe(QObject *parent = nullptr);
    ~MediaProbe() override;

    void start(const QUrl &source, int timeoutMs = 8000);
    bool isRunning() const { return m_running; }

    // Variante bloquante (boucle d'événements locale) pour les autotests.
    static MediaProbeResult probeBlocking(const QUrl &source, int timeoutMs = 8000);

signals:
    void finished(const lyne::MediaProbeResult &result);

private:
    void probeImage(const QString &path);
    void probeMedia(const QUrl &source);
    void onMediaLoaded();
    void onVideoFrame(const QVideoFrame &frame);
    void startAudioDecodeCheck(const QUrl &source);
    void collectMetadata();
    QString unsupportedMessage() const;
    void finish(bool ok, const QString &error = {});
    void releaseObjects();

    MediaProbeResult m_result;
    QUrl m_source;
    QString m_mimeName;
    QMediaPlayer *m_player = nullptr;
    QVideoSink *m_sink = nullptr;
    QAudioDecoder *m_audioDecoder = nullptr;
    QTimer m_timeout;
    QElapsedTimer m_clock;
    bool m_running = false;
    bool m_loaded = false;
};

} // namespace lyne

Q_DECLARE_METATYPE(lyne::MediaProbeResult)
