#include "control/BroadcastHub.h"

#include "control/TlsIdentity.h"
#include "core/Journal.h"
#include "data/Library.h"

#include <QCryptographicHash>
#include <algorithm>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QWebSocket>
#include <QWebSocketServer>

namespace lyne {

namespace {

const QString kCategory = QStringLiteral("broadcast");
const QString kPhonesKey = QStringLiteral("broadcast.phones");

QString randomToken(int bytes)
{
    QByteArray raw(bytes, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(raw.data()), bytes / 4);
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString hashOf(const QString &token)
{
    return QString::fromLatin1(QCryptographicHash::hash(token.toUtf8(), QCryptographicHash::Sha256).toHex());
}

// Comparaison en temps constant : la durée ne dit rien du jeton attendu.
bool sameHash(const QString &a, const QString &b)
{
    if (a.size() != b.size())
        return false;
    int difference = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        difference |= a.at(i).unicode() ^ b.at(i).unicode();
    return difference == 0;
}

} // namespace

BroadcastHub::BroadcastHub(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
    m_inviteTick.setInterval(1000);
    connect(&m_inviteTick, &QTimer::timeout, this, [this] {
        if (!m_inviteToken.isEmpty() && now() >= m_inviteExpires)
            cancelInvite();
        emit inviteChanged();
    });
    load();
}

BroadcastHub::~BroadcastHub()
{
    stop();
}

// --- Clé du poste pour Lyne Broadcast ---------------------------------------------------------------------------

bool BroadcastHub::tlsFiles(QString *certificate, QString *privateKey)
{
    if (!ensureIdentity())
        return false;
    const QDir dir(QDir(m_library->directory()).filePath(QStringLiteral("broadcast-tls")));
    *certificate = dir.filePath(QStringLiteral("cert.pem"));
    *privateKey = dir.filePath(QStringLiteral("key.pem"));
    return true;
}

bool BroadcastHub::ensureIdentity()
{
    if (!m_ssl.isNull() && !m_fingerprint.isEmpty())
        return true;
    if (!m_library || m_library->directory().isEmpty()) {
        m_error = tr("Pas de bibliothèque ouverte.");
        return false;
    }
    const QDir dir(QDir(m_library->directory()).filePath(QStringLiteral("broadcast-tls")));
    const QString certPath = dir.filePath(QStringLiteral("cert.pem"));
    const QString keyPath = dir.filePath(QStringLiteral("key.pem"));
    if (!QFile::exists(certPath) || !QFile::exists(keyPath)) {
        // Créée une fois, gardée avec la bibliothèque ; la clé n'est lisible que par l'utilisateur.
        QDir().mkpath(dir.path());
        const QString openssl = QStandardPaths::findExecutable(QStringLiteral("openssl"), { QStringLiteral("/usr/bin"), QStringLiteral("/opt/homebrew/bin") });
        if (openssl.isEmpty()) {
            m_error = tr("Impossible de créer la clé de Lyne Broadcast : la commande openssl est introuvable.");
            return false;
        }
        QProcess process;
        process.start(openssl, { QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
                                 QStringLiteral("-nodes"), QStringLiteral("-days"), QStringLiteral("3650"),
                                 QStringLiteral("-subj"), QStringLiteral("/CN=Lyne Studio Broadcast"),
                                 QStringLiteral("-keyout"), keyPath, QStringLiteral("-out"), certPath });
        if (!process.waitForFinished(30000) || process.exitCode() != 0) {
            m_error = tr("Impossible de créer la clé de Lyne Broadcast (openssl).");
            return false;
        }
        QFile::setPermissions(keyPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    const QList<QSslCertificate> chain = QSslCertificate::fromPath(certPath);
    QFile keyFile(keyPath);
    if (chain.isEmpty() || !keyFile.open(QIODevice::ReadOnly)) {
        m_error = tr("La clé de Lyne Broadcast est illisible.");
        return false;
    }
    TlsIdentity identity;
    identity.chain = chain;
    identity.privateKey = QSslKey(keyFile.readAll(), QSsl::Rsa, QSsl::Pem);
    identity.hostName = QStringLiteral("lyne-broadcast");
    if (!identity.isValid()) {
        m_error = tr("La clé de Lyne Broadcast est illisible.");
        return false;
    }
    m_ssl = identity.serverConfiguration();
    m_fingerprint = chain.constFirst().digest(QCryptographicHash::Sha256);
    return true;
}

// --- Écoute -----------------------------------------------------------------------------------------------------

bool BroadcastHub::start(quint16 port, bool loopbackOnly)
{
    if (m_server)
        return true;
    m_error.clear();
    if (!ensureIdentity()) {
        emit stateChanged();
        return false;
    }
    m_server = new QWebSocketServer(QStringLiteral("Lyne Studio"), QWebSocketServer::SecureMode, this);
    m_server->setSslConfiguration(m_ssl);
    m_server->setMaxPendingConnections(kMaxPhones + 4);
    connect(m_server, &QWebSocketServer::newConnection, this, &BroadcastHub::onNewConnection);
    if (!m_server->listen(loopbackOnly ? QHostAddress(QHostAddress::LocalHost) : QHostAddress(QHostAddress::AnyIPv4), port)) {
        m_error = tr("Impossible d'écouter sur le port %1 : %2").arg(port).arg(m_server->errorString());
        delete m_server;
        m_server = nullptr;
        emit stateChanged();
        return false;
    }
    logInfo(kCategory, tr("Lyne Broadcast écoute sur le port %1.").arg(m_server->serverPort()));
    emit stateChanged();
    return true;
}

void BroadcastHub::stop()
{
    if (!m_server)
        return;
    for (QWebSocket *socket : m_sockets.keys())
        socket->close();
    m_sockets.clear();
    m_server->close();
    delete m_server;
    m_server = nullptr;
    emit stateChanged();
    emit phonesChanged();
}

bool BroadcastHub::isListening() const
{
    return m_server && m_server->isListening();
}

int BroadcastHub::port() const
{
    return m_server ? m_server->serverPort() : 0;
}

QString BroadcastHub::lanAddress()
{
    for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback() && address.isPrivateUse())
            return address.toString();
    }
    return QStringLiteral("127.0.0.1");
}

// --- Invitation (QR) --------------------------------------------------------------------------------------------

QVariantMap BroadcastHub::createInvite(const QString &slotLabel)
{
    if (!isListening() && !start(m_preferredPort))
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), m_error } };
    if (m_phones.size() >= kMaxPhones)
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), tr("Déjà %1 téléphones appairés : retirez-en un.").arg(kMaxPhones) } };
    m_inviteToken = randomToken(16);
    m_inviteLabel = slotLabel.trimmed().isEmpty() ? tr("Téléphone %1").arg(m_phones.size() + 1) : slotLabel.trimmed();
    m_inviteExpires = now().addSecs(kInviteSeconds);
    m_inviteTick.start();
    emit inviteChanged();
    return { { QStringLiteral("ok"), true }, { QStringLiteral("link"), invite().value(QStringLiteral("link")) } };
}

