#include "data/RemoteDevices.h"

#include "data/Database.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::RemoteDeviceStore", text);
}

// SQLite distingue NULL de la chaîne vide : on lie toujours une chaîne réelle.
QString text(const QString &value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

QString stamp(const QDateTime &time)
{
    return time.isValid() ? time.toUTC().toString(Qt::ISODateWithMs) : QStringLiteral("");
}

QDateTime parseStamp(const QVariant &value)
{
    const QString raw = value.toString();
    return raw.isEmpty() ? QDateTime() : QDateTime::fromString(raw, Qt::ISODateWithMs).toUTC();
}

const QString kDeviceColumns = QStringLiteral(
    "id, installation_id, name, platform, public_key, key_fingerprint, role, scopes_json, status, paired_at, "
    "last_seen_at, revoked_at, auth_epoch");

PairedDevice readDevice(const QSqlQuery &query)
{
    PairedDevice device;
    device.id = query.value(0).toString();
    device.installationId = query.value(1).toString();
    device.name = query.value(2).toString();
    device.platform = query.value(3).toString();
    device.publicKey = query.value(4).toString();
    device.keyFingerprint = query.value(5).toString();
    device.role = query.value(6).toString();
    const QJsonArray scopes = QJsonDocument::fromJson(query.value(7).toString().toUtf8()).array();
    for (const QJsonValue &scope : scopes)
        device.scopes << scope.toString();
    device.status = query.value(8).toString();
    device.pairedAt = parseStamp(query.value(9));
    device.lastSeenAt = parseStamp(query.value(10));
    device.revokedAt = parseStamp(query.value(11));
    device.authEpoch = query.value(12).toInt();
    return device;
}

QString scopesJson(const QStringList &scopes)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(scopes)).toJson(QJsonDocument::Compact));
}

const QString kPendingColumns = QStringLiteral(
    "id, secret_hash, code_hash, requested_name, requested_platform, requested_public_key, created_at, expires_at, "
    "attempt_count, status");

PendingPairing readPending(const QSqlQuery &query)
{
    PendingPairing pending;
    pending.id = query.value(0).toString();
    pending.secretHash = query.value(1).toString();
    pending.codeHash = query.value(2).toString();
    pending.requestedName = query.value(3).toString();
    pending.requestedPlatform = query.value(4).toString();
    pending.requestedPublicKey = query.value(5).toString();
    pending.createdAt = parseStamp(query.value(6));
    pending.expiresAt = parseStamp(query.value(7));
    pending.attemptCount = query.value(8).toInt();
    pending.status = query.value(9).toString();
    return pending;
}

// Un champ dont le nom évoque un secret ne doit jamais atteindre le journal.
bool looksSensitive(const QString &key)
{
    const QString lower = key.toLower();
    for (const char *word : { "secret", "token", "jeton", "password", "passe", "signature", "nonce", "private", "privee",
                              "code", "key", "cle", "clef", "payload", "arguments" }) {
        if (lower.contains(QLatin1String(word)))
            return true;
    }
    return false;
}

} // namespace

RemoteDeviceStore::RemoteDeviceStore(Database *database)
    : m_database(database)
{
}

bool RemoteDeviceStore::fail(const QString &what, const QString &detail) const
{
    m_lastError = QStringLiteral("%1 : %2").arg(what, detail);
    return false;
}

QString RemoteDeviceStore::fingerprint(const QByteArray &publicKey)
{
    return QString::fromLatin1(QCryptographicHash::hash(publicKey, QCryptographicHash::Sha256).toHex());
}

QJsonObject RemoteDeviceStore::sanitized(const QJsonObject &metadata)
{
    QJsonObject clean;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (looksSensitive(it.key()))
            continue;
        if (it.value().isObject())
            clean.insert(it.key(), sanitized(it.value().toObject()));
        else if (it.value().isString())
            clean.insert(it.key(), it.value().toString().left(200));
        else if (!it.value().isArray())
            clean.insert(it.key(), it.value());
    }
    return clean;
}

// --- Jumelages en attente ----------------------------------------------------------

bool RemoteDeviceStore::insertPending(const PendingPairing &pending)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("INSERT INTO pending_pairings (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)").arg(kPendingColumns));
    query.addBindValue(pending.id);
    query.addBindValue(text(pending.secretHash));
    query.addBindValue(text(pending.codeHash));
    query.addBindValue(text(pending.requestedName));
    query.addBindValue(text(pending.requestedPlatform));
    query.addBindValue(text(pending.requestedPublicKey));
    query.addBindValue(stamp(pending.createdAt));
    query.addBindValue(stamp(pending.expiresAt));
    query.addBindValue(pending.attemptCount);
    query.addBindValue(pending.status.isEmpty() ? QStringLiteral("pending") : pending.status);
    return query.exec() ? true : fail(tr("Jumelage en attente"), query.lastError().text());
}

PendingPairing RemoteDeviceStore::pending(const QString &id) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM pending_pairings WHERE id = ?").arg(kPendingColumns));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return readPending(query);
    return {};
}

