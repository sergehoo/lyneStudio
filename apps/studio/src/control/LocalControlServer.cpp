#include "control/LocalControlServer.h"

#include "app/AirStatus.h"
#include "control/RemoteHttpServer.h"
#include "core/EcdsaP256.h"
#include "core/Journal.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "presentation/LiveSession.h"

#include <QCryptographicHash>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSslServer>
#include <QUuid>
#include <QWebSocket>
#include <QWebSocketServer>

namespace lyne {

namespace {

const QString kCategory = QStringLiteral("contrôle");
const QString kTlsSetting = QStringLiteral("remote.tls");
const QString kInstallationSetting = QStringLiteral("installation.id");

const QString kOperator = QStringLiteral("operator");
const QString kAssistant = QStringLiteral("assistant");
const QString kViewer = QStringLiteral("viewer");

QDateTime nowUtc()
{
    return QDateTime::currentDateTimeUtc();
}

QString newUuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QByteArray randomBytes(int count)
{
    QByteArray bytes(count, Qt::Uninitialized);
    for (int i = 0; i < count; ++i)
        bytes[i] = char(QRandomGenerator::system()->bounded(256));
    return bytes;
}

QString randomDigits(int count)
{
    QString code;
    for (int i = 0; i < count; ++i)
        code.append(QChar(u'0' + QRandomGenerator::system()->bounded(10)));
    return code;
}

QString base64url(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QByteArray fromBase64url(const QString &text)
{
    const auto decoded = QByteArray::fromBase64Encoding(text.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
    return decoded ? decoded.decoded : QByteArray();
}

QString sha256Hex(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// Comparaison à durée indépendante du contenu.
bool constantTimeEquals(const QString &a, const QString &b)
{
    const QByteArray left = a.toUtf8();
    const QByteArray right = b.toUtf8();
    if (left.size() != right.size())
        return false;
    int difference = 0;
    for (qsizetype i = 0; i < left.size(); ++i)
        difference |= left.at(i) ^ right.at(i);
    return difference == 0;
}

QString codeHash(const QString &pairingId, const QString &code)
{
    return sha256Hex((pairingId + QLatin1Char(':') + code).toUtf8());
}

QString sanitizeName(const QString &raw, const QString &fallback)
{
    QString name;
    for (const QChar c : raw.trimmed()) {
        if (c.isPrint())
            name.append(c);
        if (name.size() >= 40)
            break;
    }
    return name.isEmpty() ? fallback : name;
}

// Message signé par l'appareil à l'authentification : il lie la signature à
// ce poste, à cet appareil, à cette connexion et à ce défi.
QByteArray authMessage(const QString &installationId, const QString &deviceId, const QString &connectionId, const QByteArray &nonce,
                       const QString &timestamp)
{
    return QStringLiteral("lyne-auth-v2\n%1\n%2\n%3\n%4\n%5")
        .arg(installationId, deviceId, connectionId, base64url(nonce), timestamp)
        .toUtf8();
}

// Message signé à la demande de jumelage : preuve que l'appareil détient la
// clé privée correspondant à la clé publique qu'il présente.
QByteArray pairMessage(const QString &installationId, const QString &connectionId, const QByteArray &nonce, const QString &publicKey)
{
    return QStringLiteral("lyne-pair-v2\n%1\n%2\n%3\n%4").arg(installationId, connectionId, base64url(nonce), publicKey).toUtf8();
}

QString localTime(const QDateTime &time)
{
    return time.isValid() ? time.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm")) : QString();
}

} // namespace

LocalControlServer::LocalControlServer(LiveSession *live, Library *library, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_library(library)
    , m_store(&library->database())
{
    connect(m_live, &LiveSession::changed, this, &LocalControlServer::refreshState);

    m_pairingTimer.setInterval(1000);
    connect(&m_pairingTimer, &QTimer::timeout, this, [this] {
        if (nowUtc() >= m_pairing.expiresAt)
            renewPairing();
        expirePendingRequests();
        emit pairingTick();
    });

    if (m_library->isOpen()) {
        m_installationId = m_library->setting(kInstallationSetting);
        if (m_installationId.isEmpty()) {
            m_installationId = newUuid();
            m_library->setSetting(kInstallationSetting, m_installationId);
        }
        // Remise en ordre après un éventuel arrêt brutal.
        m_store.closeDanglingSessions(nowUtc(), QStringLiteral("arrêt du poste"));
        m_store.expirePendings(nowUtc());
        m_store.purgePendings(nowUtc().addDays(-1));
    }
}

LocalControlServer::~LocalControlServer()
{
    stop();
}

void LocalControlServer::setMediaEngine(MediaEngine *media)
{
    m_media = media;
    if (!m_media)
        return;
    connect(m_media, &MediaEngine::stateChanged, this, &LocalControlServer::refreshState);
    connect(m_media, &MediaEngine::loadedChanged, this, &LocalControlServer::refreshState);
}

void LocalControlServer::setAirStatus(AirStatus *air)
{
    if (m_air)
        disconnect(m_air, nullptr, this, nullptr);
    m_air = air;
    if (m_air)
        connect(m_air, &AirStatus::changed, this, &LocalControlServer::refreshState);
}

void LocalControlServer::setHttpServer(RemoteHttpServer *http)
{
    m_http = http;
}

// --- Rôles et capacités --------------------------------------------------------------

QStringList LocalControlServer::allScopes()
{
    return { QStringLiteral("state.read"),   QStringLiteral("show.read"),     QStringLiteral("outputs.read"),
             QStringLiteral("show.navigate"), QStringLiteral("show.jump"),    QStringLiteral("output.black"),
             QStringLiteral("output.safety"), QStringLiteral("output.clear"), QStringLiteral("media.control") };
}

QStringList LocalControlServer::defaultScopes(const QString &role)
{
    const QStringList reading { QStringLiteral("state.read"), QStringLiteral("show.read"), QStringLiteral("outputs.read") };
    if (role == kViewer)
        return reading;
    if (role == kAssistant)
        return reading + QStringList { QStringLiteral("show.navigate"), QStringLiteral("output.black"), QStringLiteral("output.safety") };
    if (role == kOperator)
        return allScopes();
    return {};
}

QString LocalControlServer::roleLabel(const QString &role)
{
    if (role == kOperator)
        return tr("Régisseur");
    if (role == kAssistant)
        return tr("Assistant");
    if (role == kViewer)
        return tr("Lecture seule");
    return tr("Rôle inconnu");
}

QString LocalControlServer::scopeLabel(const QString &scope)
{
    static const QHash<QString, QString> labels {
        { QStringLiteral("state.read"), tr("Voir l'état du direct") },
        { QStringLiteral("show.read"), tr("Voir le déroulé et le texte") },
        { QStringLiteral("outputs.read"), tr("Voir l'état des sorties") },
        { QStringLiteral("show.navigate"), tr("Précédent et suivant") },
        { QStringLiteral("show.jump"), tr("Démarrer et aller à un élément") },
        { QStringLiteral("output.black"), tr("Écran noir") },
        { QStringLiteral("output.safety"), tr("Diapositive de sécurité") },
        { QStringLiteral("output.clear"), tr("Effacer texte et média") },
        { QStringLiteral("media.control"), tr("Lecture des médias") },
    };
    return labels.value(scope, scope);
}

QString LocalControlServer::requiredScope(const QString &command)
{
    static const QHash<QString, QString> scopes {
        { QStringLiteral("state.get"), QStringLiteral("state.read") },
        { QStringLiteral("show.next"), QStringLiteral("show.navigate") },
        { QStringLiteral("show.previous"), QStringLiteral("show.navigate") },
        { QStringLiteral("show.goto"), QStringLiteral("show.jump") },
        { QStringLiteral("show.start"), QStringLiteral("show.jump") },
        { QStringLiteral("output.black"), QStringLiteral("output.black") },
        { QStringLiteral("output.safety"), QStringLiteral("output.safety") },
        { QStringLiteral("output.clear_text"), QStringLiteral("output.clear") },
        { QStringLiteral("output.clear_media"), QStringLiteral("output.clear") },
        { QStringLiteral("output.clear_all"), QStringLiteral("output.clear") },
        { QStringLiteral("output.clear_announcements"), QStringLiteral("output.clear") },
        { QStringLiteral("media.play"), QStringLiteral("media.control") },
        { QStringLiteral("media.pause"), QStringLiteral("media.control") },
        { QStringLiteral("media.stop"), QStringLiteral("media.control") },
    };
    return scopes.value(command);
}

// --- Identité TLS ----------------------------------------------------------------------

bool LocalControlServer::isCryptoAvailable() const
{
    return EcdsaP256::isSupported() && QSslSocket::supportsSsl();
}

TlsLoadResult LocalControlServer::loadConfiguredTls() const
{
    const QJsonObject settings = m_library->settingObject(kTlsSetting);
    const QString certificate = settings.value(QStringLiteral("certificate")).toString();
    const QString key = settings.value(QStringLiteral("key")).toString();
    const QString host = settings.value(QStringLiteral("host")).toString();
    if (certificate.isEmpty() && key.isEmpty() && host.isEmpty()) {
        TlsLoadResult result;
        result.error = tr("aucun certificat n'est configuré pour ce poste.");
        return result;
    }
    return Tls::loadIdentity(certificate, key, host);
}

QVariantMap LocalControlServer::tlsStatus() const
{
    const QJsonObject settings = m_library->settingObject(kTlsSetting);
    const bool configured = !settings.isEmpty();
    const TlsLoadResult result = loadConfiguredTls();
    return {
        { QStringLiteral("configured"), configured },
        { QStringLiteral("ok"), result.ok() },
        { QStringLiteral("error"), configured ? result.error : QString() },
        { QStringLiteral("warnings"), result.warnings },
        { QStringLiteral("description"), result.identity.description() },
        { QStringLiteral("certificatePath"), settings.value(QStringLiteral("certificate")).toString() },
        { QStringLiteral("keyPath"), settings.value(QStringLiteral("key")).toString() },
        { QStringLiteral("hostName"), settings.value(QStringLiteral("host")).toString() },
    };
}

bool LocalControlServer::isLanAvailable() const
{
    return isCryptoAvailable() && loadConfiguredTls().ok();
}

QString LocalControlServer::lanUnavailableReason() const
{
    if (!QSslSocket::supportsSsl())
        return tr("Cette installation de Qt n'a pas de prise en charge TLS.");
    if (!EcdsaP256::isSupported())
        return tr("La vérification des signatures d'appareils n'est pas disponible sur cette plateforme.");
    const TlsLoadResult result = loadConfiguredTls();
    if (result.ok())
        return {};
    return tr("Liaison chiffrée non disponible : %1 Lyne n'ouvre jamais le réseau local en clair.").arg(result.error);
}

QVariantMap LocalControlServer::setTlsFiles(const QString &certificatePath, const QString &keyPath, const QString &hostName)
{
    TlsLoadResult result = Tls::loadIdentity(certificatePath.trimmed(), keyPath.trimmed(), hostName);
    if (result.ok()) {
        // Essai réel, comme le ferait un navigateur de ce poste : chaîne, nom, dates, clé.
        QSslServer probe;
        probe.setSslConfiguration(result.identity.serverConfiguration());
        if (!probe.listen(QHostAddress::LocalHost, 0)) {
            result.error = tr("Essai impossible : %1").arg(probe.errorString());
        } else {
            const QString failure = Tls::selfCheck(result.identity, probe.serverPort(), m_extraAnchors);
            if (!failure.isEmpty())
                result.error = tr("Ce poste lui-même ne valide pas ce certificat (%1). Les téléphones ne l'accepteraient pas non plus.").arg(failure);
        }
    }

    const bool ok = result.error.isEmpty() && result.identity.isValid();
    if (ok) {
        m_library->setSettingObject(kTlsSetting, {
            { QStringLiteral("certificate"), certificatePath.trimmed() },
            { QStringLiteral("key"), keyPath.trimmed() },
            { QStringLiteral("host"), result.identity.hostName },
        });
        logInfo(kCategory, tr("Certificat du poste configuré pour « %1 ».").arg(result.identity.hostName));
        emit tlsChanged();
    } else {
        logWarning(kCategory, tr("Certificat refusé : %1").arg(result.error));
    }
    return {
        { QStringLiteral("ok"), ok },
        { QStringLiteral("error"), result.error },
        { QStringLiteral("warnings"), result.warnings },
    };
}

void LocalControlServer::clearTls()
{
    m_library->setSettingObject(kTlsSetting, {});
    logInfo(kCategory, tr("Certificat du poste retiré : l'ouverture au réseau local est indisponible."));
    emit tlsChanged();
}

// --- État du serveur ---------------------------------------------------------------------

bool LocalControlServer::isListening() const
{
    return m_server && m_server->isListening();
}

int LocalControlServer::port() const
{
    return isListening() ? m_server->serverPort() : 0;
}

QString LocalControlServer::hostAddress() const
{
    return m_lan ? m_tls.hostName : QStringLiteral("127.0.0.1");
}

QString LocalControlServer::address() const
{
    if (!isListening())
        return {};
    return QStringLiteral("%1://%2:%3").arg(m_lan ? QStringLiteral("wss") : QStringLiteral("ws"), hostAddress()).arg(port());
}

bool LocalControlServer::isRemoteAvailable() const
{
    return isListening() && m_http && m_http->isListening();
}

QString LocalControlServer::remoteUrl() const
{
    if (!isRemoteAvailable())
        return {};
    return QStringLiteral("%1://%2:%3/").arg(m_lan ? QStringLiteral("https") : QStringLiteral("http"), hostAddress()).arg(m_http->port());
}

QString LocalControlServer::remoteStatus() const
{
    if (!m_http || !m_http->hasContent())
        return tr("La page Lyne Remote n'est pas incluse dans cette installation (voir docs/installation.md). "
                  "Le serveur de contrôle reste utilisable par un client compatible.");
    if (isListening() && !m_http->isListening())
        return m_http->errorText();
    return {};
}

// Le secret voyage dans le fragment de l'adresse : il n'est envoyé ni au
// serveur HTTP ni dans un référent, et n'est écrit dans aucun journal.
QString LocalControlServer::pairingUrl() const
{
    if (!isRemoteAvailable() || m_pairing.id.isEmpty())
        return {};
    return QStringLiteral("%1#v=%2&i=%3&p=%4&s=%5").arg(remoteUrl()).arg(kProtocolVersion).arg(m_installationId, m_pairing.id, m_pairing.secret);
}

int LocalControlServer::pairingSecondsLeft() const
{
    if (!isListening() || m_pairing.id.isEmpty())
        return 0;
    return int(qMax<qint64>(0, nowUtc().secsTo(m_pairing.expiresAt)));
}

QVariantList LocalControlServer::pendingRequests() const
{
    QVariantList list;
    for (const Client &client : m_clients) {
        if (client.pairingId.isEmpty())
            continue;
        list.append(QVariantMap {
            { QStringLiteral("pairingId"), client.pairingId },
            { QStringLiteral("name"), client.requestedName },
            { QStringLiteral("platform"), client.requestedPlatform },
            { QStringLiteral("address"), client.address },
            { QStringLiteral("since"), client.requestedAt.toLocalTime().toString(QStringLiteral("HH:mm:ss")) },
        });
    }
    return list;
}

QVariantList LocalControlServer::devices() const
{
    QVariantList list;
    const QList<PairedDevice> stored = m_store.devices(m_installationId, true);
    for (const PairedDevice &device : stored) {
        QString address;
        bool connected = false;
        for (const Client &client : m_clients) {
            if (client.authenticated && client.deviceId == device.id) {
                connected = true;
                address = client.address;
            }
        }
        QStringList scopeLabels;
        for (const QString &scope : device.scopes)
            scopeLabels << scopeLabel(scope);
        QStringList sorted = device.scopes;
        QStringList expected = defaultScopes(device.role);
        sorted.sort();
        expected.sort();
        list.append(QVariantMap {
            { QStringLiteral("id"), device.id },
            { QStringLiteral("name"), device.name },
            { QStringLiteral("platform"), device.platform },
            { QStringLiteral("role"), device.role },
            { QStringLiteral("roleLabel"), roleLabel(device.role) + (sorted == expected ? QString() : tr(" (personnalisé)")) },
            { QStringLiteral("scopes"), device.scopes },
            { QStringLiteral("scopeLabels"), scopeLabels },
            { QStringLiteral("active"), device.isActive() },
            { QStringLiteral("connected"), connected },
            { QStringLiteral("address"), address },
            { QStringLiteral("pairedAt"), localTime(device.pairedAt) },
            { QStringLiteral("lastSeen"), localTime(device.lastSeenAt) },
            { QStringLiteral("revokedAt"), localTime(device.revokedAt) },
        });
    }
    return list;
}

int LocalControlServer::deviceCount() const
{
    return int(m_store.devices(m_installationId, false).size());
}

int LocalControlServer::sessionCount() const
{
    int count = 0;
    for (const Client &client : m_clients)
        count += client.authenticated ? 1 : 0;
    return count;
}

// --- Démarrage et arrêt ---------------------------------------------------------------------

bool LocalControlServer::start(int port, bool lan)
{
    stop();
    m_errorText.clear();

    const auto fail = [this](const QString &message) {
        m_errorText = message;
        logError(kCategory, message);
        emit listeningChanged();
        return false;
    };

    if (!m_library->isOpen())
        return fail(tr("Bibliothèque locale indisponible : les télécommandes ne peuvent pas être gérées."));
    if (!EcdsaP256::isSupported())
        return fail(tr("La vérification des signatures d'appareils n'est pas disponible sur cette plateforme : "
                       "la télécommande reste fermée plutôt que mal protégée."));

    TlsIdentity identity;
    if (lan) {
        const TlsLoadResult tls = loadConfiguredTls();
        if (!tls.ok())
            return fail(tr("Ouverture au réseau local indisponible : %1 Aucune liaison en clair n'est proposée à la place.").arg(tls.error));
        identity = tls.identity;
    }

    m_server = new QWebSocketServer(QStringLiteral("Lyne Studio"),
                                    lan ? QWebSocketServer::SecureMode : QWebSocketServer::NonSecureMode, this);
    if (lan)
        m_server->setSslConfiguration(identity.serverConfiguration());
    m_server->setMaxPendingConnections(kMaxClients);
    connect(m_server, &QWebSocketServer::newConnection, this, &LocalControlServer::onNewConnection);

    const QHostAddress bindAddress = lan ? QHostAddress(QHostAddress::AnyIPv4) : QHostAddress(QHostAddress::LocalHost);
    if (!m_server->listen(bindAddress, quint16(port))) {
        const QString reason = m_server->errorString();
        m_server->deleteLater();
        m_server = nullptr;
        return fail(tr("Impossible d'écouter sur le port %1 : %2").arg(port).arg(reason));
    }

    if (lan) {
        // Avant d'accepter quiconque : ce poste se connecte à lui-même avec la
        // vérification complète qu'appliquera un navigateur.
        const QString failure = Tls::selfCheck(identity, m_server->serverPort(), m_extraAnchors);
        if (!failure.isEmpty()) {
            m_server->close();
            m_server->deleteLater();
            m_server = nullptr;
            return fail(tr("Le certificat du poste n'est pas utilisable (%1). Le réseau local reste fermé, sans repli en clair.").arg(failure));
        }
    }
    m_lan = lan;
    m_tls = identity;

    // La page de la télécommande est servie sur le port suivant, par le même transport.
    if (m_http && m_http->hasContent()) {
        m_http->setConfig({
            { QStringLiteral("app"), QStringLiteral("lyne-remote") },
            { QStringLiteral("protocol"), QStringLiteral("lyne-control") },
            { QStringLiteral("protocol_version"), kProtocolVersion },
            { QStringLiteral("ws_port"), int(m_server->serverPort()) },
            { QStringLiteral("secure"), lan },
            { QStringLiteral("installation_id"), m_installationId },
            { QStringLiteral("station"), QHostInfo::localHostName() },
        });
        m_http->setControlOrigin(address());
        if (m_http->start(port == 0 ? 0 : port + 1, lan ? &m_tls : nullptr)) {
            const int httpPort = m_http->port();
            QStringList hosts;
            if (lan) {
                hosts << QStringLiteral("%1:%2").arg(m_tls.hostName).arg(httpPort);
            } else {
                for (const char *name : { "127.0.0.1", "localhost", "[::1]" })
                    hosts << QStringLiteral("%1:%2").arg(QLatin1String(name)).arg(httpPort);
            }
            m_http->setAllowedHosts(hosts);
        } else {
            logWarning(kCategory, tr("Lyne Remote n'est pas servie : %1").arg(m_http->errorText()));
        }
    }

    m_lastState = fullState();
    m_stateRevision = 1;
    renewPairing();
    m_pairingTimer.start();

    logInfo(kCategory, lan ? tr("Serveur de contrôle à l'écoute sur le réseau local, liaison chiffrée : %1").arg(address())
                           : tr("Serveur de contrôle à l'écoute sur ce poste uniquement : %1").arg(address()));
    emit listeningChanged();
    emit devicesChanged();
    return true;
}

void LocalControlServer::stop()
{
    if (!m_server)
        return;

    m_pairingTimer.stop();

    const auto sockets = m_clients.keys();
    for (QWebSocket *socket : sockets) {
        const Client client = m_clients.value(socket);
        if (client.authenticated)
            m_store.closeSession(client.sessionId, nowUtc(), QStringLiteral("arrêt du serveur"));
        if (!client.pairingId.isEmpty())
            m_store.setPendingStatus(client.pairingId, QStringLiteral("expired"));
        socket->disconnect(this);
        socket->close(QWebSocketProtocol::CloseCodeGoingAway, QStringLiteral("server stopped"));
        socket->deleteLater();
    }
    m_clients.clear();
    m_queue.clear();
    if (!m_pairing.id.isEmpty())
        m_store.setPendingStatus(m_pairing.id, QStringLiteral("superseded"));
    m_pairing = {};
    m_lastState = {};

    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    if (m_http)
        m_http->stop();
    m_lan = false;
    m_tls = {};

    logInfo(kCategory, tr("Serveur de contrôle arrêté. Les appareils jumelés restent autorisés pour le prochain démarrage."));
    emit listeningChanged();
    emit pairingChanged();
    emit sessionsChanged();
    emit devicesChanged();
}

// --- Jumelage ---------------------------------------------------------------------------------

void LocalControlServer::renewPairing()
{
    if (!m_pairing.id.isEmpty() && m_store.pending(m_pairing.id).status == QLatin1String("pending"))
        m_store.setPendingStatus(m_pairing.id, QStringLiteral("superseded"));
    m_pairing = {};

    if (isListening()) {
        m_pairing.id = base64url(randomBytes(16));
        m_pairing.secret = base64url(randomBytes(16));  // 128 bits
        m_pairing.code = randomDigits(6);
        m_pairing.expiresAt = nowUtc().addSecs(kPairingValiditySeconds);

        PendingPairing row;
        row.id = m_pairing.id;
        row.secretHash = sha256Hex(m_pairing.secret.toUtf8());
        row.codeHash = codeHash(m_pairing.id, m_pairing.code);
        row.createdAt = nowUtc();
        row.expiresAt = m_pairing.expiresAt;
        if (!m_store.insertPending(row)) {
            logError(kCategory, tr("Jumelage indisponible : %1").arg(m_store.lastError()));
            m_pairing = {};
        }
    }
    emit pairingChanged();
    emit pairingTick();
}

QWebSocket *LocalControlServer::socketForPairing(const QString &pairingId) const
{
    if (pairingId.isEmpty())
        return nullptr;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (it.value().pairingId == pairingId)
            return it.key();
    }
    return nullptr;
}

void LocalControlServer::pairingFailed(QWebSocket *socket, bool countAttempt)
{
    const QString address = m_clients.value(socket).address;
    if (countAttempt && !m_pairing.id.isEmpty()) {
        const int attempts = m_store.incrementPendingAttempts(m_pairing.id);
        if (attempts >= kMaxPairingAttempts) {
            // Trop d'essais sur ce jumelage : il est abandonné et un autre le remplace.
            m_store.setPendingStatus(m_pairing.id, QStringLiteral("locked"));
            m_pairing.id.clear();
            logError(kCategory, tr("Jumelage verrouillé après %1 essais refusés ; un nouveau code est proposé.").arg(attempts));
            audit(QString(), QStringLiteral("pairing.locked"), QStringLiteral("locked"), { { QStringLiteral("address"), address } });
            renewPairing();
        }
    }
    logWarning(kCategory, tr("Demande de jumelage refusée depuis %1.").arg(address));
    sendError(socket, QStringLiteral("pairing_failed"), tr("Code ou QR code incorrect ou expiré."));
}

void LocalControlServer::handlePairRequest(QWebSocket *socket, const QJsonObject &message)
{
    Client &client = m_clients[socket];
    if (client.authenticated) {
        sendError(socket, QStringLiteral("already_paired"), tr("Cette connexion est déjà autorisée."));
        return;
    }
    if (!client.pairingId.isEmpty()) {
        send(socket, { { QStringLiteral("type"), QStringLiteral("pair.pending") }, { QStringLiteral("pairing_id"), client.pairingId } });
        return;
    }
    if (!m_pairingLimiter.allow(client.address)) {
        logWarning(kCategory, tr("Trop de demandes de jumelage depuis %1 : adresse mise en attente.").arg(client.address));
        closeClient(socket, QStringLiteral("rate limited"),
                    { { QStringLiteral("type"), QStringLiteral("error") },
                      { QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), QStringLiteral("rate_limited") },
                                                               { QStringLiteral("message"), tr("Trop d'essais depuis cet appareil. Réessayez dans quelques minutes.") } } } });
        return;
    }
    if (m_pairing.id.isEmpty() || nowUtc() >= m_pairing.expiresAt) {
        pairingFailed(socket, false);
        return;
    }

