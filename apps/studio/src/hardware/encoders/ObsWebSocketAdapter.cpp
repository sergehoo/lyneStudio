#include "hardware/encoders/ObsWebSocketAdapter.h"

#include "core/Journal.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QWebSocket>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("OBS");

// Codes d'opération et de fermeture de la spécification obs-websocket 5.x.
enum OpCode { OpHello = 0, OpIdentify = 1, OpIdentified = 2, OpEvent = 5, OpRequest = 6, OpRequestResponse = 7 };
constexpr int kCloseAuthenticationFailed = 4009;
constexpr int kCloseUnsupportedRpcVersion = 4010;

// Abonnements : Scenes (1 << 2) et Outputs (1 << 6).
constexpr int kEventSubscriptions = (1 << 2) | (1 << 6);

// Plateforme annoncée par le simulateur fourni dans tools/simulators.
const QString kSimulatorPlatform = QStringLiteral("lyne-simulator");
} // namespace

ObsWebSocketAdapter::ObsWebSocketAdapter(QObject *parent)
    : DeviceAdapter(QStringLiteral("encoder.obs-websocket"), DeviceCategory::Encoder,
                    QStringLiteral("obs-websocket 5 (RPC v1)"), parent)
{
    m_connectTimeout.setSingleShot(true);
    m_connectTimeout.setInterval(kConnectTimeoutMs);
    connect(&m_connectTimeout, &QTimer::timeout, this, [this] {
        fail(tr("Délai dépassé : aucune réponse d'OBS sur %1 en %2 s.").arg(endpoint()).arg(kConnectTimeoutMs / 1000));
    });

    m_pollTimer.setInterval(2000);
    connect(&m_pollTimer, &QTimer::timeout, this, &ObsWebSocketAdapter::refreshStatus);
}

ObsWebSocketAdapter::~ObsWebSocketAdapter()
{
    teardown();
}

QString ObsWebSocketAdapter::displayName() const
{
    if (m_obsVersion.isEmpty())
        return tr("OBS Studio");
    return m_simulator ? tr("Simulateur OBS (Lyne)") : tr("OBS Studio %1").arg(m_obsVersion);
}

QString ObsWebSocketAdapter::endpoint() const
{
    return QStringLiteral("ws://%1:%2").arg(m_host).arg(m_port);
}

void ObsWebSocketAdapter::setHost(const QString &host)
{
    const QString trimmed = host.trimmed();
    if (trimmed == m_host)
        return;
    m_host = trimmed;
    emit endpointChanged();
}

void ObsWebSocketAdapter::setPort(int port)
{
    if (port == m_port || port < 1 || port > 65535)
        return;
    m_port = port;
    emit endpointChanged();
}

void ObsWebSocketAdapter::setPassword(const QString &password)
{
    m_password = password;
}

QString ObsWebSocketAdapter::computeAuthentication(const QString &password, const QString &salt, const QString &challenge)
{
    const QByteArray secret = QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Sha256).toBase64();
    const QByteArray response = QCryptographicHash::hash(secret + challenge.toUtf8(), QCryptographicHash::Sha256).toBase64();
    return QString::fromLatin1(response);
}

QString ObsWebSocketAdapter::capabilityLabel(const QString &capability) const
{
    static const QHash<QString, QString> labels {
        { QStringLiteral("version.read"), tr("Version et plateforme — lecture vérifiée") },
        { QStringLiteral("stream.status.read"), tr("État du flux — lecture vérifiée") },
        { QStringLiteral("record.status.read"), tr("État de l'enregistrement — lecture vérifiée") },
        { QStringLiteral("scene.list.read"), tr("Liste des scènes — lecture vérifiée") },
        { QStringLiteral("stream.start.declared"), tr("Démarrer le flux — annoncé par l'instance, non essayé") },
        { QStringLiteral("stream.stop.declared"), tr("Arrêter le flux — annoncé par l'instance, non essayé") },
        { QStringLiteral("record.start.declared"), tr("Démarrer l'enregistrement — annoncé, non essayé") },
        { QStringLiteral("record.stop.declared"), tr("Arrêter l'enregistrement — annoncé, non essayé") },
        { QStringLiteral("scene.set.declared"), tr("Changer de scène — annoncé, non essayé") },
    };
    return labels.value(capability, capability);
}

