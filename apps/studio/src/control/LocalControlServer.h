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

// Serveur de contrôle local (WebSocket, JSON) : c'est par lui que passeront
// les télécommandes Lyne Remote. Il ne dépend d'aucun service cloud.
//
// Sécurité (inchangée depuis la Phase 0) :
//  - écoute sur la boucle locale par défaut ; le réseau local est un choix
//    explicite de l'opérateur ;
//  - jumelage par code court à durée limitée, puis jeton de session
//    révocable gardé en mémoire ;
//  - aucune commande n'est acceptée avant jumelage ; les échecs répétés
//    ferment la connexion et renouvellent le code.
// Restent à faire : confirmation sur le poste, rôles, persistance des jetons
// et chiffrement sur le réseau local.
class LocalControlServer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool listening READ isListening NOTIFY listeningChanged)
    Q_PROPERTY(int port READ port NOTIFY listeningChanged)
    Q_PROPERTY(bool lanEnabled READ isLanEnabled NOTIFY listeningChanged)
    Q_PROPERTY(QString address READ address NOTIFY listeningChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY listeningChanged)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY pairingChanged)
    Q_PROPERTY(int pairingSecondsLeft READ pairingSecondsLeft NOTIFY pairingTick)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionsChanged)
    Q_PROPERTY(QString lastCommand READ lastCommand NOTIFY lastCommandChanged)

public:
    static constexpr int kProtocolVersion = 1;
    static constexpr quint16 kDefaultPort = 48620;
    static constexpr int kPairingValiditySeconds = 120;
    static constexpr int kMaxPairingFailuresPerSocket = 5;
    static constexpr int kMaxMessageBytes = 16 * 1024;

    explicit LocalControlServer(LiveSession *live, QObject *parent = nullptr);
    ~LocalControlServer() override;

    // port == 0 : port libre choisi par le système (utile aux tests).
    Q_INVOKABLE bool start(int port = kDefaultPort, bool lan = false);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void renewPairingCode();
    Q_INVOKABLE void revokeSession(const QString &sessionId);
    Q_INVOKABLE void revokeAll();

    bool isListening() const;
    int port() const;
    bool isLanEnabled() const { return m_lan; }
    QString address() const;
    QString errorText() const { return m_errorText; }
    QString pairingCode() const { return m_pairingCode; }
    int pairingSecondsLeft() const;
    QVariantList sessions() const;
    int sessionCount() const;
    QString lastCommand() const { return m_lastCommand; }

signals:
    void listeningChanged();
    void pairingChanged();
    void pairingTick();
    void sessionsChanged();
    void lastCommandChanged();

private:
    struct Client {
        QString sessionId;
        QString name;
        QString token;       // vide tant que la session n'est pas authentifiée
        QDateTime since;
        int pairingFailures = 0;
        bool authenticated = false;
    };

    void onNewConnection();
    void onTextMessage(QWebSocket *socket, const QString &text);
    void onDisconnected(QWebSocket *socket);
    void handlePair(QWebSocket *socket, const QJsonObject &message);
    void handleAuth(QWebSocket *socket, const QJsonObject &message);
    void handleCommand(QWebSocket *socket, const QJsonObject &message);
    bool executeCommand(const QString &name, const QJsonObject &args, QString *errorCode, QString *errorMessage);
    void broadcastState();
    void send(QWebSocket *socket, const QJsonObject &message);
    void sendError(QWebSocket *socket, const QString &code, const QString &message, const QString &id = {});
    void registerPairingFailure(QWebSocket *socket, const QString &reason);

    LiveSession *m_live = nullptr;
    QJsonObject m_lastBroadcast;
    QWebSocketServer *m_server = nullptr;
    QHash<QWebSocket *, Client> m_clients;
    QHash<QString, QString> m_tokens;  // jeton → nom d'appareil (sessions autorisées)
    QString m_pairingCode;
    QDateTime m_pairingExpiry;
    QTimer m_pairingTimer;
    QString m_errorText;
    QString m_lastCommand;
    int m_globalPairingFailures = 0;
    bool m_lan = false;
};

} // namespace lyne
