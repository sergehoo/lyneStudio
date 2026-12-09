#include "ObsSimulator.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QWebSocket>
#include <QWebSocketServer>

namespace lyne::sim {

namespace {
enum OpCode { OpHello = 0, OpIdentify = 1, OpIdentified = 2, OpEvent = 5, OpRequest = 6, OpRequestResponse = 7 };

// Codes de fermeture et de statut de la spécification obs-websocket 5.x.
constexpr int kCloseMessageDecodeError = 4002;
constexpr int kCloseUnknownOpCode = 4006;
constexpr int kCloseNotIdentified = 4007;
constexpr int kCloseAlreadyIdentified = 4008;
constexpr int kCloseAuthenticationFailed = 4009;
constexpr int kCloseUnsupportedRpcVersion = 4010;

constexpr int kStatusSuccess = 100;
constexpr int kStatusUnknownRequestType = 204;
constexpr int kStatusMissingRequestField = 300;
constexpr int kStatusOutputRunning = 500;
constexpr int kStatusOutputNotRunning = 501;
constexpr int kStatusResourceNotFound = 600;

constexpr int kSubscriptionScenes = 1 << 2;
constexpr int kSubscriptionOutputs = 1 << 6;
constexpr int kSubscriptionAll = 0xFFF;

const QStringList kAvailableRequests {
    QStringLiteral("GetVersion"),      QStringLiteral("GetStreamStatus"), QStringLiteral("GetRecordStatus"),
    QStringLiteral("GetSceneList"),    QStringLiteral("StartStream"),     QStringLiteral("StopStream"),
    QStringLiteral("StartRecord"),     QStringLiteral("StopRecord"),      QStringLiteral("SetCurrentProgramScene"),
};

QString randomString()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString expectedAuthentication(const QString &password, const QString &salt, const QString &challenge)
{
    const QByteArray secret = QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Sha256).toBase64();
    return QString::fromLatin1(QCryptographicHash::hash(secret + challenge.toUtf8(), QCryptographicHash::Sha256).toBase64());
}
} // namespace

ObsSimulator::ObsSimulator(QObject *parent)
    : QObject(parent)
    , m_scenes({ QStringLiteral("Louange"), QStringLiteral("Prédication"), QStringLiteral("Annonces") })
    , m_currentScene(QStringLiteral("Louange"))
{
}

ObsSimulator::~ObsSimulator()
{
    close();
}

bool ObsSimulator::listen(quint16 port, const QString &password)
{
    close();
    m_password = password;
    m_server = new QWebSocketServer(QStringLiteral("lyne-obs-sim"), QWebSocketServer::NonSecureMode, this);
    connect(m_server, &QWebSocketServer::newConnection, this, &ObsSimulator::onNewConnection);
    return m_server->listen(QHostAddress::LocalHost, port);
}

void ObsSimulator::close()
{
    dropClients();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
}

void ObsSimulator::dropClients()
{
    const auto sockets = m_clients.keys();
    m_clients.clear();
    for (QWebSocket *socket : sockets) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
}

quint16 ObsSimulator::port() const
{
    return m_server ? m_server->serverPort() : 0;
}

QString ObsSimulator::errorString() const
{
    return m_server ? m_server->errorString() : QString();
}

int ObsSimulator::identifiedClients() const
{
    int count = 0;
    for (const Client &client : m_clients) {
        if (client.identified)
            ++count;
    }
    return count;
}

QString ObsSimulator::timecode(qint64 milliseconds)
{
    const qint64 hours = milliseconds / 3600000;
    const qint64 minutes = (milliseconds / 60000) % 60;
    const qint64 seconds = (milliseconds / 1000) % 60;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'))
        .arg(milliseconds % 1000, 3, 10, QLatin1Char('0'));
}

void ObsSimulator::sendOp(QWebSocket *socket, int op, const QJsonObject &data)
{
    const QJsonObject message { { QStringLiteral("op"), op }, { QStringLiteral("d"), data } };
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void ObsSimulator::sendEvent(int subscriptionBit, const QString &type, const QJsonObject &data)
{
    const QJsonObject event {
        { QStringLiteral("eventType"), type },
        { QStringLiteral("eventIntent"), subscriptionBit },
        { QStringLiteral("eventData"), data },
    };
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (it.value().identified && (it.value().eventSubscriptions & subscriptionBit))
            sendOp(it.key(), OpEvent, event);
    }
}

void ObsSimulator::setStreamActive(bool active)
{
    if (m_streamActive == active)
        return;
    m_streamActive = active;
    if (active)
        m_streamClock.start();
    sendEvent(kSubscriptionOutputs, QStringLiteral("StreamStateChanged"), {
        { QStringLiteral("outputActive"), active },
        { QStringLiteral("outputState"), active ? QStringLiteral("OBS_WEBSOCKET_OUTPUT_STARTED")
                                                : QStringLiteral("OBS_WEBSOCKET_OUTPUT_STOPPED") },
    });
}

