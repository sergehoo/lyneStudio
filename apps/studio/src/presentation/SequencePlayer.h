#pragma once

#include "content/Sequence.h"
#include "core/VariantListModel.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

namespace lyne {

class MediaEngine;

// Lecture d'une séquence de montage sur une horloge commune. Chaque clip vidéo ou son reçoit son propre lecteur
// (MediaEngine), asservi à l'horloge : démarré à l'instant du clip, au bon point du média, puis recalé s'il s'en
// écarte de plus de kResyncMs. Les couches visibles à l'instant courant sont publiées dans `layers`, de la piste
// du bas à celle du haut ; SequenceLayer.qml les dessine.
//
// Deux lecteurs existent dans l'application : celui du programme (ce que voient les sorties) et celui de
// l'aperçu (préparer une séquence sans la diffuser, sans son par défaut).
class SequencePlayer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)
    Q_PROPERTY(QString slideId READ slideId NOTIFY loadedChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY loadedChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY stateChanged)
    Q_PROPERTY(bool ended READ hasEnded NOTIFY stateChanged)
    Q_PROPERTY(bool looping READ isLooping WRITE setLooping NOTIFY stateChanged)
    Q_PROPERTY(QString endAction READ endAction NOTIFY loadedChanged)
    Q_PROPERTY(bool audible READ isAudible WRITE setAudible NOTIFY stateChanged)
    Q_PROPERTY(bool silenced READ isSilenced WRITE setSilenced NOTIFY stateChanged)
    Q_PROPERTY(lyne::VariantListModel *layers READ layers CONSTANT)
    Q_PROPERTY(int voiceRevision READ voiceRevision NOTIFY voicesChanged)
    Q_PROPERTY(QStringList missing READ missing NOTIFY loadedChanged)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY positionChanged)

public:
    static constexpr qint64 kResyncMs = 120;     // écart au-delà duquel un lecteur est recalé sur l'horloge
    static constexpr qint64 kPrerollMs = 900;    // un lecteur est préparé avant le début de son clip

    explicit SequencePlayer(QObject *parent = nullptr);
    ~SequencePlayer() override;

    void setLogCategory(const QString &category) { m_category = category; }

    bool isLoaded() const { return m_loaded; }
    QString slideId() const { return m_slideId; }
    qint64 position() const;
    qint64 duration() const { return m_duration; }
    bool isPlaying() const { return m_playing; }
    bool hasEnded() const { return m_ended; }
    bool isLooping() const { return m_looping; }
    void setLooping(bool looping);
    QString endAction() const { return m_sequence.endAction; }
    bool isAudible() const { return m_audible; }
    void setAudible(bool audible);
    bool isSilenced() const { return m_silenced; }
    void setSilenced(bool silenced);
    VariantListModel *layers() { return &m_layers; }
    int voiceRevision() const { return m_voiceRevision; }
    QStringList missing() const { return m_missing; }
    QVariantMap stats() const;
    const Sequence &sequence() const { return m_sequence; }

    // Charge la séquence d'une diapositive résolue (SlideResolver : layout « sequence »). `keepPosition` :
    // une retouche appliquée en cours de lecture garde l'instant et l'état de lecture.
    Q_INVOKABLE void load(const QVariantMap &resolvedSlide, bool keepPosition = false);
    Q_INVOKABLE void unload();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(qint64 positionMs);
    // Le lecteur qui alimente la vidéo d'un clip ; nullptr s'il n'est pas préparé.
    Q_INVOKABLE QObject *voice(const QString &clipId) const;

signals:
    void loadedChanged();
    void positionChanged();
    void stateChanged();
    void voicesChanged();
    // Fin naturelle de la séquence (sans boucle) : la régie applique sa règle de fin.
    void finished();

private:
    void tick();
    void update(bool seeking);
    void syncVoices(qint64 t, bool seeking);
    void releaseVoices();
    SequenceMediaInfo media(const QString &mediaId) const;
    void setPositionBase(qint64 positionMs);

    Sequence m_sequence;
    QHash<QString, SequenceMediaInfo> m_media;
    QString m_slideId;
    QString m_category = QStringLiteral("séquence");
    bool m_loaded = false;
    qint64 m_duration = 0;
    bool m_playing = false;
    bool m_ended = false;
    bool m_looping = false;
    bool m_audible = true;
    bool m_silenced = false;
    qint64 m_base = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
    VariantListModel m_layers;
    QHash<QString, QPointer<MediaEngine>> m_voices;
    QHash<QString, qint64> m_settleUntil;   // après un recalage, l'écart n'est mesuré qu'une fois le lecteur reparti
    QStringList m_missing;
    int m_voiceRevision = 0;
    // Mesures de synchronisation, depuis le dernier chargement.
    qint64 m_maxDrift = 0;
    int m_resyncs = 0;
    int m_driftSamples = 0;
};

}  // namespace lyne
