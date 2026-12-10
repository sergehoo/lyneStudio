#include "control/LocalControlServer.h"

#include "core/Journal.h"
#include "presentation/LiveSession.h"

#include <QHostInfo>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QUuid>
#include <QWebSocket>
#include <QWebSocketServer>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("contrôle");
constexpr int kMaxClients = 16;
constexpr int kGlobalFailureLimit = 10;
constexpr int kLockoutSeconds = 60;

QString randomDigits(int count)
{
    QString code;
    code.reserve(count);
    for (int i = 0; i < count; ++i)
        code.append(QChar(u'0' + QRandomGenerator::system()->bounded(10)));
    return code;
}

QString randomToken()
{
    QByteArray bytes(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(bytes.data()), bytes.size() / 4);
    return QString::fromLatin1(bytes.toHex());
}

QString sanitizeName(const QString &raw)
{
    QString name;
    for (const QChar c : raw.trimmed()) {
        if (c.isPrint())
            name.append(c);
        if (name.size() >= 40)
            break;
    }
    return name.isEmpty() ? QObject::tr("Appareil sans nom") : name;
}

QStringList lanAddresses()
{
    QStringList result;
    const auto addresses = QNetworkInterface::allAddresses();
    for (const QHostAddress &address : addresses) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback())
            result << address.toString();
    }
    return result;
}

// Une page web ouverte sur le poste ne doit pas pouvoir piloter la régie :
// on n'accepte une origine de navigateur que si elle désigne ce poste.
bool isAllowedOrigin(const QString &origin)
{
    if (origin.isEmpty() || origin == QLatin1String("null"))
        return origin.isEmpty();
    const QString host = QUrl(origin).host();
    if (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1"))
        return true;
    return lanAddresses().contains(host);
}
} // namespace

LocalControlServer::LocalControlServer(LiveSession *live, QObject *parent)
    : QObject(parent)
    , m_live(live)
{
    connect(m_live, &LiveSession::changed, this, &LocalControlServer::broadcastState);

    m_pairingTimer.setInterval(1000);
    connect(&m_pairingTimer, &QTimer::timeout, this, [this] {
        if (QDateTime::currentDateTime() >= m_pairingExpiry)
            renewPairingCode();
        emit pairingTick();
    });
}

LocalControlServer::~LocalControlServer()
{
    stop();
}

bool LocalControlServer::isListening() const
{
    return m_server && m_server->isListening();
}

int LocalControlServer::port() const
{
    return isListening() ? m_server->serverPort() : 0;
}

QString LocalControlServer::address() const
{
    if (!isListening())
        return {};
    QString host = QStringLiteral("127.0.0.1");
    if (m_lan) {
        const QStringList addresses = lanAddresses();
        if (!addresses.isEmpty())
            host = addresses.constFirst();
    }
    return QStringLiteral("ws://%1:%2").arg(host).arg(port());
}

int LocalControlServer::pairingSecondsLeft() const
{
    if (!isListening() || m_pairingCode.isEmpty())
        return 0;
    return int(qMax<qint64>(0, QDateTime::currentDateTime().secsTo(m_pairingExpiry)));
}

QVariantList LocalControlServer::sessions() const
{
    QVariantList list;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        const Client &client = it.value();
        list.append(QVariantMap {
            { QStringLiteral("sessionId"), client.sessionId },
            { QStringLiteral("name"), client.authenticated ? client.name : tr("Connexion non jumelée") },
            { QStringLiteral("address"), it.key()->peerAddress().toString() },
            { QStringLiteral("since"), client.since.toString(QStringLiteral("HH:mm:ss")) },
            { QStringLiteral("authenticated"), client.authenticated },
        });
    }
    return list;
}

int LocalControlServer::sessionCount() const
{
    int count = 0;
    for (const Client &client : m_clients) {
        if (client.authenticated)
            ++count;
    }
    return count;
}

bool LocalControlServer::start(int port, bool lan)
{
    stop();

    m_lan = lan;
    m_errorText.clear();
    m_server = new QWebSocketServer(QStringLiteral("Lyne Studio"), QWebSocketServer::NonSecureMode, this);
    m_server->setMaxPendingConnections(kMaxClients);
    connect(m_server, &QWebSocketServer::newConnection, this, &LocalControlServer::onNewConnection);

    const QHostAddress bindAddress = lan ? QHostAddress(QHostAddress::AnyIPv4) : QHostAddress(QHostAddress::LocalHost);
    if (!m_server->listen(bindAddress, quint16(port))) {
        m_errorText = tr("Impossible d'écouter sur le port %1 : %2").arg(port).arg(m_server->errorString());
        logError(kCategory, m_errorText);
        m_server->deleteLater();
        m_server = nullptr;
        emit listeningChanged();
        return false;
    }

    m_globalPairingFailures = 0;
    renewPairingCode();
    m_pairingTimer.start();

    logInfo(kCategory, lan ? tr("Serveur de contrôle à l'écoute sur le réseau local : %1").arg(address())
                           : tr("Serveur de contrôle à l'écoute sur ce poste uniquement : %1").arg(address()));
    emit listeningChanged();
    return true;
}

