#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>

#include "control/BroadcastHub.h"

namespace lyne {

// Passerelle vidéo de Lyne Broadcast : MediaMTX (MIT), lancé et configuré par Lyne (tools/fetch-mediamtx.sh l'installe).
// Les téléphones publient en WHIP sur le réseau local (port 8889, médias en UDP 8189), chacun avec son accès, limité à
// son chemin ; Lyne les relit en SRT, en boucle locale seulement (127.0.0.1:8890). RTSP, RTMP, HLS et l'API sont
// coupés. La configuration est réécrite à chaque appairage ou retrait ; MediaMTX la relit de lui-même.
class BroadcastGateway : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(bool running READ isRunning NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

public:
    // Marge SRT de la relecture par Lyne (même poste) ; voir theRegieDelayIsMeasured.
    static constexpr int kReadLatencyMs = 40;

    struct Ports {
        int webrtc = 8889;
        int iceUdp = 8189;
        int srt = 8890;
    };

    BroadcastGateway(const QString &workDirectory, QObject *parent = nullptr);
    ~BroadcastGateway() override;

    static QString defaultBinary();
    void setBinary(const QString &binary) { m_binary = binary; }
    void setPorts(const Ports &ports) { m_ports = ports; }
    // Clé et certificat (PEM) du WHIP en https : ceux de Lyne Broadcast, que le téléphone épingle. Sans eux, pas de départ.
    void setTls(const QString &certificate, const QString &privateKey)
    {
        m_certificate = certificate;
        m_privateKey = privateKey;
    }
    Ports ports() const { return m_ports; }

    bool isAvailable() const;
    bool isRunning() const { return m_process.state() == QProcess::Running; }
    qint64 processId() const { return m_process.processId(); }
    QString errorText() const { return m_error; }

    // Démarre (ou met à jour) la passerelle pour ces téléphones ; sans téléphone, l'arrête.
    bool apply(const QList<BroadcastHub::Phone> &phones);
    void stop();

    // Configuration MediaMTX pour ces téléphones (pure, essayée).
    QByteArray configuration(const QList<BroadcastHub::Phone> &phones) const;
    // Où ce téléphone publie, vu du téléphone : { protocol, whip_url, ice_servers }.
    QJsonObject ingestFor(const QString &phoneId, const QString &lanAddress) const;
    // Où Lyne relit ce téléphone (SRT, boucle locale).
    QString readUrl(const QString &phoneId) const;

signals:
    void stateChanged();

private:
    QString m_directory;
    QString m_binary;
    Ports m_ports;
    QString m_certificate;
    QString m_privateKey;
    QProcess m_process;
    QString m_error;
    QByteArray m_written;
    bool m_stopping = false;
    QString m_lastOutput;
    // Une passerelle restée d'une session de Lyne arrêtée brutalement garde ses ports : on la retrouve par son fichier
    // de processus et on l'arrête, seulement si c'est bien notre MediaMTX.
    QString pidPath() const;
    void stopLeftover();
};

} // namespace lyne