    // Voie normale : identifiant et secret du QR code. Voie de secours : code court.
    const QString pairingId = message.value(QStringLiteral("pairing_id")).toString();
    const QString secret = message.value(QStringLiteral("secret")).toString();
    const QString code = message.value(QStringLiteral("code")).toString();
    const PendingPairing stored = m_store.pending(m_pairing.id);
    bool matches = false;
    if (!secret.isEmpty())
        matches = constantTimeEquals(pairingId, m_pairing.id) && constantTimeEquals(sha256Hex(secret.toUtf8()), stored.secretHash);
    else if (!code.isEmpty())
        matches = constantTimeEquals(codeHash(m_pairing.id, code), stored.codeHash);
    if (!matches || stored.status != QLatin1String("pending")) {
        pairingFailed(socket, true);
        return;
    }

    // Clé publique de l'appareil et preuve qu'il détient la clé privée.
    const QString publicKeyText = message.value(QStringLiteral("public_key")).toString();
    const QByteArray publicKey = fromBase64url(publicKeyText);
    const QByteArray signature = fromBase64url(message.value(QStringLiteral("signature")).toString());
    if (!EcdsaP256::isValidPublicKey(publicKey)
        || !EcdsaP256::verify(publicKey, pairMessage(m_installationId, client.connectionId, client.nonce, publicKeyText), signature)) {
        logWarning(kCategory, tr("Demande de jumelage refusée depuis %1 : clé d'appareil invalide.").arg(client.address));
        sendError(socket, QStringLiteral("invalid_key"), tr("La clé de cet appareil n'a pas pu être vérifiée."));
        return;
    }

