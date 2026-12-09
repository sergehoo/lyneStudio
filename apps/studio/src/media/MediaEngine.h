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
    QString error() const { return m_error; }
    QString frameInfo() const { return m_frameInfo; }
    qint64 framesDelivered() const { return m_framesDelivered; }

    void setVolume(qreal volume);
    void setMuted(bool muted);
    void setLooping(bool looping);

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
    void errorChanged();
    void frameInfoChanged();

private:
    void onFrame(const QVideoFrame &frame);
    void setError(const QString &error);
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
};

} // namespace lyne