void LocalControlServer::stop()
{
    if (!m_server)
        return;

    m_pairingTimer.stop();

    const auto sockets = m_clients.keys();
    for (QWebSocket *socket : sockets) {
        socket->disconnect(this);
        socket->close(QWebSocketProtocol::CloseCodeGoingAway, tr("Serveur arrêté"));
        socket->deleteLater();
    }
    m_clients.clear();
    m_tokens.clear();
    m_pairingCode.clear();

    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;

    logInfo(kCategory, tr("Serveur de contrôle arrêté ; toutes les sessions sont révoquées."));
    emit listeningChanged();
    emit pairingChanged();
    emit sessionsChanged();
}

void LocalControlServer::renewPairingCode()
{
    m_pairingCode = randomDigits(6);
    m_pairingExpiry = QDateTime::currentDateTime().addSecs(kPairingValiditySeconds);
    m_globalPairingFailures = 0;
    emit pairingChanged();
    emit pairingTick();
}

void LocalControlServer::revokeSession(const QString &sessionId)
{
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().sessionId != sessionId)
            continue;
        QWebSocket *socket = it.key();
        const QString name = it.value().name;
        m_tokens.remove(it.value().token);
        send(socket, { { QStringLiteral("type"), QStringLiteral("revoked") } });
        socket->close(QWebSocketProtocol::CloseCodePolicyViolated, tr("Session révoquée"));
        logWarning(kCategory, tr("Session révoquée par l'opérateur : %1").arg(name));
        return;  // onDisconnected retire l'entrée
    }
}

void LocalControlServer::revokeAll()
{
    m_tokens.clear();
    const auto sockets = m_clients.keys();
    for (QWebSocket *socket : sockets) {
        send(socket, { { QStringLiteral("type"), QStringLiteral("revoked") } });
        socket->close(QWebSocketProtocol::CloseCodePolicyViolated, tr("Session révoquée"));
    }
    renewPairingCode();
    logWarning(kCategory, tr("Toutes les sessions de télécommande ont été révoquées."));
}

void LocalControlServer::onNewConnection()
{
    while (QWebSocket *socket = m_server->nextPendingConnection()) {
        if (!isAllowedOrigin(socket->origin())) {
            logWarning(kCategory, tr("Connexion refusée : origine web non autorisée (%1).").arg(socket->origin()));
            socket->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("origin"));
            socket->deleteLater();
            continue;
        }
        if (m_clients.size() >= kMaxClients) {
            // 1013 « Try Again Later » (registre IANA des codes de fermeture WebSocket).
            socket->close(QWebSocketProtocol::CloseCode(1013), QStringLiteral("busy"));
            socket->deleteLater();
            continue;
        }

        socket->setMaxAllowedIncomingMessageSize(kMaxMessageBytes);

        Client client;
        client.sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        client.since = QDateTime::currentDateTime();
        m_clients.insert(socket, client);

        connect(socket, &QWebSocket::textMessageReceived, this,
                [this, socket](const QString &text) { onTextMessage(socket, text); });
        connect(socket, &QWebSocket::disconnected, this, [this, socket] { onDisconnected(socket); });

        send(socket, {
            { QStringLiteral("type"), QStringLiteral("hello") },
            { QStringLiteral("protocol"), QStringLiteral("lyne-control") },
            { QStringLiteral("version"), kProtocolVersion },
            { QStringLiteral("station"), QHostInfo::localHostName() },
            { QStringLiteral("pairingRequired"), true },
        });
        emit sessionsChanged();
    }
}

void LocalControlServer::onDisconnected(QWebSocket *socket)
{
    const auto it = m_clients.find(socket);
    if (it != m_clients.end()) {
        if (it.value().authenticated)
            logInfo(kCategory, tr("Télécommande déconnectée : %1").arg(it.value().name));
        m_clients.erase(it);
        emit sessionsChanged();
    }
    socket->deleteLater();
}