    const PairedDevice known = m_store.deviceByFingerprint(m_installationId, RemoteDeviceStore::fingerprint(publicKey));
    if (known.isValid()) {
        if (known.isActive()) {
            sendError(socket, QStringLiteral("already_registered"), tr("Cet appareil est déjà jumelé à ce poste."),
                      { { QStringLiteral("device_id"), known.id } });
        } else {
            sendError(socket, QStringLiteral("key_revoked"),
                      tr("L'accès de cet appareil a été retiré. Effacez le jumelage sur l'appareil puis recommencez."));
        }
        return;
    }

    // Le secret ne sert qu'une fois : ce jumelage est consommé, un autre est proposé aux suivants.
    client.pairingId = m_pairing.id;
    client.requestedName = sanitizeName(message.value(QStringLiteral("name")).toString(), tr("Appareil sans nom"));
    client.requestedPlatform = sanitizeName(message.value(QStringLiteral("platform")).toString(), QString());
    client.requestedKey = publicKey;
    client.requestedAt = nowUtc();
    m_store.setPendingRequest(client.pairingId, client.requestedName, client.requestedPlatform, publicKeyText);
    m_store.setPendingStatus(client.pairingId, QStringLiteral("awaiting_approval"));
    const QString consumed = client.pairingId;
    const QString name = client.requestedName;
    const QString platform = client.requestedPlatform;
    const QString address = client.address;
    m_pairing.id.clear();
    renewPairing();

