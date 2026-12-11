#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVideoFrame>

class QAudioOutput;
class QMediaPlayer;
class QVideoSink;

namespace lyne {

// Lecteur du direct. Un seul décodage alimente toutes les vues (sortie
// publique, aperçu de régie, futur retour scène) : les images reçues sont
// redistribuées à chaque surface inscrite.
//
// Chaque média chargé reçoit un lecteur neuf (voir createPlayer).
//
// Limite connue (Phase 0) : la redistribution passe par le fil principal.
// Elle sera déplacée hors de ce fil une fois mesurée sur une machine de
// référence.
class MediaEngine : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)
    Q_PROPERTY(QString state READ stateName NOTIFY stateChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY stateChanged)
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY loadedChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool looping READ isLooping WRITE setLooping NOTIFY loopingChanged)
    // Point d'entrée (ms) : le média démarre là, et « Arrêt » y revient. 0 : le début du fichier.
    Q_PROPERTY(qint64 startPosition READ startPosition WRITE setStartPosition NOTIFY startPositionChanged)
    // Le clip est arrivé à sa fin (sans boucle) ; une nouvelle lecture le relance du début ou du point d'entrée.
    Q_PROPERTY(bool ended READ hasEnded NOTIFY endedChanged)
    Q_PROPERTY(bool seekable READ isSeekable NOTIFY loadedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString frameInfo READ frameInfo NOTIFY frameInfoChanged)

public:
    explicit MediaEngine(QObject *parent = nullptr);
    ~MediaEngine() override;

    QUrl source() const { return m_source; }
    QString sourceName() const;
    bool isLoaded() const { return m_loaded; }
    QString stateName() const;
    bool isPlaying() const;
    bool hasVideo() const;
    qint64 position() const;
    qint64 duration() const;
    qreal volume() const;
    bool isMuted() const;
    bool isLooping() const { return m_looping; }
    qint64 startPosition() const { return m_startPosition; }
    bool hasEnded() const { return m_ended; }
    bool isSeekable() const;
    QString error() const { return m_error; }
    QString frameInfo() const { return m_frameInfo; }
    qint64 framesDelivered() const { return m_framesDelivered; }

    void setVolume(qreal volume);
    void setMuted(bool muted);
    void setLooping(bool looping);
    void setStartPosition(qint64 positionMs);
    // Catégorie des lignes de journal : « média » pour le direct, « aperçu » pour le lecteur de la bibliothèque.
    void setLogCategory(const QString &category) { m_category = category; }
    // Lecteur esclave (une piste de séquence) : ni chargement, ni lecture, ni pause au journal ; les erreurs, si.
    void setQuiet(bool quiet) { m_quiet = quiet; }

    // Charge un média. En cas de fichier absent ou illisible, l'erreur est
    // publiée (propriété error + journal) et l'application continue.
    Q_INVOKABLE void load(const QUrl &source);
    Q_INVOKABLE void unload();
    Q_INVOKABLE bool play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(qint64 positionMs);

    // Inscription des surfaces d'affichage (VideoOutput.videoSink côté QML).
    Q_INVOKABLE void attachSink(QObject *sink);
    Q_INVOKABLE void detachSink(QObject *sink);

signals:
    void sourceChanged();
    void loadedChanged();
    void stateChanged();
    void positionChanged();
    void durationChanged();
    void volumeChanged();
    void mutedChanged();
    void loopingChanged();
    void startPositionChanged();
    void endedChanged();
    // Fin naturelle du clip, sans boucle : la régie applique ce qui est prévu (garder l'image, noir, suivant).
    void finished();
    void errorChanged();
    void frameInfoChanged();

private:
    void onFrame(const QVideoFrame &frame);
    void setError(const QString &error);
    void info(const QString &message) const;
    void resetFrameState();
    void createPlayer();
    void destroyPlayer();

    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio = nullptr;
    QVideoSink *m_masterSink = nullptr;
    QList<QPointer<QVideoSink>> m_sinks;
    QVideoFrame m_lastFrame;
    QUrl m_source;
    QString m_error;
    QString m_frameInfo;
    qint64 m_framesDelivered = 0;
    bool m_loaded = false;
    bool m_looping = false;
    qint64 m_startPosition = 0;
    QString m_category = QStringLiteral("média");
    bool m_quiet = false;
    bool m_startPending = false;
    bool m_ended = false;
    void setEnded(bool ended);
};

} // namespace lyne
