#pragma once

#include "control/TlsIdentity.h"
#include "core/RateLimiter.h"
#include "data/RemoteDevices.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class QWebSocket;
class QWebSocketServer;

namespace lyne {

class Library;
class LiveSession;
class MediaEngine;
class AirStatus;
class RemoteHttpServer;

// Serveur de contrôle local des télécommandes Lyne Remote — protocole 2
// (docs/protocole-controle-local.md). Il ne dépend d'aucun service cloud et
// n'est jamais sur le chemin de la projection.
//
// Transport :
//  - « ce poste » : boucle locale uniquement, pour le navigateur du poste et
//    les essais ; rien ne circule sur le réseau ;
//  - « réseau local » : WSS et HTTPS avec l'identité TLS du poste, vérifiée
//    par une vraie poignée de main avant d'accepter quiconque. Sans identité
//    valide, ce mode est indisponible : il n'existe AUCUN repli en clair.
//
// Autorisation :
//  - jumelage par secret à usage unique (QR code) ou code court de secours,
//    puis approbation explicite de l'opérateur, qui attribue des capacités ;
//  - chaque appareil a sa clé ECDSA P-256 ; seule sa clé publique est gardée,
//    dans la base du poste, jusqu'à révocation ;
//  - à chaque connexion, l'appareil signe un défi à usage unique : aucun
//    jeton réutilisable n'existe, ni en mémoire ni sur le disque.
//
// Commandes : identifiées, ordonnées, idempotentes ; « accepted » à la mise en
// file, « applied » seulement après application réelle ; une capacité est
// exigée pour chacune ; tout est consigné au journal de contrôle, sans secret.
class LocalControlServer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool listening READ isListening NOTIFY listeningChanged)
    Q_PROPERTY(int port READ port NOTIFY listeningChanged)
    Q_PROPERTY(bool lanEnabled READ isLanEnabled NOTIFY listeningChanged)
    Q_PROPERTY(bool secure READ isSecure NOTIFY listeningChanged)
    Q_PROPERTY(QString address READ address NOTIFY listeningChanged)
    Q_PROPERTY(QString hostAddress READ hostAddress NOTIFY listeningChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY listeningChanged)
    Q_PROPERTY(bool remoteAvailable READ isRemoteAvailable NOTIFY listeningChanged)
    Q_PROPERTY(QString remoteUrl READ remoteUrl NOTIFY listeningChanged)
    Q_PROPERTY(QString remoteStatus READ remoteStatus NOTIFY listeningChanged)
    Q_PROPERTY(bool cryptoAvailable READ isCryptoAvailable CONSTANT)
    Q_PROPERTY(bool lanAvailable READ isLanAvailable NOTIFY tlsChanged)
    Q_PROPERTY(QString lanUnavailableReason READ lanUnavailableReason NOTIFY tlsChanged)
    Q_PROPERTY(QVariantMap tlsStatus READ tlsStatus NOTIFY tlsChanged)
    Q_PROPERTY(QString pairingUrl READ pairingUrl NOTIFY pairingChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY pairingChanged)
    Q_PROPERTY(int pairingSecondsLeft READ pairingSecondsLeft NOTIFY pairingTick)
    Q_PROPERTY(QVariantList pendingRequests READ pendingRequests NOTIFY sessionsChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(int deviceCount READ deviceCount NOTIFY devicesChanged)
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionsChanged)
    Q_PROPERTY(QString lastCommand READ lastCommand NOTIFY lastCommandChanged)