    send(socket, { { QStringLiteral("type"), QStringLiteral("pair.pending") }, { QStringLiteral("pairing_id"), consumed } });
    logInfo(kCategory, tr("Demande de jumelage de « %1 » (%2) : à approuver sur le poste.").arg(name, address));
    audit(QString(), QStringLiteral("pairing.requested"), QStringLiteral("awaiting_approval"),
          { { QStringLiteral("name"), name }, { QStringLiteral("platform"), platform }, { QStringLiteral("address"), address } });
    emit sessionsChanged();
    emit approvalRequested(consumed, name, platform, address);
}

bool LocalControlServer::approve(const QString &pairingId, const QString &role)
{
    if (defaultScopes(role).isEmpty())
        return false;
    QWebSocket *socket = socketForPairing(pairingId);
    if (!socket)
        return false;
    Client &client = m_clients[socket];

    PairedDevice device;
    device.id = newUuid();
    device.installationId = m_installationId;
    device.name = client.requestedName;
    device.platform = client.requestedPlatform;
    device.publicKey = base64url(client.requestedKey);
    device.keyFingerprint = RemoteDeviceStore::fingerprint(client.requestedKey);
    device.role = role;
    device.scopes = defaultScopes(role);
    device.pairedAt = nowUtc();
    if (!m_store.insertDevice(device)) {
        logError(kCategory, tr("Jumelage non enregistré : %1").arg(m_store.lastError()));
        sendError(socket, QStringLiteral("internal_error"), tr("Le poste n'a pas pu enregistrer cet appareil."));
        return false;
    }
    m_store.setPendingStatus(pairingId, QStringLiteral("approved"));
    const QString address = client.address;
    client.pairingId.clear();
    client.requestedKey.clear();

    logInfo(kCategory, tr("Télécommande jumelée : %1 (%2) — %3").arg(device.name, address, roleLabel(role)));
    audit(device.id, QStringLiteral("device.paired"), QStringLiteral("approved"),
          { { QStringLiteral("name"), device.name }, { QStringLiteral("platform"), device.platform },
            { QStringLiteral("role"), role }, { QStringLiteral("address"), address } });
    openSession(socket, device, QStringLiteral("pair.approved"));
    emit devicesChanged();
    return true;
}

void LocalControlServer::refuse(const QString &pairingId)
{
    QWebSocket *socket = socketForPairing(pairingId);
    if (!socket)
        return;
    const Client client = m_clients.value(socket);
    m_store.setPendingStatus(pairingId, QStringLiteral("refused"));
    m_clients[socket].pairingId.clear();
    logWarning(kCategory, tr("Jumelage refusé par l'opérateur : %1").arg(client.requestedName));
    audit(QString(), QStringLiteral("pairing.refused"), QStringLiteral("refused"),
          { { QStringLiteral("name"), client.requestedName }, { QStringLiteral("address"), client.address } });
    closeClient(socket, QStringLiteral("refused"),
                { { QStringLiteral("type"), QStringLiteral("error") },
                  { QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), QStringLiteral("pairing_refused") },
                                                           { QStringLiteral("message"), tr("Le poste de régie a refusé cet appareil.") } } } });
    emit sessionsChanged();
}

void LocalControlServer::expirePendingRequests()
{
    const QDateTime limit = nowUtc().addSecs(-m_approvalTimeoutSeconds);
    QList<QWebSocket *> expired;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (!it.value().pairingId.isEmpty() && it.value().requestedAt < limit)
            expired << it.key();
    }
    for (QWebSocket *socket : std::as_const(expired)) {
        Client &client = m_clients[socket];
        m_store.setPendingStatus(client.pairingId, QStringLiteral("expired"));
        logWarning(kCategory, tr("Demande de jumelage expirée sans réponse : %1").arg(client.requestedName));
        client.pairingId.clear();
        closeClient(socket, QStringLiteral("expired"),
                    { { QStringLiteral("type"), QStringLiteral("error") },
                      { QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), QStringLiteral("pairing_expired") },
                                                               { QStringLiteral("message"), tr("Personne n'a approuvé le jumelage sur le poste de régie.") } } } });
    }
    if (!expired.isEmpty())
        emit sessionsChanged();
}

// --- Authentification par signature ---------------------------------------------------------------