QJsonObject ObsWebSocketAdapter::diagnostics() const
{
    QJsonObject object = DeviceAdapter::diagnostics();
    object.insert(QStringLiteral("endpoint"), endpoint());
    object.insert(QStringLiteral("obsVersion"), m_obsVersion);
    object.insert(QStringLiteral("webSocketVersion"), m_webSocketVersion);
    object.insert(QStringLiteral("platform"), m_platform);
    object.insert(QStringLiteral("simulator"), m_simulator);
    object.insert(QStringLiteral("streamKnown"), m_streamKnown);
    object.insert(QStringLiteral("streamActive"), m_streamActive);
    object.insert(QStringLiteral("recordKnown"), m_recordKnown);
    object.insert(QStringLiteral("recordActive"), m_recordActive);
    object.insert(QStringLiteral("scenes"), QJsonArray::fromStringList(m_scenes));
    object.insert(QStringLiteral("currentScene"), m_currentScene);
    return object;
}

void ObsWebSocketAdapter::connectDevice()
{
    teardown();
    resetRemoteState();

    if (m_host.isEmpty()) {
        setConnection(Connection::Failed, tr("Adresse d'OBS non renseignée."));
        return;
    }

    setConnection(Connection::Connecting);
    logInfo(kCategory, tr("Connexion à %1…").arg(endpoint()));

    m_socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    connect(m_socket, &QWebSocket::textMessageReceived, this, &ObsWebSocketAdapter::onMessage);
    connect(m_socket, &QWebSocket::disconnected, this, &ObsWebSocketAdapter::onSocketClosed);
    connect(m_socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (m_socket)
            fail(tr("Connexion à %1 impossible : %2").arg(endpoint(), m_socket->errorString()));
    });

    m_connectTimeout.start();
    m_socket->open(QUrl(endpoint()));
}

void ObsWebSocketAdapter::disconnectDevice()
{
    const bool wasActive = connection() == Connection::Connected || connection() == Connection::Connecting;
    teardown();
    resetRemoteState();
    setConnection(Connection::Disconnected);
    if (wasActive)
        logInfo(kCategory, tr("Déconnecté de %1.").arg(endpoint()));
}

void ObsWebSocketAdapter::teardown()
{
    m_connectTimeout.stop();
    m_pollTimer.stop();
    m_identified = false;
    m_helloReceived = false;

    for (PendingRequest &pending : m_pending) {
        if (pending.timer)
            pending.timer->deleteLater();
    }
    m_pending.clear();

    if (m_socket) {
        QWebSocket *socket = m_socket;
        m_socket = nullptr;
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
}

void ObsWebSocketAdapter::resetRemoteState()
{
    m_obsVersion.clear();
    m_webSocketVersion.clear();
    m_platform.clear();
    m_simulator = false;
    m_streamKnown = false;
    m_streamActive = false;
    m_streamTimecode.clear();
    m_recordKnown = false;
    m_recordActive = false;
    m_recordTimecode.clear();
    m_scenes.clear();
    m_currentScene.clear();
    setCapabilities({});
    setCertification(Certification::Unknown);
    setLatencyMs(-1);
    emit infoChanged();
    emit statusChanged();
}

void ObsWebSocketAdapter::fail(const QString &message)
{
    teardown();
    resetRemoteState();
    setConnection(Connection::Failed, message);
    logError(kCategory, message);
}

void ObsWebSocketAdapter::onSocketClosed()
{
    if (!m_socket)
        return;

    const int code = m_socket->closeCode();
    const QString reason = m_socket->closeReason();

    if (code == kCloseAuthenticationFailed) {
        fail(tr("Authentification refusée par OBS : mot de passe WebSocket incorrect."));
    } else if (code == kCloseUnsupportedRpcVersion) {
        fail(tr("Version du protocole obs-websocket non prise en charge par cette instance."));
    } else if (connection() == Connection::Connected) {
        fail(tr("Connexion à OBS perdue (%1).").arg(reason.isEmpty() ? tr("code %1").arg(code) : reason));
    } else if (!m_helloReceived) {
        // Fermeture avant tout échange : rien n'écoute à cette adresse, ou ce
        // n'est pas un serveur obs-websocket.
        fail(tr("Connexion à %1 impossible : aucun serveur OBS WebSocket n'a répondu (%2).")
                 .arg(endpoint(), m_socket->errorString()));
    } else {
        fail(tr("OBS a fermé la connexion pendant l'identification (%1).")
                 .arg(reason.isEmpty() ? tr("code %1").arg(code) : reason));
    }
}

void ObsWebSocketAdapter::sendOp(int op, const QJsonObject &data)
{
    if (!m_socket)
        return;
    const QJsonObject message { { QStringLiteral("op"), op }, { QStringLiteral("d"), data } };
    m_socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void ObsWebSocketAdapter::sendRequest(const QString &type, ResponseHandler handler, const QJsonObject &requestData)
{
    if (!m_socket || !m_identified) {
        handler(false, {}, tr("non connecté"));
        return;
    }

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    PendingRequest pending;
    pending.type = type;
    pending.handler = std::move(handler);
    pending.clock.start();
    pending.timer = new QTimer(this);
    pending.timer->setSingleShot(true);
    connect(pending.timer, &QTimer::timeout, this, [this, id] {
        const auto it = m_pending.find(id);
        if (it == m_pending.end())
            return;
        PendingRequest expired = it.value();
        m_pending.erase(it);
        expired.timer->deleteLater();
        // Un délai dépassé est un échec, jamais un succès présumé.
        logError(kCategory, tr("Requête %1 sans réponse après %2 s.").arg(expired.type).arg(kRequestTimeoutMs / 1000));
        expired.handler(false, {}, tr("délai dépassé"));
    });
    pending.timer->start(kRequestTimeoutMs);
    m_pending.insert(id, pending);

    QJsonObject data { { QStringLiteral("requestType"), type }, { QStringLiteral("requestId"), id } };
    if (!requestData.isEmpty())
        data.insert(QStringLiteral("requestData"), requestData);
    sendOp(OpRequest, data);
}

void ObsWebSocketAdapter::onMessage(const QString &text)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        logWarning(kCategory, tr("Message illisible reçu d'OBS, ignoré."));
        return;
    }

    const QJsonObject message = document.object();
    const QJsonObject data = message.value(QStringLiteral("d")).toObject();

    switch (message.value(QStringLiteral("op")).toInt(-1)) {
    case OpHello:
        onHello(data);
        break;
    case OpIdentified:
        onIdentified();
        break;
    case OpEvent:
        onEvent(data);
        break;
    case OpRequestResponse:
        onResponse(data);
        break;
    default:
        break;
    }
}