void LocalControlServer::send(QWebSocket *socket, const QJsonObject &message)
{
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void LocalControlServer::sendError(QWebSocket *socket, const QString &code, const QString &message, const QString &id)
{
    QJsonObject error {
        { QStringLiteral("code"), code },
        { QStringLiteral("message"), message },
    };
    if (id.isEmpty()) {
        send(socket, { { QStringLiteral("type"), QStringLiteral("error") }, { QStringLiteral("error"), error } });
    } else {
        send(socket, {
            { QStringLiteral("type"), QStringLiteral("result") },
            { QStringLiteral("id"), id },
            { QStringLiteral("ok"), false },
            { QStringLiteral("error"), error },
        });
    }
}

void LocalControlServer::onTextMessage(QWebSocket *socket, const QString &text)
{
    if (!m_clients.contains(socket))
        return;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        sendError(socket, QStringLiteral("bad_message"), tr("Message JSON invalide."));
        return;
    }

    const QJsonObject message = document.object();
    const QString type = message.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("ping")) {
        send(socket, { { QStringLiteral("type"), QStringLiteral("pong") } });
    } else if (type == QLatin1String("pair")) {
        handlePair(socket, message);
    } else if (type == QLatin1String("auth")) {
        handleAuth(socket, message);
    } else if (type == QLatin1String("command")) {
        handleCommand(socket, message);
    } else {
        sendError(socket, QStringLiteral("unknown_type"), tr("Type de message inconnu."));
    }
}

void LocalControlServer::registerPairingFailure(QWebSocket *socket, const QString &reason)
{
    Client &client = m_clients[socket];
    ++client.pairingFailures;
    ++m_globalPairingFailures;

    logWarning(kCategory, tr("Jumelage refusé (%1) depuis %2.").arg(reason, socket->peerAddress().toString()));

    if (m_globalPairingFailures >= kGlobalFailureLimit) {
        // Trop d'échecs : le code courant est abandonné et le jumelage est
        // suspendu le temps d'un délai de garde.
        m_pairingCode.clear();
        m_pairingExpiry = QDateTime::currentDateTime().addSecs(kLockoutSeconds);
        m_globalPairingFailures = 0;
        logError(kCategory, tr("Trop de tentatives de jumelage échouées : jumelage suspendu %1 s.").arg(kLockoutSeconds));
        emit pairingChanged();
    }

    if (client.pairingFailures >= kMaxPairingFailuresPerSocket)
        socket->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("pairing"));
}

void LocalControlServer::handlePair(QWebSocket *socket, const QJsonObject &message)
{
    Client &client = m_clients[socket];
    if (client.authenticated) {
        sendError(socket, QStringLiteral("already_paired"), tr("Cette connexion est déjà jumelée."));
        return;
    }

    if (m_pairingCode.isEmpty()) {
        sendError(socket, QStringLiteral("pairing_locked"), tr("Jumelage momentanément suspendu. Réessayez dans un instant."));
        return;
    }

    const QString code = message.value(QStringLiteral("code")).toString();
    const bool expired = QDateTime::currentDateTime() >= m_pairingExpiry;
    if (expired || code.size() != m_pairingCode.size() || code != m_pairingCode) {
        sendError(socket, QStringLiteral("pairing_failed"), tr("Code de jumelage incorrect ou expiré."));
        registerPairingFailure(socket, expired ? tr("code expiré") : tr("code incorrect"));
        return;
    }

    client.authenticated = true;
    client.name = sanitizeName(message.value(QStringLiteral("name")).toString());
    client.token = randomToken();
    m_tokens.insert(client.token, client.name);

    send(socket, {
        { QStringLiteral("type"), QStringLiteral("paired") },
        { QStringLiteral("sessionId"), client.sessionId },
        { QStringLiteral("token"), client.token },
        { QStringLiteral("state"), m_live->snapshot() },
    });

    logInfo(kCategory, tr("Télécommande jumelée : %1 (%2)").arg(client.name, socket->peerAddress().toString()));

    // Un code ne sert qu'une fois.
    renewPairingCode();
    emit sessionsChanged();
}

void LocalControlServer::handleAuth(QWebSocket *socket, const QJsonObject &message)
{
    Client &client = m_clients[socket];
    const QString token = message.value(QStringLiteral("token")).toString();
    const auto it = m_tokens.constFind(token);
    if (token.isEmpty() || it == m_tokens.constEnd()) {
        sendError(socket, QStringLiteral("auth_failed"), tr("Jeton de session inconnu ou révoqué."));
        registerPairingFailure(socket, tr("jeton refusé"));
        return;
    }

    client.authenticated = true;
    client.token = token;
    client.name = it.value();

    send(socket, {
        { QStringLiteral("type"), QStringLiteral("authenticated") },
        { QStringLiteral("sessionId"), client.sessionId },
        { QStringLiteral("state"), m_live->snapshot() },
    });
    logInfo(kCategory, tr("Télécommande reconnectée : %1").arg(client.name));
    emit sessionsChanged();
}