void LocalControlServer::handleAuth(QWebSocket *socket, const QJsonObject &message)
{
    Client &client = m_clients[socket];
    if (client.authenticated) {
        sendError(socket, QStringLiteral("already_paired"), tr("Cette connexion est déjà autorisée."));
        return;
    }

    const auto reject = [&](const QString &code, const QString &text, const QString &deviceId, const QString &reason) {
        // Un refus pour excès d'essais n'allonge pas lui-même l'attente.
        if (code != QLatin1String("rate_limited"))
            m_authLimiter.allow(client.address);
        logWarning(kCategory, tr("Authentification refusée depuis %1 (%2).").arg(client.address, reason));
        audit(deviceId, QStringLiteral("auth.failed"), code, { { QStringLiteral("address"), client.address } });
        closeClient(socket, QStringLiteral("auth"),
                    { { QStringLiteral("type"), QStringLiteral("error") },
                      { QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), code }, { QStringLiteral("message"), text } } } });
    };

    if (m_authLimiter.isBlocked(client.address)) {
        reject(QStringLiteral("rate_limited"), tr("Trop d'essais depuis cet appareil. Réessayez dans quelques minutes."), QString(),
               tr("trop d'essais"));
        return;
    }

    // Le défi ne sert qu'une fois, quelle que soit l'issue.
    const bool nonceUsable = !client.nonceUsed && client.nonceIssuedAt.secsTo(nowUtc()) <= m_nonceValiditySeconds;
    client.nonceUsed = true;
    if (!nonceUsable) {
        reject(QStringLiteral("nonce_expired"), tr("Défi expiré ou déjà utilisé : reconnectez-vous."), QString(), tr("défi expiré ou rejoué"));
        return;
    }

    const QString deviceId = message.value(QStringLiteral("device_id")).toString();
    const QString timestamp = message.value(QStringLiteral("timestamp")).toString();
    const QByteArray signature = fromBase64url(message.value(QStringLiteral("signature")).toString());
    const PairedDevice device = m_store.device(deviceId);
    const QString refusal = tr("Appareil inconnu de ce poste ou signature invalide.");

    if (!device.isValid() || device.installationId != m_installationId) {
        reject(QStringLiteral("auth_failed"), refusal, QString(), tr("appareil inconnu"));
        return;
    }
    if (!EcdsaP256::verify(fromBase64url(device.publicKey), authMessage(m_installationId, deviceId, client.connectionId, client.nonce, timestamp),
                           signature)) {
        reject(QStringLiteral("auth_failed"), refusal, device.id, tr("signature invalide"));
        return;
    }
    if (!device.isActive()) {
        reject(QStringLiteral("device_revoked"), tr("Le poste de régie a retiré l'accès de cet appareil."), device.id, tr("appareil révoqué"));
        return;
    }
    const QDateTime signedAt = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
    if (!signedAt.isValid() || qAbs(signedAt.secsTo(nowUtc())) > kClockToleranceSeconds) {
        reject(QStringLiteral("clock_skew"), tr("L'horloge de cet appareil est trop décalée : réglez la date et l'heure automatiques."),
               device.id, tr("horloge décalée"));
        return;
    }

    logInfo(kCategory, tr("Télécommande reconnectée : %1").arg(device.name));
    openSession(socket, device, QStringLiteral("auth.ok"));
}

void LocalControlServer::openSession(QWebSocket *socket, const PairedDevice &device, const QString &messageType)
{
    Client &client = m_clients[socket];
    client.authenticated = true;
    client.deviceId = device.id;
    client.sessionId = newUuid();
    client.name = device.name;
    client.role = device.role;
    client.scopes = device.scopes;
    client.lastSequence = 0;
    client.since = nowUtc();

    m_store.openSession(client.sessionId, device.id, client.since);
    m_store.touchDevice(device.id, client.since);
    audit(device.id, QStringLiteral("session.opened"), QStringLiteral("ok"), { { QStringLiteral("address"), client.address } });

    send(socket, {
        { QStringLiteral("type"), messageType },
        { QStringLiteral("protocol_version"), kProtocolVersion },
        { QStringLiteral("device_id"), device.id },
        { QStringLiteral("session_id"), client.sessionId },
        { QStringLiteral("name"), device.name },
        { QStringLiteral("role"), device.role },
        { QStringLiteral("scopes"), QJsonArray::fromStringList(device.scopes) },
    });
    sendState(socket, client, QStringLiteral("state.snapshot"));
    emit sessionsChanged();
    emit devicesChanged();
}

// --- Appareils jumelés -------------------------------------------------------------------------------

void LocalControlServer::closeClient(QWebSocket *socket, const QString &reason, const QJsonObject &lastMessage)
{
    const auto it = m_clients.find(socket);
    if (it == m_clients.end())
        return;
    if (!lastMessage.isEmpty())
        send(socket, lastMessage);
    if (it.value().authenticated) {
        m_store.closeSession(it.value().sessionId, nowUtc(), reason);
        it.value().authenticated = false;
    }
    socket->close(QWebSocketProtocol::CloseCodePolicyViolated, reason.left(100));
}

void LocalControlServer::closeDeviceSessions(const QString &deviceId, const QString &reason)
{
    // Les commandes de cet appareil encore en file ne seront pas appliquées.
    for (qsizetype i = m_queue.size() - 1; i >= 0; --i) {
        if (m_queue.at(i).deviceId == deviceId) {
            auditDropped(m_queue.at(i), reason);
            m_queue.removeAt(i);
        }
    }
    const auto sockets = m_clients.keys();
    for (QWebSocket *socket : sockets) {
        if (m_clients.value(socket).authenticated && m_clients.value(socket).deviceId == deviceId)
            closeClient(socket, reason, { { QStringLiteral("type"), QStringLiteral("revoked") } });
    }
}

bool LocalControlServer::renameDevice(const QString &deviceId, const QString &name)
{
    if (!m_store.renameDevice(deviceId, name))
        return false;
    const QString stored = m_store.device(deviceId).name;
    for (Client &client : m_clients) {
        if (client.deviceId == deviceId)
            client.name = stored;
    }
    audit(deviceId, QStringLiteral("device.renamed"), QStringLiteral("done"), { { QStringLiteral("name"), stored } });
    emit devicesChanged();
    return true;
}

bool LocalControlServer::setDeviceRole(const QString &deviceId, const QString &role)
{
    const QStringList scopes = defaultScopes(role);
    if (scopes.isEmpty() || !m_store.setDeviceRole(deviceId, role, scopes))
        return false;
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().authenticated && it.value().deviceId == deviceId) {
            it.value().role = role;
            it.value().scopes = scopes;
            send(it.key(), { { QStringLiteral("type"), QStringLiteral("session.updated") },
                             { QStringLiteral("role"), role },
                             { QStringLiteral("scopes"), QJsonArray::fromStringList(scopes) } });
            sendState(it.key(), it.value(), QStringLiteral("state.snapshot"));
        }
    }
    logInfo(kCategory, tr("Rôle de « %1 » : %2").arg(m_store.device(deviceId).name, roleLabel(role)));
    audit(deviceId, QStringLiteral("device.role_changed"), QStringLiteral("done"), { { QStringLiteral("role"), role } });
    emit devicesChanged();
    return true;
}

bool LocalControlServer::setDeviceScope(const QString &deviceId, const QString &scope, bool granted)
{
    const PairedDevice device = m_store.device(deviceId);
    if (!device.isValid() || !device.isActive() || !allScopes().contains(scope))
        return false;
    // L'ordre de référence est conservé pour un affichage stable.
    QStringList scopes;
    for (const QString &candidate : allScopes()) {
        const bool wanted = candidate == scope ? granted : device.scopes.contains(candidate);
        if (wanted)
            scopes << candidate;
    }
    if (!m_store.setDeviceRole(deviceId, device.role, scopes))
        return false;
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().authenticated && it.value().deviceId == deviceId) {
            it.value().scopes = scopes;
            send(it.key(), { { QStringLiteral("type"), QStringLiteral("session.updated") },
                             { QStringLiteral("role"), device.role },
                             { QStringLiteral("scopes"), QJsonArray::fromStringList(scopes) } });
            sendState(it.key(), it.value(), QStringLiteral("state.snapshot"));
        }
    }
    audit(deviceId, QStringLiteral("device.scope_changed"), QStringLiteral("done"),
          { { QStringLiteral("scope"), scope }, { QStringLiteral("granted"), granted } });
    emit devicesChanged();
    return true;
}

bool LocalControlServer::revokeDevice(const QString &deviceId)
{
    const PairedDevice device = m_store.device(deviceId);
    if (!m_store.revokeDevice(deviceId, nowUtc()))
        return false;
    closeDeviceSessions(deviceId, QStringLiteral("révocation"));
    m_results.remove(deviceId);
    logWarning(kCategory, tr("Accès retiré par l'opérateur : %1").arg(device.name));
    audit(deviceId, QStringLiteral("device.revoked"), QStringLiteral("done"), { { QStringLiteral("name"), device.name } });
    emit devicesChanged();
    emit sessionsChanged();
    return true;
}