void ObsWebSocketAdapter::onHello(const QJsonObject &data)
{
    m_helloReceived = true;
    m_webSocketVersion = data.value(QStringLiteral("obsWebSocketVersion")).toString();
    const int serverRpc = data.value(QStringLiteral("rpcVersion")).toInt();
    if (serverRpc < kRpcVersion) {
        fail(tr("Cette instance annonce le protocole RPC v%1 ; Lyne requiert la v%2.").arg(serverRpc).arg(kRpcVersion));
        return;
    }

    QJsonObject identify {
        { QStringLiteral("rpcVersion"), kRpcVersion },
        { QStringLiteral("eventSubscriptions"), kEventSubscriptions },
    };

    const QJsonValue authentication = data.value(QStringLiteral("authentication"));
    if (authentication.isObject()) {
        if (m_password.isEmpty()) {
            fail(tr("OBS exige un mot de passe WebSocket : renseignez-le puis relancez le test."));
            return;
        }
        const QJsonObject auth = authentication.toObject();
        identify.insert(QStringLiteral("authentication"),
                        computeAuthentication(m_password, auth.value(QStringLiteral("salt")).toString(),
                                              auth.value(QStringLiteral("challenge")).toString()));
    }

    sendOp(OpIdentify, identify);
}

void ObsWebSocketAdapter::onIdentified()
{
    m_identified = true;

    QElapsedTimer clock;
    clock.start();
    sendRequest(QStringLiteral("GetVersion"), [this, clock](bool ok, const QJsonObject &data, const QString &comment) {
        if (!ok) {
            fail(tr("OBS identifié, mais la lecture de version a échoué (%1).").arg(comment));
            return;
        }

        m_connectTimeout.stop();
        setLatencyMs(int(clock.elapsed()));
        m_obsVersion = data.value(QStringLiteral("obsVersion")).toString();
        m_webSocketVersion = data.value(QStringLiteral("obsWebSocketVersion")).toString(m_webSocketVersion);
        m_platform = data.value(QStringLiteral("platformDescription")).toString();
        m_simulator = data.value(QStringLiteral("platform")).toString() == kSimulatorPlatform;

        addCapability(QStringLiteral("version.read"));

        // Ce que l'instance annonce savoir faire. Annoncé ne veut pas dire
        // essayé : ces commandes restent hors de portée en Phase 0.
        const QJsonArray available = data.value(QStringLiteral("availableRequests")).toArray();
        const auto declare = [&](const char *request, const char *capability) {
            if (available.contains(QLatin1String(request)))
                addCapability(QString::fromLatin1(capability));
        };
        declare("StartStream", "stream.start.declared");
        declare("StopStream", "stream.stop.declared");
        declare("StartRecord", "record.start.declared");
        declare("StopRecord", "record.stop.declared");
        declare("SetCurrentProgramScene", "scene.set.declared");

        // Un simulateur ne certifie rien ; un vrai OBS reste « compatible
        // protocole » tant que sa version n'a pas été validée par des essais.
        setCertification(m_simulator ? Certification::SimulatedOnly : Certification::ProtocolCompatible);
        setConnection(Connection::Connected);
        emit infoChanged();

        logInfo(kCategory, tr("Connecté à %1 — %2, obs-websocket %3, aller-retour %4 ms.")
                               .arg(endpoint(), displayName(), m_webSocketVersion)
                               .arg(latencyMs()));

        refreshStatus();
        sendRequest(QStringLiteral("GetSceneList"), [this](bool ok, const QJsonObject &data, const QString &comment) {
            if (!ok) {
                logWarning(kCategory, tr("Liste des scènes indisponible (%1).").arg(comment));
                return;
            }
            m_scenes.clear();
            const QJsonArray scenes = data.value(QStringLiteral("scenes")).toArray();
            for (const QJsonValue &scene : scenes)
                m_scenes.append(scene.toObject().value(QStringLiteral("sceneName")).toString());
            m_currentScene = data.value(QStringLiteral("currentProgramSceneName")).toString();
            addCapability(QStringLiteral("scene.list.read"));
            emit statusChanged();
        });
        m_pollTimer.start();
    });
}