void LocalControlServer::handleCommand(QWebSocket *socket, const QJsonObject &message)
{
    const Client &client = m_clients[socket];
    const QString id = message.value(QStringLiteral("id")).toVariant().toString();
    const QString name = message.value(QStringLiteral("name")).toString();

    if (!client.authenticated) {
        sendError(socket, QStringLiteral("not_paired"), tr("Jumelage requis avant toute commande."), id.isEmpty() ? QStringLiteral("?") : id);
        logWarning(kCategory, tr("Commande « %1 » refusée : connexion non jumelée.").arg(name));
        return;
    }

    QString errorCode;
    QString errorMessage;
    const bool ok = executeCommand(name, message.value(QStringLiteral("args")).toObject(), &errorCode, &errorMessage);

    m_lastCommand = ok ? tr("%1 — %2 : exécutée").arg(client.name, name)
                       : tr("%1 — %2 : refusée (%3)").arg(client.name, name, errorMessage);
    emit lastCommandChanged();

    if (ok) {
        logInfo(kCategory, tr("Télécommande « %1 » : %2 → exécutée.").arg(client.name, name));
        send(socket, {
            { QStringLiteral("type"), QStringLiteral("result") },
            { QStringLiteral("id"), id },
            { QStringLiteral("ok"), true },
            { QStringLiteral("state"), m_live->snapshot() },
        });
    } else {
        logWarning(kCategory, tr("Télécommande « %1 » : %2 → refusée (%3).").arg(client.name, name, errorMessage));
        sendError(socket, errorCode, errorMessage, id.isEmpty() ? QStringLiteral("?") : id);
    }
}

bool LocalControlServer::executeCommand(const QString &name, const QJsonObject &args, QString *errorCode, QString *errorMessage)
{
    const auto fail = [&](const char *code, const QString &message) {
        *errorCode = QString::fromLatin1(code);
        *errorMessage = message;
        return false;
    };

    // Lit un booléen optionnel : absent → bascule de l'état courant.
    const auto wanted = [&](bool current) {
        const QJsonValue on = args.value(QStringLiteral("on"));
        return on.isBool() ? on.toBool() : !current;
    };

    if (name == QLatin1String("state.get"))
        return true;

    if (!m_live->isServiceOpen())
        return fail("no_service", tr("aucun service ouvert sur le poste de régie"));

    if (name == QLatin1String("service.start"))
        return m_live->start() ? true : fail("empty_rundown", tr("le déroulé ne contient aucune diapositive"));

    if (name == QLatin1String("slide.next"))
        return m_live->next() ? true : fail("at_end", tr("dernière diapositive déjà affichée"));

    if (name == QLatin1String("slide.previous"))
        return m_live->previous() ? true : fail("at_start", tr("première diapositive déjà affichée"));

    if (name == QLatin1String("slide.goto")) {
        const QJsonValue item = args.value(QStringLiteral("item"));
        const QJsonValue slide = args.value(QStringLiteral("slide"));
        if (!item.isDouble())
            return fail("bad_arguments", tr("argument « item » manquant"));
        return m_live->goTo(item.toInt(-1), slide.isDouble() ? slide.toInt(-1) : 0)
            ? true
            : fail("out_of_range", tr("élément ou diapositive inexistant"));
    }

    if (name == QLatin1String("output.black")) {
        m_live->setBlack(wanted(m_live->isBlack()));
        return true;
    }

    if (name == QLatin1String("output.safety")) {
        m_live->setSafety(wanted(m_live->isSafety()));
        return true;
    }

    if (name == QLatin1String("output.clearText")) {
        m_live->setTextCleared(wanted(m_live->isTextCleared()));
        return true;
    }

    if (name == QLatin1String("output.clearMedia")) {
        m_live->setMediaCleared(wanted(m_live->isMediaCleared()));
        return true;
    }

    if (name == QLatin1String("output.clearAll")) {
        m_live->clearAll();
        return true;
    }

    return fail("unknown_command", tr("commande inconnue"));
}

void LocalControlServer::broadcastState()
{
    if (m_clients.isEmpty())
        return;

    // La session signale aussi les changements de sélection de l'opérateur,
    // qui ne concernent pas les télécommandes : on ne diffuse que si l'état
    // publié a réellement changé.
    const QJsonObject state = m_live->snapshot();
    if (state == m_lastBroadcast)
        return;
    m_lastBroadcast = state;

    const QJsonObject message {
        { QStringLiteral("type"), QStringLiteral("state") },
        { QStringLiteral("state"), state },
    };
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (it.value().authenticated)
            send(it.key(), message);
    }
}

} // namespace lyne