public:
    static constexpr int kProtocolVersion = 2;
    static constexpr quint16 kDefaultPort = 48620;
    static constexpr int kPairingValiditySeconds = 120;
    static constexpr int kApprovalTimeoutSeconds = 60;
    static constexpr int kMaxPairingAttempts = 5;
    static constexpr int kMaxMessageBytes = 16 * 1024;
    static constexpr int kNonceValiditySeconds = 60;
    static constexpr int kClockToleranceSeconds = 600;
    static constexpr int kCommandMaxAgeMs = 5000;
    static constexpr int kIdempotencyMemory = 256;
    static constexpr int kMaxClients = 32;
    static constexpr int kMaxClientsPerAddress = 8;

    LocalControlServer(LiveSession *live, Library *library, QObject *parent = nullptr);
    ~LocalControlServer() override;

    void setMediaEngine(MediaEngine *media);
    // État d'antenne : la télécommande n'annonce « en direct » que si la sortie de l'Assemblée affiche réellement.
    void setAirStatus(AirStatus *air);
    // Serveur des fichiers de Lyne Remote (facultatif) : démarré et arrêté
    // avec le serveur de contrôle, sur le port suivant.
    void setHttpServer(RemoteHttpServer *http);

    // port == 0 : port libre choisi par le système (essais). lan == true exige
    // une identité TLS valide ; à défaut le démarrage échoue, sans repli.
    Q_INVOKABLE bool start(int port = kDefaultPort, bool lan = false);
    Q_INVOKABLE void stop();

    // --- Identité TLS du poste ------------------------------------------------------
    // Vérifie puis retient les chemins du certificat et de la clé, et le nom du
    // poste. Renvoie { ok, error, warnings }. La clé n'est ni copiée ni lue ailleurs.
    Q_INVOKABLE QVariantMap setTlsFiles(const QString &certificatePath, const QString &keyPath, const QString &hostName);
    Q_INVOKABLE void clearTls();
    QVariantMap tlsStatus() const;
    bool isLanAvailable() const;
    QString lanUnavailableReason() const;
    bool isCryptoAvailable() const;

    // --- Jumelage ----------------------------------------------------------------------
    Q_INVOKABLE void renewPairing();
    // Décision de l'opérateur. Rôles : operator, assistant, viewer.
    Q_INVOKABLE bool approve(const QString &pairingId, const QString &role);
    Q_INVOKABLE void refuse(const QString &pairingId);

    // --- Appareils jumelés ----------------------------------------------------------------
    Q_INVOKABLE bool renameDevice(const QString &deviceId, const QString &name);
    Q_INVOKABLE bool setDeviceRole(const QString &deviceId, const QString &role);
    Q_INVOKABLE bool setDeviceScope(const QString &deviceId, const QString &scope, bool granted);
    Q_INVOKABLE bool revokeDevice(const QString &deviceId);
    Q_INVOKABLE int revokeAllDevices();
    // Ferme les sessions ouvertes sans retirer les autorisations.
    Q_INVOKABLE void closeAllSessions();
    Q_INVOKABLE int purgeRevokedDevices();

    bool isListening() const;
    int port() const;
    bool isLanEnabled() const { return m_lan; }
    bool isSecure() const { return m_lan && isListening(); }
    QString address() const;
    QString hostAddress() const;
    QString errorText() const { return m_errorText; }
    bool isRemoteAvailable() const;
    QString remoteUrl() const;
    QString remoteStatus() const;
    QString pairingUrl() const;
    QString pairingCode() const { return m_pairing.code; }
    int pairingSecondsLeft() const;
    QVariantList pendingRequests() const;
    QVariantList devices() const;
    int deviceCount() const;
    int sessionCount() const;
    QString lastCommand() const { return m_lastCommand; }
    QString installationId() const { return m_installationId; }
    qint64 stateRevision() const { return m_stateRevision; }
    RemoteDeviceStore &store() { return m_store; }

    // --- Rôles et capacités -----------------------------------------------------------------
    Q_INVOKABLE static QString roleLabel(const QString &role);
    Q_INVOKABLE static QString scopeLabel(const QString &scope);
    Q_INVOKABLE static QStringList allScopes();
    Q_INVOKABLE static QStringList defaultScopes(const QString &role);
    // Capacité exigée par une commande, ou chaîne vide si la commande est inconnue.
    static QString requiredScope(const QString &command);

    // --- Réservé aux essais ---------------------------------------------------------------------
    // Autorité de test admise par l'essai de poignée de main au démarrage.
    void setAdditionalTrustAnchors(const QList<QSslCertificate> &anchors) { m_extraAnchors = anchors; }
    void setApprovalTimeout(int seconds) { m_approvalTimeoutSeconds = qMax(1, seconds); }
    void setNonceValidity(int seconds) { m_nonceValiditySeconds = qMax(1, seconds); }
    // File de commandes suspendue : elles restent « accepted » sans être appliquées.
    void setQueuePaused(bool paused);
    QString pairingSecretForTests() const { return m_pairing.secret; }
    QString pairingIdForTests() const { return m_pairing.id; }

signals:
    void listeningChanged();
    void tlsChanged();
    void pairingChanged();
    void pairingTick();
    void sessionsChanged();
    void devicesChanged();
    void lastCommandChanged();
    // Un appareil a présenté un secret ou un code valide et attend la décision de l'opérateur.
    void approvalRequested(const QString &pairingId, const QString &name, const QString &platform, const QString &address);

