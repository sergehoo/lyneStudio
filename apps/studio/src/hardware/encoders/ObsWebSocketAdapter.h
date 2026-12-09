#pragma once

#include "hardware/DeviceAdapter.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QTimer>

#include <functional>

class QWebSocket;

namespace lyne {

// Adaptateur OBS Studio via obs-websocket 5.x (protocole officiel, RPC v1).
// Phase 0 : connexion, authentification et lecture d'état uniquement. Les
// commandes de diffusion (démarrer, arrêter) arrivent en Phase 2 avec leurs
// confirmations ; elles ne sont donc pas exposées ici.
//
// Le mot de passe n'est gardé qu'en mémoire : jamais journalisé, jamais
// enregistré, jamais exporté.
class ObsWebSocketAdapter : public DeviceAdapter
{
    Q_OBJECT
    Q_PROPERTY(QString host READ host WRITE setHost NOTIFY endpointChanged)
    Q_PROPERTY(int port READ port WRITE setPort NOTIFY endpointChanged)
    Q_PROPERTY(QString obsVersion READ obsVersion NOTIFY infoChanged)
    Q_PROPERTY(QString webSocketVersion READ webSocketVersion NOTIFY infoChanged)
    Q_PROPERTY(QString platform READ platform NOTIFY infoChanged)
    Q_PROPERTY(bool simulator READ isSimulator NOTIFY infoChanged)
    Q_PROPERTY(bool streamKnown READ isStreamKnown NOTIFY statusChanged)
    Q_PROPERTY(bool streamActive READ isStreamActive NOTIFY statusChanged)
    Q_PROPERTY(QString streamTimecode READ streamTimecode NOTIFY statusChanged)
    Q_PROPERTY(bool recordKnown READ isRecordKnown NOTIFY statusChanged)
    Q_PROPERTY(bool recordActive READ isRecordActive NOTIFY statusChanged)
    Q_PROPERTY(QString recordTimecode READ recordTimecode NOTIFY statusChanged)
    Q_PROPERTY(QStringList scenes READ scenes NOTIFY statusChanged)
    Q_PROPERTY(QString currentScene READ currentScene NOTIFY statusChanged)

public:
    static constexpr int kDefaultPort = 4455;      // réglage par défaut d'OBS
    static constexpr int kRpcVersion = 1;
    static constexpr int kConnectTimeoutMs = 5000;
    static constexpr int kRequestTimeoutMs = 4000;

    explicit ObsWebSocketAdapter(QObject *parent = nullptr);
    ~ObsWebSocketAdapter() override;

    QString displayName() const override;

    QString host() const { return m_host; }
    int port() const { return m_port; }
    void setHost(const QString &host);
    void setPort(int port);
    Q_INVOKABLE void setPassword(const QString &password);

    QString obsVersion() const { return m_obsVersion; }
    QString webSocketVersion() const { return m_webSocketVersion; }
    QString platform() const { return m_platform; }
    bool isSimulator() const { return m_simulator; }
    bool isStreamKnown() const { return m_streamKnown; }
    bool isStreamActive() const { return m_streamActive; }
    QString streamTimecode() const { return m_streamTimecode; }
    bool isRecordKnown() const { return m_recordKnown; }
    bool isRecordActive() const { return m_recordActive; }
    QString recordTimecode() const { return m_recordTimecode; }
    QStringList scenes() const { return m_scenes; }
    QString currentScene() const { return m_currentScene; }

    Q_INVOKABLE void connectDevice() override;
    Q_INVOKABLE void disconnectDevice() override;
    Q_INVOKABLE void refreshStatus();
    Q_INVOKABLE QString capabilityLabel(const QString &capability) const;
    QJsonObject diagnostics() const override;

    // base64(SHA256(base64(SHA256(mot de passe + sel)) + défi)), tel que
    // défini par la spécification obs-websocket.
    static QString computeAuthentication(const QString &password, const QString &salt, const QString &challenge);

signals:
    void endpointChanged();
    void statusChanged();

private:
    using ResponseHandler = std::function<void(bool ok, const QJsonObject &data, const QString &comment)>;

    struct PendingRequest {
        QString type;
        ResponseHandler handler;
        QElapsedTimer clock;
        QTimer *timer = nullptr;
    };

    void onMessage(const QString &text);
    void onHello(const QJsonObject &data);
    void onIdentified();
    void onEvent(const QJsonObject &data);
    void onResponse(const QJsonObject &data);
    void onSocketClosed();
    void sendRequest(const QString &type, ResponseHandler handler, const QJsonObject &requestData = {});
    void sendOp(int op, const QJsonObject &data);
    void fail(const QString &message);
    void teardown();
    void resetRemoteState();
    QString endpoint() const;

    QWebSocket *m_socket = nullptr;
    QTimer m_connectTimeout;
    QTimer m_pollTimer;
    QHash<QString, PendingRequest> m_pending;
    QString m_host = QStringLiteral("127.0.0.1");
    int m_port = kDefaultPort;
    QString m_password;
    bool m_identified = false;
    bool m_helloReceived = false;

    QString m_obsVersion;
    QString m_webSocketVersion;
    QString m_platform;
    bool m_simulator = false;
    bool m_streamKnown = false;
    bool m_streamActive = false;
    QString m_streamTimecode;
    bool m_recordKnown = false;
    bool m_recordActive = false;
    QString m_recordTimecode;
    QStringList m_scenes;
    QString m_currentScene;
};

} // namespace lyne
