#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

class QWebSocket;
class QWebSocketServer;

namespace lyne::sim {

// Simulateur d'OBS Studio parlant un sous-ensemble d'obs-websocket 5.x,
// écrit d'après la spécification publique. Il sert aux essais sans OBS et
// aux tests automatiques. Réussir contre ce simulateur ne certifie PAS la
// compatibilité avec une version réelle d'OBS.
class ObsSimulator : public QObject
{
    Q_OBJECT

public:
    explicit ObsSimulator(QObject *parent = nullptr);
    ~ObsSimulator() override;

    // Écoute sur la boucle locale uniquement. port == 0 : port libre.
    bool listen(quint16 port, const QString &password = {});
    void close();
    quint16 port() const;
    QString errorString() const;

    // Comportements de panne pour les tests.
    void setSilent(bool silent) { m_silent = silent; }                  // n'envoie jamais Hello
    void setIgnoreRequests(bool ignore) { m_ignoreRequests = ignore; }  // identifie puis se tait
    void dropClients();                                                 // coupe les connexions

    bool streamActive() const { return m_streamActive; }
    bool recordActive() const { return m_recordActive; }
    QString currentScene() const { return m_currentScene; }
    QStringList scenes() const { return m_scenes; }
    int identifiedClients() const;

    void setStreamActive(bool active);
    void setRecordActive(bool active);
    bool setCurrentScene(const QString &scene);

signals:
    void clientIdentified();
    void requestReceived(const QString &requestType);

private:
    struct Client {
        QString salt;
        QString challenge;
        int eventSubscriptions = 0;
        bool identified = false;
    };

    void onNewConnection();
    void onMessage(QWebSocket *socket, const QString &text);
    void handleIdentify(QWebSocket *socket, const QJsonObject &data);
    void handleRequest(QWebSocket *socket, const QJsonObject &data);
    void sendOp(QWebSocket *socket, int op, const QJsonObject &data);
    void sendEvent(int subscriptionBit, const QString &type, const QJsonObject &data);
    static QString timecode(qint64 milliseconds);

    QWebSocketServer *m_server = nullptr;
    QHash<QWebSocket *, Client> m_clients;
    QString m_password;
    QStringList m_scenes;
    QString m_currentScene;
    QElapsedTimer m_streamClock;
    QElapsedTimer m_recordClock;
    bool m_streamActive = false;
    bool m_recordActive = false;
    bool m_silent = false;
    bool m_ignoreRequests = false;
};

} // namespace lyne::sim