int LocalControlServer::revokeAllDevices()
{
    int count = 0;
    const QList<PairedDevice> active = m_store.devices(m_installationId, false);
    for (const PairedDevice &device : active)
        count += revokeDevice(device.id) ? 1 : 0;
    return count;
}

void LocalControlServer::closeAllSessions()
{
    const auto sockets = m_clients.keys();
    for (QWebSocket *socket : sockets) {
        if (m_clients.value(socket).authenticated)
            closeClient(socket, QStringLiteral("sessions fermées par l'opérateur"));
    }
    logWarning(kCategory, tr("Toutes les sessions de télécommande ont été fermées ; les appareils restent jumelés."));
    emit sessionsChanged();
    emit devicesChanged();
}

int LocalControlServer::purgeRevokedDevices()
{
    const int removed = m_store.purgeRevokedDevices(m_installationId);
    if (removed > 0) {
        logInfo(kCategory, tr("%n appareil(s) révoqué(s) effacé(s) de la liste.", nullptr, removed));
        emit devicesChanged();
    }
    return removed;
}

// --- Connexions ------------------------------------------------------------------------------------------

bool LocalControlServer::isAllowedOrigin(const QString &origin) const
{
    if (origin.isEmpty())
        return true;  // client qui n'est pas un navigateur : il devra de toute façon prouver sa clé
    if (origin == QLatin1String("null"))
        return false;
    QStringList allowed;
    const int httpPort = m_http && m_http->isListening() ? m_http->port() : 0;
    if (m_lan) {
        if (httpPort > 0)
            allowed << QStringLiteral("https://%1:%2").arg(m_tls.hostName).arg(httpPort);
        if (httpPort == 443)
            allowed << QStringLiteral("https://%1").arg(m_tls.hostName);
    } else {
        for (const char *name : { "127.0.0.1", "localhost", "[::1]" }) {
            if (httpPort > 0)
                allowed << QStringLiteral("http://%1:%2").arg(QLatin1String(name)).arg(httpPort);
        }
        // Serveur de développement de la page, sur ce poste uniquement.
        allowed << QStringLiteral("http://localhost:5173") << QStringLiteral("http://127.0.0.1:5173");
    }
    return allowed.contains(origin.toLower());
}

bool LocalControlServer::isAllowedHost(const QString &host, int requestPort) const
{
    if (requestPort != port())
        return false;
    if (m_lan)
        return host == m_tls.hostName;
    return host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost") || host == QLatin1String("::1")
        || host == QLatin1String("[::1]");
}

void LocalControlServer::onNewConnection()
{
    while (QWebSocket *socket = m_server->nextPendingConnection()) {
        const QString address = socket->peerAddress().toString();
        const QUrl requested = socket->requestUrl();

        const auto turnAway = [&](const QString &reason, const QString &logText) {
            logWarning(kCategory, logText);
            socket->close(QWebSocketProtocol::CloseCodePolicyViolated, reason);
            socket->deleteLater();
        };

        if (!isAllowedOrigin(socket->origin())) {
            turnAway(QStringLiteral("origin"), tr("Connexion refusée : origine web non autorisée (%1).").arg(socket->origin().left(80)));
            continue;
        }
        if (!isAllowedHost(requested.host().toLower(), requested.port())) {
            turnAway(QStringLiteral("host"), tr("Connexion refusée : nom d'hôte inattendu (%1).").arg(requested.authority().left(80)));
            continue;
        }
        int sameAddress = 0;
        for (const Client &client : std::as_const(m_clients))
            sameAddress += client.address == address ? 1 : 0;
        if (m_clients.size() >= kMaxClients || sameAddress >= kMaxClientsPerAddress || !m_connectionLimiter.allow(address)) {
            // 1013 « Try Again Later » (registre IANA des codes de fermeture WebSocket).
            socket->close(QWebSocketProtocol::CloseCode(1013), QStringLiteral("busy"));
            socket->deleteLater();
            continue;
        }

        socket->setMaxAllowedIncomingMessageSize(kMaxMessageBytes);

        Client client;
        client.connectionId = newUuid();
        client.address = address;
        client.nonce = randomBytes(32);
        client.nonceIssuedAt = nowUtc();
        m_clients.insert(socket, client);

        connect(socket, &QWebSocket::textMessageReceived, this, [this, socket](const QString &text) { onTextMessage(socket, text); });
        connect(socket, &QWebSocket::disconnected, this, [this, socket] { onDisconnected(socket); });

        send(socket, {
            { QStringLiteral("type"), QStringLiteral("hello") },
            { QStringLiteral("protocol"), QStringLiteral("lyne-control") },
            { QStringLiteral("protocol_version"), kProtocolVersion },
            { QStringLiteral("installation_id"), m_installationId },
            { QStringLiteral("station"), QHostInfo::localHostName() },
            { QStringLiteral("connection_id"), client.connectionId },
            { QStringLiteral("nonce"), base64url(client.nonce) },
            { QStringLiteral("server_time"), nowUtc().toString(Qt::ISODateWithMs) },
            { QStringLiteral("secure"), m_lan },
        });
    }
}

void LocalControlServer::onDisconnected(QWebSocket *socket)
{
    const auto it = m_clients.find(socket);
    if (it != m_clients.end()) {
        const Client client = it.value();
        if (client.authenticated) {
            m_store.closeSession(client.sessionId, nowUtc(), QStringLiteral("déconnexion"));
            m_store.touchDevice(client.deviceId, nowUtc());
            logInfo(kCategory, tr("Télécommande déconnectée : %1").arg(client.name));
        }
        if (!client.pairingId.isEmpty())
            m_store.setPendingStatus(client.pairingId, QStringLiteral("expired"));
        m_clients.erase(it);
        emit sessionsChanged();
        emit devicesChanged();
    }
    socket->deleteLater();
}

void LocalControlServer::send(QWebSocket *socket, const QJsonObject &message)
{
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void LocalControlServer::sendError(QWebSocket *socket, const QString &code, const QString &message, const QJsonObject &extra)
{
    QJsonObject error = extra;
    error.insert(QStringLiteral("code"), code);
    error.insert(QStringLiteral("message"), message);
    send(socket, { { QStringLiteral("type"), QStringLiteral("error") }, { QStringLiteral("error"), error } });
}

void LocalControlServer::audit(const QString &deviceId, const QString &eventType, const QString &outcome, const QJsonObject &metadata,
                               const QString &commandId)
{
    // Le journal ne reçoit jamais de secret : RemoteDeviceStore expurge encore les métadonnées.
    m_store.appendAudit(deviceId, eventType, outcome, metadata, commandId);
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
    } else if (type == QLatin1String("pair.request")) {
        handlePairRequest(socket, message);
    } else if (type == QLatin1String("auth") && message.contains(QStringLiteral("device_id"))) {
        handleAuth(socket, message);
    } else if (type == QLatin1String("command")) {
        handleCommand(socket, message);
    } else if (type == QLatin1String("pair") || type == QLatin1String("auth")) {
        // Messages de l'ancien protocole (version 1) : refus explicite plutôt qu'un silence.
        sendError(socket, QStringLiteral("unsupported_version"),
                  tr("Cette télécommande utilise l'ancien protocole (version 1). Rechargez la page depuis le poste de régie."),
                  { { QStringLiteral("protocol_version"), kProtocolVersion } });
    } else {
        sendError(socket, QStringLiteral("unknown_type"), tr("Type de message inconnu."));
    }
}

// --- Commandes -----------------------------------------------------------------------------------------------

void LocalControlServer::setQueuePaused(bool paused)
{
    m_queuePaused = paused;
    if (!paused)
        processQueue();
}

void LocalControlServer::rememberResult(const QString &deviceId, const QString &idempotencyKey, const QJsonObject &result)
{
    QList<QPair<QString, QJsonObject>> &results = m_results[deviceId];
    results.append({ idempotencyKey, result });
    while (results.size() > kIdempotencyMemory)
        results.removeFirst();
}