bool RemoteDeviceStore::setPendingRequest(const QString &id, const QString &name, const QString &platform, const QString &publicKey)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE pending_pairings SET requested_name = ?, requested_platform = ?, "
                                 "requested_public_key = ? WHERE id = ?"));
    query.addBindValue(text(name));
    query.addBindValue(text(platform));
    query.addBindValue(text(publicKey));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Jumelage en attente"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

bool RemoteDeviceStore::setPendingStatus(const QString &id, const QString &status)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE pending_pairings SET status = ? WHERE id = ?"));
    query.addBindValue(status);
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Jumelage en attente"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

int RemoteDeviceStore::incrementPendingAttempts(const QString &id)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE pending_pairings SET attempt_count = attempt_count + 1 WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec() || query.numRowsAffected() != 1) {
        fail(tr("Jumelage en attente"), query.lastError().text());
        return -1;
    }
    return pending(id).attemptCount;
}

int RemoteDeviceStore::expirePendings(const QDateTime &now)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE pending_pairings SET status = 'expired' "
                                 "WHERE status IN ('pending', 'awaiting_approval') AND expires_at <= ?"));
    query.addBindValue(stamp(now));
    if (!query.exec()) {
        fail(tr("Jumelages expirés"), query.lastError().text());
        return -1;
    }
    return query.numRowsAffected();
}

int RemoteDeviceStore::purgePendings(const QDateTime &createdBefore)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM pending_pairings "
                                 "WHERE status NOT IN ('pending', 'awaiting_approval') AND created_at < ?"));
    query.addBindValue(stamp(createdBefore));
    if (!query.exec()) {
        fail(tr("Purge des jumelages"), query.lastError().text());
        return -1;
    }
    return query.numRowsAffected();
}

// --- Appareils jumelés ----------------------------------------------------------------

bool RemoteDeviceStore::insertDevice(const PairedDevice &device)
{
    if (device.id.isEmpty() || device.installationId.isEmpty() || device.publicKey.isEmpty() || device.keyFingerprint.isEmpty())
        return fail(tr("Appareil jumelé"), tr("identifiant, installation ou clé publique manquant"));

    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("INSERT INTO paired_devices (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)").arg(kDeviceColumns));
    query.addBindValue(device.id);
    query.addBindValue(device.installationId);
    query.addBindValue(text(device.name));
    query.addBindValue(text(device.platform));
    query.addBindValue(device.publicKey);
    query.addBindValue(device.keyFingerprint);
    query.addBindValue(text(device.role));
    query.addBindValue(scopesJson(device.scopes));
    query.addBindValue(device.status.isEmpty() ? QStringLiteral("active") : device.status);
    query.addBindValue(stamp(device.pairedAt));
    query.addBindValue(stamp(device.lastSeenAt));
    query.addBindValue(stamp(device.revokedAt));
    query.addBindValue(qMax(1, device.authEpoch));
    return query.exec() ? true : fail(tr("Appareil jumelé"), query.lastError().text());
}

QList<PairedDevice> RemoteDeviceStore::devices(const QString &installationId, bool includeRevoked) const
{
    QList<PairedDevice> result;
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM paired_devices WHERE installation_id = ? %2 ORDER BY status, paired_at DESC")
                      .arg(kDeviceColumns, includeRevoked ? QString() : QStringLiteral("AND status = 'active'")));
    query.addBindValue(installationId);
    if (query.exec()) {
        while (query.next())
            result.append(readDevice(query));
    }
    return result;
}

PairedDevice RemoteDeviceStore::device(const QString &id) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM paired_devices WHERE id = ?").arg(kDeviceColumns));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return readDevice(query);
    return {};
}

PairedDevice RemoteDeviceStore::deviceByFingerprint(const QString &installationId, const QString &fingerprint) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM paired_devices WHERE installation_id = ? AND key_fingerprint = ?").arg(kDeviceColumns));
    query.addBindValue(installationId);
    query.addBindValue(fingerprint);
    if (query.exec() && query.next())
        return readDevice(query);
    return {};
}

bool RemoteDeviceStore::renameDevice(const QString &id, const QString &name)
{
    const QString trimmed = name.trimmed().left(40);
    if (trimmed.isEmpty())
        return fail(tr("Appareil jumelé"), tr("le nom ne peut pas être vide"));
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE paired_devices SET name = ? WHERE id = ?"));
    query.addBindValue(trimmed);
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Appareil jumelé"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

bool RemoteDeviceStore::setDeviceRole(const QString &id, const QString &role, const QStringList &scopes)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE paired_devices SET role = ?, scopes_json = ? WHERE id = ? AND status = 'active'"));
    query.addBindValue(role);
    query.addBindValue(scopesJson(scopes));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Appareil jumelé"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

bool RemoteDeviceStore::revokeDevice(const QString &id, const QDateTime &now)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE paired_devices SET status = 'revoked', revoked_at = ?, auth_epoch = auth_epoch + 1 "
                                 "WHERE id = ? AND status = 'active'"));
    query.addBindValue(stamp(now));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Révocation"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

