#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

class QWebSocket;
class QWebSocketServer;

namespace lyne {

class LiveSession;
class MediaEngine;
class RemoteHttpServer;

// Serveur de contrôle local (WebSocket, JSON) des télécommandes Lyne Remote.
// Il ne dépend d'aucun service cloud.
//
// Sécurité :
//  - écoute sur la boucle locale par défaut ; le réseau local est un choix
//    explicite de l'opérateur ;
//  - jumelage par code court à durée limitée et à usage unique, puis
//    CONFIRMATION SUR LE POSTE : l'opérateur accepte l'appareil et lui
//    attribue un rôle ;
//  - jeton de session révocable, gardé en mémoire ;
//  - chaque commande est filtrée par le rôle de la session et journalisée ;
//  - échecs répétés : connexion fermée, puis jumelage suspendu.
// Limite connue : la liaison n'est pas chiffrée sur le réseau local.
class LocalControlServer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool listening READ isListening NOTIFY listeningChanged)
    Q_PROPERTY(int port READ port NOTIFY listeningChanged)
    Q_PROPERTY(bool lanEnabled READ isLanEnabled NOTIFY listeningChanged)
    Q_PROPERTY(QString address READ address NOTIFY listeningChanged)
    Q_PROPERTY(QString hostAddress READ hostAddress NOTIFY listeningChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY listeningChanged)
    Q_PROPERTY(bool remoteAvailable READ isRemoteAvailable NOTIFY listeningChanged)
    Q_PROPERTY(QString remoteUrl READ remoteUrl NOTIFY listeningChanged)
    Q_PROPERTY(QString remoteStatus READ remoteStatus NOTIFY listeningChanged)
    Q_PROPERTY(QString pairingUrl READ pairingUrl NOTIFY pairingChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY pairingChanged)
    Q_PROPERTY(int pairingSecondsLeft READ pairingSecondsLeft NOTIFY pairingTick)
    Q_PROPERTY(bool approvalRequired READ isApprovalRequired WRITE setApprovalRequired NOTIFY sessionsChanged)
    Q_PROPERTY(QVariantList pendingRequests READ pendingRequests NOTIFY sessionsChanged)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionsChanged)
    Q_PROPERTY(QString lastCommand READ lastCommand NOTIFY lastCommandChanged)

public:
    static constexpr int kProtocolVersion = 1;
    static constexpr quint16 kDefaultPort = 48620;
    static constexpr int kPairingValiditySeconds = 120;
    static constexpr int kApprovalTimeoutSeconds = 60;
    static constexpr int kMaxPairingFailuresPerSocket = 5;
    static constexpr int kMaxMessageBytes = 16 * 1024;

    explicit LocalControlServer(LiveSession *live, QObject *parent = nullptr);
    ~LocalControlServer() override;

    // Lecteur du direct, pour les commandes média (facultatif).
    void setMediaEngine(MediaEngine *media);

    // Serveur des fichiers de Lyne Remote (facultatif) : démarré et arrêté
    // avec le serveur de contrôle, sur le port suivant.
    void setHttpServer(RemoteHttpServer *http);

    // port == 0 : port libre choisi par le système (utile aux tests).
    Q_INVOKABLE bool start(int port = kDefaultPort, bool lan = false);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void renewPairingCode();

    // Confirmation sur le poste. Rôles : "operator" (toutes les commandes),
    // "assistant" (précédent et suivant), "viewer" (lecture seule).
    Q_INVOKABLE bool approve(const QString &sessionId, const QString &role);
    Q_INVOKABLE void refuse(const QString &sessionId);
    Q_INVOKABLE void revokeSession(const QString &sessionId);
    Q_INVOKABLE void revokeAll();

    bool isListening() const;
    int port() const;
    bool isLanEnabled() const { return m_lan; }
    QString address() const;
    QString hostAddress() const;   // adresse à donner aux télécommandes (IP du réseau local ou boucle locale)
    QString errorText() const { return m_errorText; }
    bool isRemoteAvailable() const;   // la page Lyne Remote est servie
    QString remoteUrl() const;        // adresse de la page, à ouvrir sur le téléphone
    QString remoteStatus() const;     // pourquoi la page n'est pas servie, le cas échéant
    QString pairingUrl() const;       // adresse portée par le QR code (code de jumelage dans le fragment)
    QString pairingCode() const { return m_pairingCode; }
    int pairingSecondsLeft() const;
    bool isApprovalRequired() const { return m_approvalRequired; }
    void setApprovalRequired(bool required);
    // Délai laissé à l'opérateur pour confirmer un appareil (réglable pour les tests).
    void setApprovalTimeout(int seconds) { m_approvalTimeoutSeconds = qMax(1, seconds); }
    QVariantList pendingRequests() const;
    QVariantList sessions() const;
    int sessionCount() const;
    QString lastCommand() const { return m_lastCommand; }

    Q_INVOKABLE static QString roleLabel(const QString &role);
    static bool roleAllows(const QString &role, const QString &command);

signals:
    void listeningChanged();
    void pairingChanged();
    void pairingTick();
    void sessionsChanged();
    void lastCommandChanged();
    // Un appareil a donné le bon code et attend la confirmation de l'opérateur.
    void approvalRequested(const QString &sessionId, const QString &name, const QString &address);

private:
    struct Client {
        QString sessionId;
        QString name;
        QString token;       // vide tant que la session n'est pas authentifiée
        QString role;
        QDateTime since;
        QDateTime pendingSince;
        int pairingFailures = 0;
        bool authenticated = false;
        bool pending = false;   // bon code donné, confirmation du poste attendue
    };

    struct Grant {
        QString name;
        QString role;
    };

    void onNewConnection();
    void onTextMessage(QWebSocket *socket, const QString &text);
    void onDisconnected(QWebSocket *socket);
    void handlePair(QWebSocket *socket, const QJsonObject &message);
    void handleAuth(QWebSocket *socket, const QJsonObject &message);
    void handleCommand(QWebSocket *socket, const QJsonObject &message);
    bool executeCommand(const QString &name, const QJsonObject &args, QString *errorCode, QString *errorMessage);
    void grantSession(QWebSocket *socket, const QString &role);
    QJsonObject stateSnapshot() const;
    void broadcastState();
    void expirePendingRequests();
    QWebSocket *socketFor(const QString &sessionId) const;
    void send(QWebSocket *socket, const QJsonObject &message);
    void sendError(QWebSocket *socket, const QString &code, const QString &message, const QString &id = {});
    void registerPairingFailure(QWebSocket *socket, const QString &reason);

    LiveSession *m_live = nullptr;
    MediaEngine *m_media = nullptr;
    RemoteHttpServer *m_http = nullptr;
    QWebSocketServer *m_server = nullptr;
    QHash<QWebSocket *, Client> m_clients;
    QHash<QString, Grant> m_tokens;  // jeton → appareil et rôle autorisés
    QJsonObject m_lastBroadcast;
    QString m_pairingCode;
    QDateTime m_pairingExpiry;
    QTimer m_pairingTimer;
    QString m_errorText;
    QString m_lastCommand;
    int m_globalPairingFailures = 0;
    bool m_lan = false;
    bool m_approvalRequired = true;
    int m_approvalTimeoutSeconds = kApprovalTimeoutSeconds;
};

} // namespace lyne