void ObsSimulator::setRecordActive(bool active)
{
    if (m_recordActive == active)
        return;
    m_recordActive = active;
    if (active)
        m_recordClock.start();
    sendEvent(kSubscriptionOutputs, QStringLiteral("RecordStateChanged"), {
        { QStringLiteral("outputActive"), active },
        { QStringLiteral("outputState"), active ? QStringLiteral("OBS_WEBSOCKET_OUTPUT_STARTED")
                                                : QStringLiteral("OBS_WEBSOCKET_OUTPUT_STOPPED") },
        { QStringLiteral("outputPath"), active ? QJsonValue() : QJsonValue(QStringLiteral("/simulateur/enregistrement.mkv")) },
    });
}

bool ObsSimulator::setCurrentScene(const QString &scene)
{
    if (!m_scenes.contains(scene))
        return false;
    if (m_currentScene == scene)
        return true;
    m_currentScene = scene;
    sendEvent(kSubscriptionScenes, QStringLiteral("CurrentProgramSceneChanged"), {
        { QStringLiteral("sceneName"), scene },
        { QStringLiteral("sceneUuid"), QStringLiteral("sim-%1").arg(m_scenes.indexOf(scene)) },
    });
    return true;
}

void ObsSimulator::onNewConnection()
{
    while (QWebSocket *socket = m_server->nextPendingConnection()) {
        Client client;
        client.salt = randomString();
        client.challenge = randomString();
        m_clients.insert(socket, client);

        connect(socket, &QWebSocket::textMessageReceived, this,
                [this, socket](const QString &text) { onMessage(socket, text); });
        connect(socket, &QWebSocket::disconnected, this, [this, socket] {
            m_clients.remove(socket);
            socket->deleteLater();
        });

        if (m_silent)
            continue;

        QJsonObject hello {
            { QStringLiteral("obsStudioVersion"), QStringLiteral("0.0.0-lyne-sim") },
            { QStringLiteral("obsWebSocketVersion"), QStringLiteral("5.0.0-lyne-sim") },
            { QStringLiteral("rpcVersion"), 1 },
        };
        if (!m_password.isEmpty()) {
            hello.insert(QStringLiteral("authentication"), QJsonObject {
                { QStringLiteral("challenge"), client.challenge },
                { QStringLiteral("salt"), client.salt },
            });
        }
        sendOp(socket, OpHello, hello);
    }
}

void ObsSimulator::onMessage(QWebSocket *socket, const QString &text)
{
    const auto it = m_clients.find(socket);
    if (it == m_clients.end())
        return;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        socket->close(QWebSocketProtocol::CloseCode(kCloseMessageDecodeError), QStringLiteral("Message decode error."));
        return;
    }

    const QJsonObject message = document.object();
    const QJsonObject data = message.value(QStringLiteral("d")).toObject();

    switch (message.value(QStringLiteral("op")).toInt(-1)) {
    case OpIdentify:
        if (it.value().identified)
            socket->close(QWebSocketProtocol::CloseCode(kCloseAlreadyIdentified), QStringLiteral("Already identified."));
        else
            handleIdentify(socket, data);
        break;
    case OpRequest:
        if (!it.value().identified)
            socket->close(QWebSocketProtocol::CloseCode(kCloseNotIdentified), QStringLiteral("Not identified."));
        else
            handleRequest(socket, data);
        break;
    default:
        socket->close(QWebSocketProtocol::CloseCode(kCloseUnknownOpCode), QStringLiteral("Unknown op code."));
        break;
    }
}

void ObsSimulator::handleIdentify(QWebSocket *socket, const QJsonObject &data)
{
    Client &client = m_clients[socket];

    if (data.value(QStringLiteral("rpcVersion")).toInt() != 1) {
        socket->close(QWebSocketProtocol::CloseCode(kCloseUnsupportedRpcVersion), QStringLiteral("Unsupported RPC version."));
        return;
    }

    if (!m_password.isEmpty()) {
        const QString provided = data.value(QStringLiteral("authentication")).toString();
        if (provided != expectedAuthentication(m_password, client.salt, client.challenge)) {
            socket->close(QWebSocketProtocol::CloseCode(kCloseAuthenticationFailed), QStringLiteral("Authentication failed."));
            return;
        }
    }

    const QJsonValue subscriptions = data.value(QStringLiteral("eventSubscriptions"));
    client.eventSubscriptions = subscriptions.isDouble() ? subscriptions.toInt() : kSubscriptionAll;
    client.identified = true;

    sendOp(socket, OpIdentified, { { QStringLiteral("negotiatedRpcVersion"), 1 } });
    emit clientIdentified();
}