bool RemoteDeviceStore::touchDevice(const QString &id, const QDateTime &now)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE paired_devices SET last_seen_at = ? WHERE id = ?"));
    query.addBindValue(stamp(now));
    query.addBindValue(id);
    return query.exec() ? true : fail(tr("Appareil jumelé"), query.lastError().text());
}

int RemoteDeviceStore::purgeRevokedDevices(const QString &installationId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM paired_devices WHERE installation_id = ? AND status = 'revoked'"));
    query.addBindValue(installationId);
    if (!query.exec()) {
        fail(tr("Purge des appareils révoqués"), query.lastError().text());
        return -1;
    }
    return query.numRowsAffected();
}

// --- Sessions -----------------------------------------------------------------------------

bool RemoteDeviceStore::openSession(const QString &sessionId, const QString &deviceId, const QDateTime &now)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("INSERT INTO remote_sessions (id, device_id, connected_at, last_seen_at) VALUES (?, ?, ?, ?)"));
    query.addBindValue(sessionId);
    query.addBindValue(deviceId);
    query.addBindValue(stamp(now));
    query.addBindValue(stamp(now));
    return query.exec() ? true : fail(tr("Session de télécommande"), query.lastError().text());
}

bool RemoteDeviceStore::closeSession(const QString &sessionId, const QDateTime &now, const QString &reason)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE remote_sessions SET closed_at = ?, last_seen_at = ?, close_reason = ? "
                                 "WHERE id = ? AND closed_at = ''"));
    query.addBindValue(stamp(now));
    query.addBindValue(stamp(now));
    query.addBindValue(text(reason));
    query.addBindValue(sessionId);
    if (!query.exec())
        return fail(tr("Session de télécommande"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

int RemoteDeviceStore::closeDanglingSessions(const QDateTime &now, const QString &reason)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE remote_sessions SET closed_at = ?, close_reason = ? WHERE closed_at = ''"));
    query.addBindValue(stamp(now));
    query.addBindValue(text(reason));
    if (!query.exec()) {
        fail(tr("Sessions de télécommande"), query.lastError().text());
        return -1;
    }
    return query.numRowsAffected();
}

int RemoteDeviceStore::openSessionCount() const
{
    QSqlQuery query(m_database->handle());
    if (query.exec(QStringLiteral("SELECT COUNT(*) FROM remote_sessions WHERE closed_at = ''")) && query.next())
        return query.value(0).toInt();
    return -1;
}

// --- Journal de contrôle ----------------------------------------------------------------------

bool RemoteDeviceStore::appendAudit(const QString &deviceId, const QString &eventType, const QString &outcome,
                                    const QJsonObject &metadata, const QString &commandId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("INSERT INTO control_audit_events (device_id, event_type, command_id, outcome, created_at, "
                                 "metadata_json) VALUES (?, ?, ?, ?, ?, ?)"));
    query.addBindValue(text(deviceId));
    query.addBindValue(eventType);
    // NULL hors commande : l'unicité ne porte que sur les identifiants de commande.
    query.addBindValue(commandId.isEmpty() ? QVariant(QMetaType(QMetaType::QString)) : QVariant(commandId));
    query.addBindValue(text(outcome));
    query.addBindValue(stamp(QDateTime::currentDateTimeUtc()));
    query.addBindValue(QString::fromUtf8(QJsonDocument(sanitized(metadata)).toJson(QJsonDocument::Compact)));
    return query.exec() ? true : fail(tr("Journal de contrôle"), query.lastError().text());
}

QList<ControlAuditEvent> RemoteDeviceStore::auditEvents(int limit, const QString &deviceId) const
{
    QList<ControlAuditEvent> events;
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT id, device_id, event_type, command_id, outcome, created_at, metadata_json "
                                 "FROM control_audit_events %1 ORDER BY id DESC LIMIT ?")
                      .arg(deviceId.isEmpty() ? QString() : QStringLiteral("WHERE device_id = ?")));
    if (!deviceId.isEmpty())
        query.addBindValue(deviceId);
    query.addBindValue(qBound(1, limit, 5000));
    if (query.exec()) {
        while (query.next()) {
            ControlAuditEvent event;
            event.id = query.value(0).toLongLong();
            event.deviceId = query.value(1).toString();
            event.eventType = query.value(2).toString();
            event.commandId = query.value(3).toString();
            event.outcome = query.value(4).toString();
            event.createdAt = parseStamp(query.value(5));
            event.metadata = QJsonDocument::fromJson(query.value(6).toString().toUtf8()).object();
            events.append(event);
        }
    }
    return events;
}

QString RemoteDeviceStore::commandOutcome(const QString &commandId) const
{
    if (commandId.isEmpty())
        return {};
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT outcome FROM control_audit_events WHERE command_id = ?"));
    query.addBindValue(commandId);
    if (query.exec() && query.next())
        return query.value(0).toString();
    return {};
}

} // namespace lyne
