#pragma once

// Télécommande d'essai : parle le protocole de contrôle version 2 comme le
// ferait Lyne Remote, avec sa propre clé ECDSA P-256. Les messages à signer
// sont reconstruits ici d'après la documentation du protocole, indépendamment
// du code du serveur.

#include "core/EcdsaP256.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslConfiguration>
#include <QUuid>
#include <QWebSocket>
#include <QtTest>

namespace lynetest {

inline QString b64url(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

inline QString errorCode(const QJsonObject &reply)
{
    return reply.value("error").toObject().value("code").toString();
}

struct CommandOptions {
    QString idempotencyKey;      // vide : une clé neuve
    QString commandId;           // vide : un identifiant neuf
    qint64 sequence = -1;        // -1 : séquence suivante
    QJsonValue expectedRevision; // absent par défaut
    double ageMs = 0;
};

class RemoteClient
{
public:
    explicit RemoteClient(const QString &url, const QString &origin = {}, const QList<QSslCertificate> &anchors = {},
                          const lyne::EcdsaP256::KeyPair &key = lyne::EcdsaP256::KeyPair::generate())
        : m_socket(origin)
        , m_key(key)
    {
        QObject::connect(&m_socket, &QWebSocket::textMessageReceived, &m_socket, [this](const QString &text) {
            m_messages.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        if (!anchors.isEmpty()) {
            // Vérification complète contre l'autorité de test : rien n'est désactivé.
            QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
            configuration.setCaCertificates(anchors);
            m_socket.setSslConfiguration(configuration);
        }
        m_socket.open(QUrl(url));
    }

    const lyne::EcdsaP256::KeyPair &key() const { return m_key; }
    QString publicKeyText() const { return b64url(m_key.publicKey()); }
    const QList<QJsonObject> &messages() const { return m_messages; }
    qsizetype messageCount() const { return m_messages.size(); }
    QJsonObject hello() const { return m_messages.isEmpty() ? QJsonObject() : m_messages.constFirst(); }
    bool lastCommandWasAccepted() const { return m_lastAccepted; }
    bool isOpen() const { return m_socket.state() == QAbstractSocket::ConnectedState; }
    bool waitClosed() { return QTest::qWaitFor([this] { return m_socket.state() == QAbstractSocket::UnconnectedState; }, 4000); }
    void close() { m_socket.close(); }

    bool waitHello()
    {
        return QTest::qWaitFor([this] { return !m_messages.isEmpty(); }, 4000) && hello().value("type").toString() == "hello";
    }

    // Premier message d'un type donné reçu à partir d'une position.
    QJsonObject waitFor(const QString &type, qsizetype from = 0, int timeoutMs = 4000)
    {
        QJsonObject found;
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = from; i < m_messages.size(); ++i) {
                if (m_messages.at(i).value("type").toString() == type) {
                    found = m_messages.at(i);
                    return true;
                }
            }
            return false;
        }, timeoutMs);
        return found;
    }

    // Envoie un message et renvoie la première réponse qui n'est pas une diffusion d'état.
    QJsonObject request(const QJsonObject &message)
    {
        const qsizetype from = m_messages.size();
        sendRaw(message);
        QJsonObject reply;
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = from; i < m_messages.size(); ++i) {
                if (!m_messages.at(i).value("type").toString().startsWith("state.")) {
                    reply = m_messages.at(i);
                    return true;
                }
            }
            return false;
        }, 4000);
        return reply;
    }

    void sendRaw(const QJsonObject &message)
    {
        m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
    }

    // --- Jumelage -----------------------------------------------------------------

    QByteArray pairProof(const QString &publicKey) const
    {
        const QJsonObject h = hello();
        return QStringLiteral("lyne-pair-v2\n%1\n%2\n%3\n%4")
            .arg(h.value("installation_id").toString(), h.value("connection_id").toString(), h.value("nonce").toString(), publicKey)
            .toUtf8();
    }

    QJsonObject pairMessage(const QString &name = "Test", const QString &platform = "Essai") const
    {
        return { { "type", "pair.request" },
                 { "name", name },
                 { "platform", platform },
                 { "public_key", publicKeyText() },
                 { "signature", b64url(m_key.sign(pairProof(publicKeyText()))) } };
    }

    QJsonObject pairWithSecret(const QString &pairingId, const QString &secret, const QString &name = "Test",
                               const QString &platform = "Essai")
    {
        QJsonObject message = pairMessage(name, platform);
        message.insert("pairing_id", pairingId);
        message.insert("secret", secret);
        return request(message);
    }

    QJsonObject pairWithCode(const QString &code, const QString &name = "Test")
    {
        QJsonObject message = pairMessage(name);
        message.insert("code", code);
        return request(message);
    }

    // --- Authentification ---------------------------------------------------------------

    QByteArray authProof(const QString &deviceId, const QString &timestamp, const QString &installationOverride = {}) const
    {
        const QJsonObject h = hello();
        return QStringLiteral("lyne-auth-v2\n%1\n%2\n%3\n%4\n%5")
            .arg(installationOverride.isEmpty() ? h.value("installation_id").toString() : installationOverride, deviceId,
                 h.value("connection_id").toString(), h.value("nonce").toString(), timestamp)
            .toUtf8();
    }

    QJsonObject authMessage(const QString &deviceId, const QDateTime &when = QDateTime::currentDateTimeUtc(),
                            const QString &installationOverride = {}) const
    {
        const QString timestamp = when.toString(Qt::ISODateWithMs);
        return { { "type", "auth" },
                 { "device_id", deviceId },
                 { "timestamp", timestamp },
                 { "signature", b64url(m_key.sign(authProof(deviceId, timestamp, installationOverride))) } };
    }

    QJsonObject authenticate(const QString &deviceId) { return request(authMessage(deviceId)); }

    // --- Commandes ----------------------------------------------------------------------------

    // Envoie une commande et renvoie son résultat FINAL (appliquée, refusée, échouée, expirée).
    QJsonObject command(const QString &name, const QJsonObject &arguments = {}, const CommandOptions &options = {})
    {
        const QString commandId = options.commandId.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : options.commandId;
        m_lastCommandId = commandId;
        QJsonObject message {
            { "type", "command" },
            { "protocol_version", 2 },
            { "command_id", commandId },
            { "idempotency_key", options.idempotencyKey.isEmpty() ? commandId : options.idempotencyKey },
            { "sequence", options.sequence >= 0 ? options.sequence : ++m_sequence },
            { "command", name },
            { "arguments", arguments },
            { "age_ms", options.ageMs },
        };
        if (!options.expectedRevision.isUndefined())
            message.insert("expected_state_revision", options.expectedRevision);
        if (options.sequence >= 0)
            m_sequence = qMax(m_sequence, options.sequence);

        const qsizetype from = m_messages.size();
        m_lastAccepted = false;
        sendRaw(message);
        QJsonObject result;
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = from; i < m_messages.size(); ++i) {
                const QJsonObject candidate = m_messages.at(i);
                if (candidate.value("type").toString() != "command.result" || candidate.value("command_id").toString() != commandId)
                    continue;
                if (candidate.value("status").toString() == "accepted") {
                    m_lastAccepted = true;
                    continue;
                }
                result = candidate;
                return true;
            }
            return false;
        }, 4000);
        return result;
    }

    QString lastCommandId() const { return m_lastCommandId; }

    // --- État reçu ---------------------------------------------------------------------------------

    QJsonObject lastStateMessage() const
    {
        for (qsizetype i = m_messages.size() - 1; i >= 0; --i) {
            if (m_messages.at(i).value("type").toString().startsWith("state."))
                return m_messages.at(i);
        }
        return {};
    }
    qint64 stateRevision() const { return qint64(lastStateMessage().value("state_revision").toDouble()); }
    QJsonObject state() const { return lastStateMessage().value("state").toObject(); }

    int countOfType(const QString &type) const
    {
        int count = 0;
        for (const QJsonObject &message : m_messages)
            count += message.value("type").toString() == type ? 1 : 0;
        return count;
    }

private:
    QWebSocket m_socket;
    lyne::EcdsaP256::KeyPair m_key;
    QList<QJsonObject> m_messages;
    QString m_lastCommandId;
    qint64 m_sequence = 0;
    bool m_lastAccepted = false;
};

} // namespace lynetest