void ObsWebSocketAdapter::refreshStatus()
{
    if (!m_identified)
        return;

    sendRequest(QStringLiteral("GetStreamStatus"), [this](bool ok, const QJsonObject &data, const QString &) {
        const bool known = ok;
        const bool active = ok && data.value(QStringLiteral("outputActive")).toBool();
        const QString timecode = ok ? data.value(QStringLiteral("outputTimecode")).toString() : QString();
        if (ok)
            addCapability(QStringLiteral("stream.status.read"));
        if (known != m_streamKnown || active != m_streamActive || timecode != m_streamTimecode) {
            m_streamKnown = known;
            m_streamActive = active;
            m_streamTimecode = timecode;
            emit statusChanged();
        }
    });

    sendRequest(QStringLiteral("GetRecordStatus"), [this](bool ok, const QJsonObject &data, const QString &) {
        const bool known = ok;
        const bool active = ok && data.value(QStringLiteral("outputActive")).toBool();
        const QString timecode = ok ? data.value(QStringLiteral("outputTimecode")).toString() : QString();
        if (ok)
            addCapability(QStringLiteral("record.status.read"));
        if (known != m_recordKnown || active != m_recordActive || timecode != m_recordTimecode) {
            m_recordKnown = known;
            m_recordActive = active;
            m_recordTimecode = timecode;
            emit statusChanged();
        }
    });
}

void ObsWebSocketAdapter::onEvent(const QJsonObject &data)
{
    const QString type = data.value(QStringLiteral("eventType")).toString();
    const QJsonObject event = data.value(QStringLiteral("eventData")).toObject();

    if (type == QLatin1String("StreamStateChanged")) {
        m_streamKnown = true;
        m_streamActive = event.value(QStringLiteral("outputActive")).toBool();
        logInfo(kCategory, m_streamActive ? tr("OBS signale : flux démarré.") : tr("OBS signale : flux arrêté."));
        emit statusChanged();
    } else if (type == QLatin1String("RecordStateChanged")) {
        m_recordKnown = true;
        m_recordActive = event.value(QStringLiteral("outputActive")).toBool();
        logInfo(kCategory, m_recordActive ? tr("OBS signale : enregistrement démarré.")
                                          : tr("OBS signale : enregistrement arrêté."));
        emit statusChanged();
    } else if (type == QLatin1String("CurrentProgramSceneChanged")) {
        m_currentScene = event.value(QStringLiteral("sceneName")).toString();
        emit statusChanged();
    }
}

void ObsWebSocketAdapter::onResponse(const QJsonObject &data)
{
    const QString id = data.value(QStringLiteral("requestId")).toString();
    const auto it = m_pending.find(id);
    if (it == m_pending.end())
        return;  // réponse tardive à une requête déjà déclarée en échec

    PendingRequest pending = it.value();
    m_pending.erase(it);
    pending.timer->stop();
    pending.timer->deleteLater();

    const QJsonObject status = data.value(QStringLiteral("requestStatus")).toObject();
    const bool ok = status.value(QStringLiteral("result")).toBool();
    QString comment = status.value(QStringLiteral("comment")).toString();
    if (!ok && comment.isEmpty())
        comment = tr("code %1").arg(status.value(QStringLiteral("code")).toInt());

    pending.handler(ok, data.value(QStringLiteral("responseData")).toObject(), comment);
}

} // namespace lyne