private:
    struct Client {
        QString connectionId;
        QString address;
        QByteArray nonce;
        QDateTime nonceIssuedAt;
        bool nonceUsed = false;
        // Jumelage en attente d'approbation
        QString pairingId;
        QString requestedName;
        QString requestedPlatform;
        QByteArray requestedKey;
        QDateTime requestedAt;
        // Session
        bool authenticated = false;
        QString deviceId;
        QString sessionId;
        QString name;
        QString role;
        QStringList scopes;
        qint64 lastSequence = 0;
        QDateTime since;
    };

    struct ActivePairing {
        QString id;
        QString secret;  // en mémoire uniquement, le temps d'afficher le QR code
        QString code;    // idem pour le code court
        QDateTime expiresAt;
    };

    struct QueuedCommand {
        QWebSocket *socket = nullptr;
        QString deviceId;
        QString commandId;
        QString idempotencyKey;
        QString command;
        QJsonObject arguments;
        bool hasExpectedRevision = false;
        qint64 expectedRevision = 0;
        qint64 sequence = 0;
    };

    void onNewConnection();
    void onTextMessage(QWebSocket *socket, const QString &text);
    void onDisconnected(QWebSocket *socket);
    void handlePairRequest(QWebSocket *socket, const QJsonObject &message);
    void handleAuth(QWebSocket *socket, const QJsonObject &message);
    void handleCommand(QWebSocket *socket, const QJsonObject &message);
    void processQueue();
    void auditDropped(const QueuedCommand &queued, const QString &reason);
    QJsonObject applyCommand(const QueuedCommand &queued);
    bool executeCommand(const QString &name, const QJsonObject &arguments, QString *errorCode, QString *errorMessage);
    void rememberResult(const QString &deviceId, const QString &idempotencyKey, const QJsonObject &result);
    void openSession(QWebSocket *socket, const PairedDevice &device, const QString &messageType);
    void closeClient(QWebSocket *socket, const QString &reason, const QJsonObject &lastMessage = {});
    void closeDeviceSessions(const QString &deviceId, const QString &reason);
    void pairingFailed(QWebSocket *socket, bool countAttempt);
    void expirePendingRequests();
    QWebSocket *socketForPairing(const QString &pairingId) const;
    bool isAllowedOrigin(const QString &origin) const;
    bool isAllowedHost(const QString &host, int port) const;
    QJsonObject fullState() const;
    QJsonObject stateFor(const QStringList &scopes) const;
    void refreshState();
    void sendState(QWebSocket *socket, const Client &client, const QString &type);
    void send(QWebSocket *socket, const QJsonObject &message);
    void sendError(QWebSocket *socket, const QString &code, const QString &message, const QJsonObject &extra = {});
    void audit(const QString &deviceId, const QString &eventType, const QString &outcome, const QJsonObject &metadata = {},
               const QString &commandId = {});
    TlsLoadResult loadConfiguredTls() const;

    LiveSession *m_live = nullptr;
    Library *m_library = nullptr;
    MediaEngine *m_media = nullptr;
    AirStatus *m_air = nullptr;
    RemoteHttpServer *m_http = nullptr;
    RemoteDeviceStore m_store;
    QWebSocketServer *m_server = nullptr;
    QHash<QWebSocket *, Client> m_clients;
    QList<QueuedCommand> m_queue;
    // Par appareil : résultats des dernières commandes, pour ne jamais rejouer une répétition.
    QHash<QString, QList<QPair<QString, QJsonObject>>> m_results;
    QJsonObject m_lastState;
    qint64 m_stateRevision = 0;
    ActivePairing m_pairing;
    QTimer m_pairingTimer;
    TlsIdentity m_tls;
    QList<QSslCertificate> m_extraAnchors;
    RateLimiter m_pairingLimiter { 10, 300 };
    RateLimiter m_authLimiter { 10, 300 };
    RateLimiter m_connectionLimiter { 60, 60 };
    QString m_installationId;
    QString m_errorText;
    QString m_lastCommand;
    int m_approvalTimeoutSeconds = kApprovalTimeoutSeconds;
    int m_nonceValiditySeconds = kNonceValiditySeconds;
    bool m_lan = false;
    bool m_queuePaused = false;
    bool m_queueScheduled = false;
};

} // namespace lyne
