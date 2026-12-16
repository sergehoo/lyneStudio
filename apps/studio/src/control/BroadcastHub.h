#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSslConfiguration>
#include <QTimer>
#include <QVariantList>

#include <functional>

class QWebSocket;
class QWebSocketServer;

namespace lyne {

class Library;

// Lyne Broadcast côté régie (docs/broadcast/protocole-appairage.md) : appairage des téléphones par QR, puis canal de
// contrôle (tally envoyé, télémétrie reçue, ordres). Écoute en WSS sur le réseau local avec sa propre clé, créée au
// premier usage par l'openssl du système : le QR, scanné dans la salle, en porte l'empreinte et l'application
// l'épingle (option B de la décision 0001 : client natif qui épingle la clé du poste ; aucune liaison en clair).
// Indépendant des télécommandes Lyne Remote.
class BroadcastHub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool listening READ isListening NOTIFY stateChanged)
    Q_PROPERTY(int port READ port NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    // QR en cours : { link, slotLabel, secondsLeft } ; vide sans invitation.
    Q_PROPERTY(QVariantMap invite READ invite NOTIFY inviteChanged)
    // Téléphones appairés : [{ id, sourceId, name, model, connected, battery, charging, thermal, state, bitrateKbps,
    // fps, packetLoss, tally }]
    Q_PROPERTY(QVariantList phones READ phones NOTIFY phonesChanged)

public:
    static constexpr quint16 kDefaultPort = 9443;
    static constexpr int kInviteSeconds = 600;
    static constexpr int kMaxPhones = 16;

    explicit BroadcastHub(Library *library, QObject *parent = nullptr);
    ~BroadcastHub() override;

    // Ouvre l'écoute (port 0 : port libre, pour les essais ; loopback : boucle locale seulement, pour les essais).
    bool start(quint16 port = kDefaultPort, bool loopbackOnly = false);
    // Port ouvert par createInvite (9443 ; 0 : un port libre, pour l'autotest).
    void setPreferredPort(quint16 port) { m_preferredPort = port; }
    void stop();
    bool isListening() const;
    int port() const;
    QString errorText() const { return m_error; }
    QByteArray fingerprint() const { return m_fingerprint; }   // SHA-256 du certificat (octets)

    // Nouveau QR pour une caméra (ouvre l'écoute si besoin) : { ok, link, message }. Un seul QR à la fois ; il ne sert
    // qu'une fois et expire au bout de 10 minutes.
    Q_INVOKABLE QVariantMap createInvite(const QString &slotLabel);
    Q_INVOKABLE void cancelInvite();
    QVariantMap invite() const;
    QVariantList phones() const;
    Q_INVOKABLE bool removePhone(const QString &phoneId);
    // Ordre à un téléphone relié : « start » ou « stop » (diffusion lancée ou arrêtée à distance).
    Q_INVOKABLE bool sendCommand(const QString &phoneId, const QString &action);

    // L'identifiant de la source d'un téléphone dans l'annuaire des caméras (« lb-<id> »).
    static QString sourceIdOf(const QString &phoneId) { return QStringLiteral("lb-") + phoneId; }
    // État d'antenne d'une source (« program », « preview », « off ») : donné par la régie ; refreshTally l'envoie
    // aux téléphones dont il a changé.
    void setTallySource(std::function<QString(const QString &sourceId)> source) { m_tallySource = std::move(source); }
    Q_INVOKABLE void refreshTally();
    // Où publier (passerelle WHIP) : { protocol, whip_url, ice_servers } pour un chemin et ses accès.
    void setIngestProvider(std::function<QJsonObject(const QString &path)> provider) { m_ingest = std::move(provider); }
    // Horloge (essais).
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }

    static constexpr int kSrtFirstPort = 9100;   // ports SRT des téléphones Lyne Broadcast : 9100 à 9199
    static constexpr int kSrtLatencyMs = 200;    // marge de retransmission sur le Wi-Fi (comme un téléphone Larix)

    struct Phone {
        QString id;
        QString name;
        QString tokenHash;      // SHA-256 du jeton de contrôle (le jeton lui-même n'est gardé nulle part)
        QString publishUser;    // accès à la passerelle, propres à ce téléphone
        QString publishPass;
        // SRT direct (le téléphone le sait : Android) : port et mot de passe propres, la régie écoute comme pour Larix.
        QString transport = QStringLiteral("whip");   // srt | whip
        int srtPort = 0;
        QString srtPassphrase;
        QJsonObject device;
        QJsonObject telemetry;
        QDateTime pairedAt;
    };
    QList<Phone> pairedPhones() const { return m_phones; }

signals:
    void stateChanged();
    void inviteChanged();
    void phonesChanged();
    void pairingsChanged();
    void phoneLogged(const QString &phoneName, const QString &text);   // une étape ou une erreur envoyée par un téléphone   // un téléphone appairé ou retiré (la passerelle se met à jour)

private:
    bool ensureIdentity();
public:
    // La clé et le certificat de Lyne Broadcast (créés au besoin) : la passerelle vidéo s'en sert aussi, si bien que le
    // téléphone vérifie la même empreinte (celle du QR) pour publier.
    bool tlsFiles(QString *certificate, QString *privateKey);
private:
    void onNewConnection();
    void onMessage(QWebSocket *socket, const QString &text);
    void pair(QWebSocket *socket, const QJsonObject &message);
    void hello(QWebSocket *socket, const QJsonObject &message);
    void refuse(QWebSocket *socket, int code, const QString &reason);
    void send(QWebSocket *socket, const QJsonObject &message);
    QJsonObject accessFor(const Phone &phone) const;
    Phone *phone(const QString &id);
    void load();
    void save() const;
    QDateTime now() const { return m_clock ? m_clock() : QDateTime::currentDateTimeUtc(); }
public:
    static QString lanAddress();   // l'adresse du poste sur le réseau local (celle du QR)
private:

    Library *m_library = nullptr;
    quint16 m_preferredPort = kDefaultPort;
    QWebSocketServer *m_server = nullptr;
    QSslConfiguration m_ssl;
    QByteArray m_fingerprint;
    QString m_error;
    QString m_inviteToken;
    QString m_inviteLabel;
    QDateTime m_inviteExpires;
    QTimer m_inviteTick;
    QList<Phone> m_phones;
    QHash<QString, QPair<qint64, int>> m_logBudget;   // par téléphone : minute en cours, messages reçus
    QHash<QWebSocket *, QString> m_sockets;          // socket → téléphone (vide tant qu'il ne s'est pas présenté)
    QHash<QString, QString> m_tallySent;            // téléphone → dernier état envoyé
    std::function<QString(const QString &)> m_tallySource;
    std::function<QJsonObject(const QString &)> m_ingest;
    std::function<QDateTime()> m_clock;
};

} // namespace lyne