void BroadcastHub::cancelInvite()
{
    m_inviteToken.clear();
    m_inviteTick.stop();
    emit inviteChanged();
}

QVariantMap BroadcastHub::invite() const
{
    if (m_inviteToken.isEmpty())
        return {};
    // Court, pour tenir dans le QR : adresse et port, jeton, empreinte de la clé (base64url).
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("h"), QStringLiteral("%1:%2").arg(lanAddress()).arg(port()));
    query.addQueryItem(QStringLiteral("t"), m_inviteToken);
    query.addQueryItem(QStringLiteral("f"), QString::fromLatin1(m_fingerprint.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    QUrl link(QStringLiteral("lynebroadcast://pair"));
    link.setQuery(query);
    return { { QStringLiteral("link"), link.toString(QUrl::FullyEncoded) }, { QStringLiteral("slotLabel"), m_inviteLabel },
             { QStringLiteral("secondsLeft"), qMax<qint64>(0, now().secsTo(m_inviteExpires)) } };
}

// --- Téléphones -------------------------------------------------------------------------------------------------

BroadcastHub::Phone *BroadcastHub::phone(const QString &id)
{
    for (Phone &candidate : m_phones) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

QVariantList BroadcastHub::phones() const
{
    QVariantList list;
    for (const Phone &phone : m_phones) {
        const bool connected = std::any_of(m_sockets.cbegin(), m_sockets.cend(), [&](const QString &id) { return id == phone.id; });
        const QJsonObject &t = phone.telemetry;
        list.append(QVariantMap {
            { QStringLiteral("id"), phone.id }, { QStringLiteral("sourceId"), sourceIdOf(phone.id) }, { QStringLiteral("name"), phone.name },
            { QStringLiteral("model"), phone.device.value(QStringLiteral("model")).toString() }, { QStringLiteral("connected"), connected },
            { QStringLiteral("battery"), t.value(QStringLiteral("battery")).toVariant() }, { QStringLiteral("charging"), t.value(QStringLiteral("charging")).toBool() },
            { QStringLiteral("thermal"), t.value(QStringLiteral("thermal")).toString() }, { QStringLiteral("state"), connected ? t.value(QStringLiteral("state")).toString() : QString() },
            { QStringLiteral("bitrateKbps"), t.value(QStringLiteral("bitrate_kbps")).toDouble() }, { QStringLiteral("fps"), t.value(QStringLiteral("fps")).toDouble() },
            { QStringLiteral("packetLoss"), t.value(QStringLiteral("packet_loss")).toDouble() },
            { QStringLiteral("tally"), m_tallySent.value(phone.id, QStringLiteral("off")) } });
    }
    return list;
}

bool BroadcastHub::removePhone(const QString &phoneId)
{
    for (qsizetype i = 0; i < m_phones.size(); ++i) {
        if (m_phones.at(i).id != phoneId)
            continue;
        const QString name = m_phones.at(i).name;
        m_phones.removeAt(i);
        for (auto it = m_sockets.begin(); it != m_sockets.end();) {
            if (it.value() == phoneId) {
                it.key()->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("retiré par la régie"));
                it = m_sockets.erase(it);
            } else {
                ++it;
            }
        }
        m_tallySent.remove(phoneId);
        save();
        emit pairingsChanged();
        logInfo(kCategory, tr("Téléphone retiré : %1.").arg(name));
        emit phonesChanged();
        return true;
    }
    return false;
}

bool BroadcastHub::sendCommand(const QString &phoneId, const QString &action)
{
    if (action != QLatin1String("start") && action != QLatin1String("stop"))
        return false;
    bool sent = false;
    for (auto it = m_sockets.cbegin(); it != m_sockets.cend(); ++it) {
        if (it.value() == phoneId) {
            send(it.key(), { { QStringLiteral("type"), QStringLiteral("command") }, { QStringLiteral("action"), action } });
            sent = true;
        }
    }
    return sent;
}

void BroadcastHub::refreshTally()
{
    if (!m_tallySource)
        return;
    bool changed = false;
    for (auto it = m_sockets.cbegin(); it != m_sockets.cend(); ++it) {
        if (it.value().isEmpty())
            continue;
        const QString state = m_tallySource(sourceIdOf(it.value()));
        if (m_tallySent.value(it.value()) == state)
            continue;
        send(it.key(), { { QStringLiteral("type"), QStringLiteral("tally") }, { QStringLiteral("state"), state } });
        m_tallySent.insert(it.value(), state);
        changed = true;
    }
    if (changed)
        emit phonesChanged();
}

QJsonObject BroadcastHub::accessFor(const Phone &phone) const
{
    // SRT direct : la régie écoute ce téléphone sur son port, avec son mot de passe (image chiffrée, AES).
    if (phone.transport == QLatin1String("srt") && phone.srtPort > 0) {
        return { { QStringLiteral("ingest"), QJsonObject { { QStringLiteral("protocol"), QStringLiteral("srt") },
                                                           { QStringLiteral("srt_url"), QStringLiteral("srt://%1:%2").arg(lanAddress()).arg(phone.srtPort) },
                                                           { QStringLiteral("passphrase"), phone.srtPassphrase },
                                                           { QStringLiteral("latency_ms"), kSrtLatencyMs } } } };
    }
    QJsonObject ingest = m_ingest ? m_ingest(phone.id) : QJsonObject {};
    if (ingest.isEmpty())
        ingest = { { QStringLiteral("protocol"), QStringLiteral("whip") }, { QStringLiteral("whip_url"), QString() }, { QStringLiteral("ice_servers"), QJsonArray {} } };
    return { { QStringLiteral("ingest"), ingest },
             { QStringLiteral("ingest_auth"), QStringLiteral("Bearer %1:%2").arg(phone.publishUser, phone.publishPass) } };
}

// --- Connexions -------------------------------------------------------------------------------------------------

void BroadcastHub::onNewConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QWebSocket *socket = m_server->nextPendingConnection();
        if (socket->requestUrl().path() != QLatin1String("/broadcast") || m_sockets.size() >= kMaxPhones + 4) {
            socket->close(QWebSocketProtocol::CloseCodePolicyViolated);
            socket->deleteLater();
            continue;
        }
        m_sockets.insert(socket, QString());
        connect(socket, &QWebSocket::textMessageReceived, this, [this, socket](const QString &text) { onMessage(socket, text); });
        connect(socket, &QWebSocket::disconnected, this, [this, socket] {
            const QString id = m_sockets.take(socket);
            m_tallySent.remove(id);
            socket->deleteLater();
            if (!id.isEmpty())
                emit phonesChanged();
        });
        // Qui ne s'est pas présenté au bout de 10 s est congédié.
        QTimer::singleShot(10000, socket, [this, socket] {
            if (m_sockets.value(socket).isEmpty() && m_sockets.contains(socket))
                socket->close(QWebSocketProtocol::CloseCodePolicyViolated);
        });
    }
}