void LocalControlServer::handleCommand(QWebSocket *socket, const QJsonObject &message)
{
    Client &client = m_clients[socket];
    const QString commandId = message.value(QStringLiteral("command_id")).toString().left(64);
    const QString name = message.value(QStringLiteral("command")).toString().left(64);

    const auto reject = [&](const QString &status, const QString &code, const QString &text) {
        QJsonObject result {
            { QStringLiteral("type"), QStringLiteral("command.result") },
            { QStringLiteral("command_id"), commandId },
            { QStringLiteral("status"), status },
            { QStringLiteral("current_state_revision"), m_stateRevision },
            { QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), code }, { QStringLiteral("message"), text } } },
        };
        send(socket, result);
        return result;
    };

    if (!client.authenticated) {
        reject(QStringLiteral("rejected"), QStringLiteral("not_authenticated"), tr("Appareil non autorisé : jumelage requis avant toute commande."));
        logWarning(kCategory, tr("Commande « %1 » refusée : connexion non autorisée.").arg(name));
        return;
    }
    if (message.value(QStringLiteral("protocol_version")).toInt() != kProtocolVersion || message.contains(QStringLiteral("name"))) {
        reject(QStringLiteral("rejected"), QStringLiteral("unsupported_version"),
               tr("Version de protocole non prise en charge : rechargez la page depuis le poste de régie."));
        return;
    }
    const QString idempotencyKey = message.value(QStringLiteral("idempotency_key")).toString().left(64);
    const QJsonValue sequenceValue = message.value(QStringLiteral("sequence"));
    if (commandId.isEmpty() || idempotencyKey.isEmpty() || name.isEmpty() || !sequenceValue.isDouble()) {
        reject(QStringLiteral("rejected"), QStringLiteral("bad_command"), tr("Commande incomplète."));
        return;
    }

    // Ordre : une séquence ancienne ou répétée n'est jamais traitée.
    const qint64 sequence = qint64(sequenceValue.toDouble());
    if (sequence <= client.lastSequence) {
        reject(QStringLiteral("rejected"), QStringLiteral("stale_sequence"), tr("Commande hors séquence."));
        audit(client.deviceId, QStringLiteral("command"), QStringLiteral("rejected"),
              { { QStringLiteral("command"), name }, { QStringLiteral("error"), QStringLiteral("stale_sequence") } });
        return;
    }
    client.lastSequence = sequence;

    // Capacité : contrôlée ici, quoi qu'affiche la télécommande.
    const QString scope = requiredScope(name);
    if (scope.isEmpty()) {
        reject(QStringLiteral("rejected"), QStringLiteral("unknown_command"), tr("Commande inconnue."));
        return;
    }
    if (!client.scopes.contains(scope)) {
        const QJsonObject result = reject(QStringLiteral("rejected"), QStringLiteral("forbidden"),
                                          tr("Cette commande n'est pas permise à cet appareil."));
        rememberResult(client.deviceId, idempotencyKey, result);
        logWarning(kCategory, tr("Télécommande « %1 » : %2 → refusée (capacité « %3 » non accordée).").arg(client.name, name, scopeLabel(scope)));
        audit(client.deviceId, QStringLiteral("command"), QStringLiteral("rejected"),
              { { QStringLiteral("command"), name }, { QStringLiteral("error"), QStringLiteral("forbidden") } }, commandId);
        return;
    }

    // Idempotence : une répétition reçoit le résultat d'origine, sans rien rejouer.
    const QList<QPair<QString, QJsonObject>> known = m_results.value(client.deviceId);
    for (const auto &entry : known) {
        if (entry.first == idempotencyKey) {
            QJsonObject repeated = entry.second;
            repeated.insert(QStringLiteral("command_id"), commandId);
            repeated.insert(QStringLiteral("duplicate"), true);
            send(socket, repeated);
            return;
        }
    }
    const QString recorded = m_store.commandOutcome(commandId);
    if (!recorded.isEmpty()) {
        // Connue du journal mais plus de la mémoire (poste relancé entre-temps).
        send(socket, { { QStringLiteral("type"), QStringLiteral("command.result") },
                       { QStringLiteral("command_id"), commandId },
                       { QStringLiteral("status"), recorded },
                       { QStringLiteral("duplicate"), true },
                       { QStringLiteral("current_state_revision"), m_stateRevision } });
        return;
    }

    // Une commande trop ancienne n'est plus appliquée : l'opérateur a pu agir entre-temps.
    if (message.value(QStringLiteral("age_ms")).toDouble() > kCommandMaxAgeMs) {
        const QJsonObject result = reject(QStringLiteral("expired"), QStringLiteral("expired"),
                                          tr("Commande trop ancienne : elle n'a pas été appliquée."));
        rememberResult(client.deviceId, idempotencyKey, result);
        audit(client.deviceId, QStringLiteral("command"), QStringLiteral("expired"), { { QStringLiteral("command"), name } }, commandId);
        return;
    }

    QueuedCommand queued;
    queued.socket = socket;
    queued.deviceId = client.deviceId;
    queued.commandId = commandId;
    queued.idempotencyKey = idempotencyKey;
    queued.command = name;
    queued.arguments = message.value(QStringLiteral("arguments")).toObject();
    queued.sequence = sequence;
    const QJsonValue expected = message.value(QStringLiteral("expected_state_revision"));
    queued.hasExpectedRevision = expected.isDouble();
    queued.expectedRevision = qint64(expected.toDouble());
    m_queue.append(queued);

    // « accepted » : mise en file, rien n'est encore appliqué.
    send(socket, { { QStringLiteral("type"), QStringLiteral("command.result") },
                   { QStringLiteral("command_id"), commandId },
                   { QStringLiteral("status"), QStringLiteral("accepted") } });

    if (!m_queuePaused && !m_queueScheduled) {
        m_queueScheduled = true;
        QTimer::singleShot(0, this, [this] {
            m_queueScheduled = false;
            processQueue();
        });
    }
}

// Une commande retirée de la file n'a PAS d'issue : elle n'a jamais été
// appliquée. Elle est consignée sans occuper son identifiant, pour que
// l'appareil puisse la représenter (même clé) si sa liaison revient à temps.
void LocalControlServer::auditDropped(const QueuedCommand &queued, const QString &reason)
{
    audit(queued.deviceId, QStringLiteral("command.dropped"), QStringLiteral("not_applied"),
          { { QStringLiteral("command"), queued.command }, { QStringLiteral("command_id"), queued.commandId },
            { QStringLiteral("reason"), reason } });
}

void LocalControlServer::processQueue()
{
    while (!m_queue.isEmpty() && !m_queuePaused) {
        const QueuedCommand queued = m_queue.takeFirst();
        const auto it = m_clients.constFind(queued.socket);
        if (it == m_clients.constEnd() || !it.value().authenticated || it.value().deviceId != queued.deviceId) {
            // Liaison fermée ou accès retiré entre-temps : la commande n'est pas appliquée.
            auditDropped(queued, QStringLiteral("liaison fermée"));
            continue;
        }
        const QJsonObject result = applyCommand(queued);
        rememberResult(queued.deviceId, queued.idempotencyKey, result);
        send(queued.socket, result);
    }
}

QJsonObject LocalControlServer::applyCommand(const QueuedCommand &queued)
{
    const QString deviceName = m_clients.value(queued.socket).name;
    QJsonObject result {
        { QStringLiteral("type"), QStringLiteral("command.result") },
        { QStringLiteral("command_id"), queued.commandId },
    };
    QString status;
    QString errorCode;
    QString errorMessage;

    if (queued.hasExpectedRevision && queued.expectedRevision != m_stateRevision) {
        status = QStringLiteral("rejected");
        errorCode = QStringLiteral("state_conflict");
        errorMessage = tr("L'état du direct a changé sur le poste : vérifiez l'affichage puis recommencez.");
    } else {
        bool ok = false;
        try {
            ok = executeCommand(queued.command, queued.arguments, &errorCode, &errorMessage);
            status = ok ? QStringLiteral("applied") : QStringLiteral("rejected");
        } catch (...) {
            status = QStringLiteral("failed");
            errorCode = QStringLiteral("internal_error");
            errorMessage = tr("Erreur interne du poste : la commande n'a pas été appliquée.");
        }
        refreshState();  // diffuse le nouvel état à tous avant le résultat
    }

    result.insert(QStringLiteral("status"), status);
    if (status == QLatin1String("applied")) {
        result.insert(QStringLiteral("applied_state_revision"), m_stateRevision);
        if (queued.command == QLatin1String("state.get")) {
            result.insert(QStringLiteral("result"), QJsonObject { { QStringLiteral("state_revision"), m_stateRevision },
                                                                  { QStringLiteral("state"), stateFor(m_clients.value(queued.socket).scopes) } });
        }
    } else {
        result.insert(QStringLiteral("current_state_revision"), m_stateRevision);
        result.insert(QStringLiteral("error"), QJsonObject { { QStringLiteral("code"), errorCode }, { QStringLiteral("message"), errorMessage } });
    }

    m_lastCommand = status == QLatin1String("applied") ? tr("%1 — %2 : appliquée").arg(deviceName, queued.command)
                                                       : tr("%1 — %2 : %3 (%4)").arg(deviceName, queued.command, status, errorMessage);
    emit lastCommandChanged();
    if (status == QLatin1String("applied"))
        logInfo(kCategory, tr("Télécommande « %1 » : %2 → appliquée.").arg(deviceName, queued.command));
    else
        logWarning(kCategory, tr("Télécommande « %1 » : %2 → non appliquée (%3).").arg(deviceName, queued.command, errorMessage));
    audit(queued.deviceId, QStringLiteral("command"), status,
          { { QStringLiteral("command"), queued.command }, { QStringLiteral("sequence"), queued.sequence }, { QStringLiteral("error"), errorCode } },
          queued.commandId);
    return result;
}