void ObsSimulator::handleRequest(QWebSocket *socket, const QJsonObject &data)
{
    const QString type = data.value(QStringLiteral("requestType")).toString();
    const QString id = data.value(QStringLiteral("requestId")).toString();
    const QJsonObject requestData = data.value(QStringLiteral("requestData")).toObject();

    emit requestReceived(type);
    if (m_ignoreRequests)
        return;

    const auto respond = [&](int code, const QJsonObject &responseData = {}, const QString &comment = {}) {
        QJsonObject status {
            { QStringLiteral("result"), code == kStatusSuccess },
            { QStringLiteral("code"), code },
        };
        if (!comment.isEmpty())
            status.insert(QStringLiteral("comment"), comment);
        QJsonObject response {
            { QStringLiteral("requestType"), type },
            { QStringLiteral("requestId"), id },
            { QStringLiteral("requestStatus"), status },
        };
        if (!responseData.isEmpty())
            response.insert(QStringLiteral("responseData"), responseData);
        sendOp(socket, OpRequestResponse, response);
    };

    if (type == QLatin1String("GetVersion")) {
        respond(kStatusSuccess, {
            { QStringLiteral("obsVersion"), QStringLiteral("0.0.0-lyne-sim") },
            { QStringLiteral("obsWebSocketVersion"), QStringLiteral("5.0.0-lyne-sim") },
            { QStringLiteral("rpcVersion"), 1 },
            { QStringLiteral("availableRequests"), QJsonArray::fromStringList(kAvailableRequests) },
            { QStringLiteral("supportedImageFormats"), QJsonArray() },
            { QStringLiteral("platform"), QStringLiteral("lyne-simulator") },
            { QStringLiteral("platformDescription"), QStringLiteral("Simulateur Lyne Presenter — non certifié") },
        });
    } else if (type == QLatin1String("GetStreamStatus")) {
        const qint64 elapsed = m_streamActive ? m_streamClock.elapsed() : 0;
        respond(kStatusSuccess, {
            { QStringLiteral("outputActive"), m_streamActive },
            { QStringLiteral("outputReconnecting"), false },
            { QStringLiteral("outputTimecode"), timecode(elapsed) },
            { QStringLiteral("outputDuration"), double(elapsed) },
            { QStringLiteral("outputCongestion"), 0.0 },
            { QStringLiteral("outputBytes"), double(elapsed) * 750.0 },
            { QStringLiteral("outputSkippedFrames"), 0 },
            { QStringLiteral("outputTotalFrames"), double(elapsed * 30 / 1000) },
        });
    } else if (type == QLatin1String("GetRecordStatus")) {
        const qint64 elapsed = m_recordActive ? m_recordClock.elapsed() : 0;
        respond(kStatusSuccess, {
            { QStringLiteral("outputActive"), m_recordActive },
            { QStringLiteral("outputPaused"), false },
            { QStringLiteral("outputTimecode"), timecode(elapsed) },
            { QStringLiteral("outputDuration"), double(elapsed) },
            { QStringLiteral("outputBytes"), double(elapsed) * 750.0 },
        });
    } else if (type == QLatin1String("GetSceneList")) {
        QJsonArray scenes;
        for (int i = 0; i < m_scenes.size(); ++i) {
            scenes.append(QJsonObject {
                { QStringLiteral("sceneIndex"), i },
                { QStringLiteral("sceneName"), m_scenes.at(i) },
                { QStringLiteral("sceneUuid"), QStringLiteral("sim-%1").arg(i) },
            });
        }
        respond(kStatusSuccess, {
            { QStringLiteral("currentProgramSceneName"), m_currentScene },
            { QStringLiteral("currentProgramSceneUuid"), QStringLiteral("sim-%1").arg(m_scenes.indexOf(m_currentScene)) },
            { QStringLiteral("currentPreviewSceneName"), QJsonValue() },
            { QStringLiteral("currentPreviewSceneUuid"), QJsonValue() },
            { QStringLiteral("scenes"), scenes },
        });
    } else if (type == QLatin1String("StartStream")) {
        if (m_streamActive) {
            respond(kStatusOutputRunning, {}, QStringLiteral("The stream output is already running."));
        } else {
            respond(kStatusSuccess);
            setStreamActive(true);
        }
    } else if (type == QLatin1String("StopStream")) {
        if (!m_streamActive) {
            respond(kStatusOutputNotRunning, {}, QStringLiteral("The stream output is not running."));
        } else {
            respond(kStatusSuccess);
            setStreamActive(false);
        }
    } else if (type == QLatin1String("StartRecord")) {
        if (m_recordActive) {
            respond(kStatusOutputRunning, {}, QStringLiteral("The record output is already running."));
        } else {
            respond(kStatusSuccess);
            setRecordActive(true);
        }
    } else if (type == QLatin1String("StopRecord")) {
        if (!m_recordActive) {
            respond(kStatusOutputNotRunning, {}, QStringLiteral("The record output is not running."));
        } else {
            respond(kStatusSuccess, { { QStringLiteral("outputPath"), QStringLiteral("/simulateur/enregistrement.mkv") } });
            setRecordActive(false);
        }
    } else if (type == QLatin1String("SetCurrentProgramScene")) {
        const QString scene = requestData.value(QStringLiteral("sceneName")).toString();
        if (scene.isEmpty())
            respond(kStatusMissingRequestField, {}, QStringLiteral("Your request must contain at least one of the following fields: `sceneName` or `sceneUuid`."));
        else if (!setCurrentScene(scene))
            respond(kStatusResourceNotFound, {}, QStringLiteral("No source was found by the name of `%1`.").arg(scene));
        else
            respond(kStatusSuccess);
    } else {
        respond(kStatusUnknownRequestType, {}, QStringLiteral("Your request type is not valid."));
    }
}

} // namespace lyne::sim