void BroadcastHub::send(QWebSocket *socket, const QJsonObject &message)
{
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void BroadcastHub::refuse(QWebSocket *socket, int code, const QString &reason)
{
    send(socket, { { QStringLiteral("type"), QStringLiteral("refused") }, { QStringLiteral("code"), code }, { QStringLiteral("reason"), reason } });
    socket->close(QWebSocketProtocol::CloseCodePolicyViolated);
}

void BroadcastHub::onMessage(QWebSocket *socket, const QString &text)
{
    if (text.size() > 64 * 1024)
        return refuse(socket, 413, tr("Message trop long."));
    const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
    const QString type = message.value(QStringLiteral("type")).toString();
    const QString phoneId = m_sockets.value(socket);
    if (phoneId.isEmpty()) {
        if (type == QLatin1String("pair"))
            pair(socket, message);
        else if (type == QLatin1String("hello"))
            hello(socket, message);
        else
            refuse(socket, 401, tr("Présentez-vous d'abord à la régie."));
        return;
    }
    if (type == QLatin1String("telemetry")) {
        if (Phone *known = phone(phoneId)) {
            known->telemetry = message;
            emit phonesChanged();
        }
    } else if (type == QLatin1String("log")) {
        // Le diagnostic du téléphone (étapes, erreurs, plantage précédent) au journal de la régie : 30 par minute au
        // plus, 300 caractères, sur une ligne — un téléphone défaillant ne noie pas le journal.
        if (Phone *known = phone(phoneId)) {
            const qint64 minute = now().toSecsSinceEpoch() / 60;
            QPair<qint64, int> &budget = m_logBudget[phoneId];
            if (budget.first != minute)
                budget = { minute, 0 };
            if (++budget.second <= 30) {
                QString text = message.value(QStringLiteral("message")).toString().left(300);
                text.replace(QRegularExpression(QStringLiteral("[\\r\\n\\t]+")), QStringLiteral(" "));
                logInfo(kCategory, tr("%1 : %2").arg(known->name, text));
                emit phoneLogged(known->name, text);
            }
        }
    }
}

void BroadcastHub::pair(QWebSocket *socket, const QJsonObject &message)
{
    if (message.value(QStringLiteral("v")).toInt() != 1)
        return refuse(socket, 426, tr("Version de Lyne Broadcast non gérée : mettez à jour l'application."));
    const QString token = message.value(QStringLiteral("pairing_token")).toString();
    if (m_inviteToken.isEmpty() || now() >= m_inviteExpires || !sameHash(hashOf(token), hashOf(m_inviteToken)))
        return refuse(socket, 401, tr("Ce QR a expiré ou a déjà servi : demandez-en un nouveau à la régie."));
    if (m_phones.size() >= kMaxPhones)
        return refuse(socket, 409, tr("La régie a déjà %1 téléphones.").arg(kMaxPhones));
    // Le QR ne sert qu'une fois.
    const QString label = m_inviteLabel;
    cancelInvite();
    Phone phone;
    phone.id = QStringLiteral("ph_") + QString::fromLatin1(QByteArray::number(QRandomGenerator::system()->generate(), 16).rightJustified(8, '0'));
    phone.name = label;
    phone.publishUser = phone.id;
    phone.publishPass = randomToken(24);
    // Un téléphone qui sait envoyer en SRT (Lyne Broadcast sur Android) : SRT direct, à débit fixe ; sinon WHIP.
    if (message.value(QStringLiteral("capabilities")).toObject().value(QStringLiteral("protocols")).toArray().contains(QStringLiteral("srt"))) {
        int port = kSrtFirstPort;
        const auto taken = [this](int candidate) {
            return std::any_of(m_phones.cbegin(), m_phones.cend(), [candidate](const Phone &other) { return other.srtPort == candidate; });
        };
        while (taken(port) && port < kSrtFirstPort + 99)
            ++port;
        phone.transport = QStringLiteral("srt");
        phone.srtPort = port;
        phone.srtPassphrase = randomToken(18);   // 24 caractères : dans les 10 à 79 que SRT accepte
    }
    phone.device = message.value(QStringLiteral("device")).toObject();
    phone.pairedAt = now();
    const QString controlToken = randomToken(32);
    phone.tokenHash = hashOf(controlToken);
    m_phones.append(phone);
    save();
    emit pairingsChanged();   // la passerelle ajoute son accès avant que le téléphone ne publie
    m_sockets.insert(socket, phone.id);
    QJsonObject reply {
        { QStringLiteral("type"), QStringLiteral("paired") }, { QStringLiteral("v"), 1 }, { QStringLiteral("phone_id"), phone.id },
        { QStringLiteral("name"), phone.name }, { QStringLiteral("slot"), QJsonObject { { QStringLiteral("id"), phone.id }, { QStringLiteral("label"), phone.name } } },
        { QStringLiteral("mode"), QStringLiteral("local") }, { QStringLiteral("control_token"), controlToken },
        { QStringLiteral("video_profile"), QJsonObject { { QStringLiteral("resolution"), QStringLiteral("1080p") }, { QStringLiteral("fps"), 30 },
                                                         { QStringLiteral("bitrate_kbps"), 4500 }, { QStringLiteral("codec"), QStringLiteral("H264") } } },
        { QStringLiteral("audio"), QJsonObject { { QStringLiteral("enabled"), true } } },
    };
    const QJsonObject access = accessFor(phone);
    for (auto it = access.begin(); it != access.end(); ++it)
        reply.insert(it.key(), it.value());
    send(socket, reply);
    logInfo(kCategory, tr("Téléphone appairé : %1 (%2).").arg(phone.name, phone.device.value(QStringLiteral("model")).toString()));
    emit phonesChanged();
    refreshTally();
}

void BroadcastHub::hello(QWebSocket *socket, const QJsonObject &message)
{
    Phone *known = phone(message.value(QStringLiteral("phone_id")).toString());
    if (!known || !sameHash(hashOf(message.value(QStringLiteral("control_token")).toString()), known->tokenHash))
        return refuse(socket, 401, tr("Ce téléphone n'est plus appairé à la régie : scannez un nouveau QR."));
    m_sockets.insert(socket, known->id);
    QJsonObject reply { { QStringLiteral("type"), QStringLiteral("welcome") }, { QStringLiteral("name"), known->name } };
    const QJsonObject access = accessFor(*known);
    for (auto it = access.begin(); it != access.end(); ++it)
        reply.insert(it.key(), it.value());
    send(socket, reply);
    m_tallySent.remove(known->id);
    emit phonesChanged();
    refreshTally();
}

// --- Enregistrement ---------------------------------------------------------------------------------------------

void BroadcastHub::load()
{
    if (!m_library || !m_library->isOpen())
        return;
    for (const QJsonValue &value : m_library->settingObject(kPhonesKey).value(QStringLiteral("phones")).toArray()) {
        const QJsonObject json = value.toObject();
        Phone phone;
        phone.id = json.value(QStringLiteral("id")).toString();
        phone.name = json.value(QStringLiteral("name")).toString();
        phone.tokenHash = json.value(QStringLiteral("tokenHash")).toString();
        phone.publishUser = json.value(QStringLiteral("publishUser")).toString();
        phone.publishPass = json.value(QStringLiteral("publishPass")).toString();
        phone.transport = json.value(QStringLiteral("transport")).toString(QStringLiteral("whip"));
        phone.srtPort = json.value(QStringLiteral("srtPort")).toInt();
        phone.srtPassphrase = json.value(QStringLiteral("srtPassphrase")).toString();
        phone.device = json.value(QStringLiteral("device")).toObject();
        phone.pairedAt = QDateTime::fromString(json.value(QStringLiteral("pairedAt")).toString(), Qt::ISODate);
        if (!phone.id.isEmpty() && !phone.tokenHash.isEmpty())
            m_phones.append(phone);
    }
}

void BroadcastHub::save() const
{
    if (!m_library || !m_library->isOpen())
        return;
    QJsonArray list;
    for (const Phone &phone : m_phones) {
        list.append(QJsonObject { { QStringLiteral("id"), phone.id }, { QStringLiteral("name"), phone.name },
                                  { QStringLiteral("tokenHash"), phone.tokenHash }, { QStringLiteral("publishUser"), phone.publishUser },
                                  { QStringLiteral("publishPass"), phone.publishPass }, { QStringLiteral("device"), phone.device },
                                  { QStringLiteral("transport"), phone.transport }, { QStringLiteral("srtPort"), phone.srtPort },
                                  { QStringLiteral("srtPassphrase"), phone.srtPassphrase },
                                  { QStringLiteral("pairedAt"), phone.pairedAt.toString(Qt::ISODate) } });
    }
    m_library->setSettingObject(kPhonesKey, { { QStringLiteral("phones"), list } });
}

} // namespace lyne