bool LocalControlServer::executeCommand(const QString &name, const QJsonObject &args, QString *errorCode, QString *errorMessage)
{
    const auto fail = [&](const char *code, const QString &message) {
        *errorCode = QString::fromLatin1(code);
        *errorMessage = message;
        return false;
    };
    // Booléen optionnel : absent → bascule de l'état courant.
    const auto wanted = [&](bool current) {
        const QJsonValue on = args.value(QStringLiteral("on"));
        return on.isBool() ? on.toBool() : !current;
    };

    if (name == QLatin1String("state.get"))
        return true;

    if (name.startsWith(QLatin1String("media."))) {
        if (!m_media || !m_media->isLoaded())
            return fail("no_media", tr("aucun média à l'antenne"));
        if (name == QLatin1String("media.play"))
            return m_media->play() ? true : fail("no_media", tr("le média ne peut pas être lu"));
        if (name == QLatin1String("media.pause")) {
            m_media->pause();
            return true;
        }
        m_media->stop();
        return true;
    }

    if (!m_live->isServiceOpen())
        return fail("no_service", tr("aucun service ouvert sur le poste de régie"));

    if (name == QLatin1String("show.start"))
        return m_live->start() ? true : fail("empty_rundown", tr("le déroulé ne contient aucune diapositive"));
    if (name == QLatin1String("show.next"))
        return m_live->next() ? true : fail("at_end", tr("dernière diapositive déjà affichée"));
    if (name == QLatin1String("show.previous"))
        return m_live->previous() ? true : fail("at_start", tr("première diapositive déjà affichée"));
    if (name == QLatin1String("show.goto")) {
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
    if (name == QLatin1String("output.clear_text")) {
        m_live->setTextCleared(wanted(m_live->isTextCleared()));
        return true;
    }
    if (name == QLatin1String("output.clear_media")) {
        m_live->setMediaCleared(wanted(m_live->isMediaCleared()));
        return true;
    }
    if (name == QLatin1String("output.clear_all")) {
        m_live->clearAll();
        return true;
    }
    if (name == QLatin1String("output.clear_announcements")) {
        m_live->clearAnnouncements();
        return true;
    }
    return fail("unknown_command", tr("commande inconnue"));
}

// --- État publié ---------------------------------------------------------------------------------------------------

QJsonObject LocalControlServer::fullState() const
{
    const QJsonObject live = m_live->snapshot();
    QJsonArray rundown;
    const QJsonArray items = live.value(QStringLiteral("rundown")).toArray();
    for (const QJsonValue &value : items) {
        const QJsonObject item = value.toObject();
        rundown.append(QJsonObject {
            { QStringLiteral("title"), item.value(QStringLiteral("title")) },
            { QStringLiteral("kind"), item.value(QStringLiteral("kind")) },
            { QStringLiteral("slide_count"), item.value(QStringLiteral("slideCount")) },
            { QStringLiteral("hidden"), item.value(QStringLiteral("hidden")) },
        });
    }
    // « on_air » dit seulement qu'une diapositive est au programme. « program_state » dit si la salle la voit :
    // none | rehearsal | program (au programme, sortie fermée ou perdue) | live (la sortie l'affiche réellement).
    // Sans état d'antenne branché, on n'annonce jamais « live ».
    const QJsonObject air = m_air ? m_air->remoteState() : QJsonObject {};
    const bool onAir = live.value(QStringLiteral("onAir")).toBool();
    const QString programState = air.contains(QStringLiteral("program"))
        ? air.value(QStringLiteral("program")).toString()
        : (live.value(QStringLiteral("rehearsal")).toBool() ? QStringLiteral("rehearsal")
                                                             : (onAir ? QStringLiteral("program") : QStringLiteral("none")));
    return {
        { QStringLiteral("program_state"), programState },
        { QStringLiteral("room"), air.value(QStringLiteral("room")).toString(QStringLiteral("closed")) },
        { QStringLiteral("room_screen"), air.value(QStringLiteral("room_screen")).toString() },
        { QStringLiteral("stream"), air.value(QStringLiteral("stream")).toString(QStringLiteral("unlinked")) },
        { QStringLiteral("service_open"), live.value(QStringLiteral("serviceOpen")) },
        { QStringLiteral("service_name"), live.value(QStringLiteral("serviceName")) },
        { QStringLiteral("service_status"), live.value(QStringLiteral("serviceStatus")) },
        { QStringLiteral("on_air"), live.value(QStringLiteral("onAir")) },
        { QStringLiteral("rehearsal"), live.value(QStringLiteral("rehearsal")) },
        { QStringLiteral("item_index"), live.value(QStringLiteral("itemIndex")) },
        { QStringLiteral("slide_index"), live.value(QStringLiteral("slideIndex")) },
        { QStringLiteral("has_next"), live.value(QStringLiteral("hasNext")) },
        { QStringLiteral("has_previous"), live.value(QStringLiteral("hasPrevious")) },
        { QStringLiteral("item_title"), live.value(QStringLiteral("itemTitle")) },
        { QStringLiteral("slide_label"), live.value(QStringLiteral("slideLabel")) },
        { QStringLiteral("slide_text"), live.value(QStringLiteral("slideText")) },
        { QStringLiteral("next_label"), live.value(QStringLiteral("nextLabel")) },
        { QStringLiteral("rundown"), rundown },
        { QStringLiteral("black"), live.value(QStringLiteral("black")) },
        { QStringLiteral("safety"), live.value(QStringLiteral("safety")) },
        { QStringLiteral("text_cleared"), live.value(QStringLiteral("textCleared")) },
        { QStringLiteral("media_cleared"), live.value(QStringLiteral("mediaCleared")) },
        { QStringLiteral("announcements"), live.value(QStringLiteral("announcements")) },
        { QStringLiteral("media"), QJsonObject {
            { QStringLiteral("loaded"), m_media && m_media->isLoaded() },
            { QStringLiteral("state"), m_media ? m_media->stateName() : QStringLiteral("stopped") },
            { QStringLiteral("name"), m_media ? m_media->sourceName() : QString() },
        } },
    };
}

// Ce qu'un appareil reçoit dépend de ses capacités de lecture.
QJsonObject LocalControlServer::stateFor(const QStringList &scopes) const
{
    QJsonObject state = m_lastState;
    if (!scopes.contains(QStringLiteral("show.read"))) {
        for (const char *key : { "item_title", "slide_label", "slide_text", "next_label", "rundown" })
            state.remove(QLatin1String(key));
    }
    if (!scopes.contains(QStringLiteral("outputs.read"))) {
        for (const char *key : { "black", "safety", "text_cleared", "media_cleared", "announcements", "media", "room", "room_screen", "stream" })
            state.remove(QLatin1String(key));
    }
    return state;
}

void LocalControlServer::sendState(QWebSocket *socket, const Client &client, const QString &type)
{
    if (!client.scopes.contains(QStringLiteral("state.read")))
        return;
    send(socket, { { QStringLiteral("type"), type },
                   { QStringLiteral("state_revision"), m_stateRevision },
                   { QStringLiteral("state"), stateFor(client.scopes) } });
}

void LocalControlServer::refreshState()
{
    if (!isListening())
        return;
    // La session signale aussi les changements de sélection de l'opérateur,
    // qui ne concernent pas les télécommandes : la révision n'avance que si
    // l'état publié a réellement changé.
    const QJsonObject state = fullState();
    if (state == m_lastState)
        return;
    m_lastState = state;
    ++m_stateRevision;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (it.value().authenticated)
            sendState(it.key(), it.value(), QStringLiteral("state.changed"));
    }
}

} // namespace lyne
