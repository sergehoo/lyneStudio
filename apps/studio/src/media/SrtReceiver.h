#pragma once

#include "media/SourceState.h"

#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>

#include <atomic>
#include <thread>

class QVideoSink;

namespace lyne {

// Reçoit un téléphone en SRT sur le réseau local : Lyne écoute sur un port, le téléphone (une appli comme Larix
// Broadcaster) s'y connecte et envoie sa caméra ou son écran. Tout se passe sur un fil à part : réception,
// démultiplexage MPEG-TS, décodage (matériel du Mac si possible, sinon logiciel), file anti-gigue. Les images partent
// vers un QVideoSink ; l'état (en attente, en direct, figée, perdue, reconnexion, erreur) est publié. Le fil principal
// n'attend jamais le réseau. Sans FFmpeg (construction sans tools/build-media-deps.sh), la réception est refusée en clair.
class SrtReceiver : public QObject
{
    Q_OBJECT

public:
    struct Settings {
        int port = 9000;
        int latencyMs = 200;     // marge de retransmission SRT ; plus haute sur un Wi-Fi chargé
        QString passphrase;      // chiffrement SRT (10 à 79 caractères) ; vide : sans chiffrement
        // Mode « caller » : Lyne va chercher le flux à cette adresse (la passerelle de Lyne Broadcast), avec ce streamid ;
        // vide : Lyne écoute et le téléphone appelle.
        QString host;
        QString streamId;
    };

    SrtReceiver(const Settings &settings, QVideoSink *sink, QObject *parent = nullptr);
    ~SrtReceiver() override;

    static bool available();             // FFmpeg avec SRT présent dans cette construction ?
    void start();
    void stop();

    // Lus depuis le fil principal (copie protégée).
    QString stateName() const;
    QString stateLabel() const;
    bool visible() const;                // les sorties montrent-elles encore la dernière image ?
    int frames() const;
    int dropped() const;
    QString decoder() const;             // « VideoToolbox » ou « logiciel »

signals:
    void stateChanged();

private:
    void run();
    void publish(const SourceState &state, int dropped);

    Settings m_settings;
    QPointer<QVideoSink> m_sink;
    std::thread m_thread;
    std::atomic<bool> m_stop { false };
    mutable QMutex m_mutex;
    SourceState m_state;
    int m_dropped = 0;
    QString m_decoder;
    QString m_lastName;
};

} // namespace lyne
