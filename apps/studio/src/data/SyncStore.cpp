#include "data/SyncStore.h"

#include "data/Database.h"

#include <QCoreApplication>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::SyncStore", text);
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

const QString kStateColumns = QStringLiteral(
    "service_id, base_revision, base_checksum, local_checksum, state, remote_revision, remote_checksum, remote_title, "
    "remote_manifest, message, updated_at");

SyncServiceState readState(const QSqlQuery &query)
{
    SyncServiceState state;
    state.serviceId = query.value(0).toString();
    state.baseRevision = query.value(1).toInt();
    state.baseChecksum = query.value(2).toString();
    state.localChecksum = query.value(3).toString();
    state.state = query.value(4).toString();
    state.remoteRevision = query.value(5).toInt();
    state.remoteChecksum = query.value(6).toString();
    state.remoteTitle = query.value(7).toString();
    state.remoteManifest = query.value(8).toString().toUtf8();
    state.message = query.value(9).toString();
    state.updatedAt = parseStamp(query.value(10));
    return state;
}

const QString kOperationColumns = QStringLiteral(
    "seq, operation_id, service_id, action, base_revision, title, manifest, checksum, created_at, attempts, last_attempt_at, last_error");

SyncOperation readOperation(const QSqlQuery &query)
{
    SyncOperation operation;
    operation.seq = query.value(0).toLongLong();
    operation.operationId = query.value(1).toString();
    operation.serviceId = query.value(2).toString();
    operation.action = query.value(3).toString();
    operation.baseRevision = query.value(4).toInt();
    operation.title = query.value(5).toString();
    operation.manifest = query.value(6).toString().toUtf8();
    operation.checksum = query.value(7).toString();
    operation.createdAt = parseStamp(query.value(8));
    operation.attempts = query.value(9).toInt();
    operation.lastAttemptAt = parseStamp(query.value(10));
    operation.lastError = query.value(11).toString();
    return operation;
}

} // namespace

SyncStore::SyncStore(Database *database)
    : m_database(database)
{
}

bool SyncStore::fail(const QString &what, const QString &detail) const
{
    m_lastError = QStringLiteral("%1 : %2").arg(what, detail);
    return false;
}

bool SyncStore::begin()
{
    return m_database->handle().transaction() ? true : fail(tr("Synchronisation"), m_database->handle().lastError().text());
}

bool SyncStore::commit()
{
    return m_database->handle().commit() ? true : fail(tr("Synchronisation"), m_database->handle().lastError().text());
}

void SyncStore::rollback()
{
    m_database->handle().rollback();
}

// --- Lien --------------------------------------------------------------------------------

SyncLink SyncStore::link() const
{
    QSqlQuery query(m_database->handle());
    if (!query.exec(QStringLiteral(
            "SELECT server_url, organization_id, organization_name, installation_id, installation_name, key_label, "
            "key_fingerprint, change_cursor, status, linked_at, last_sync_at, last_error FROM sync_link WHERE id = 1"))
        || !query.next())
        return {};
    SyncLink link;
    link.serverUrl = query.value(0).toString();
    link.organizationId = query.value(1).toString();
    link.organizationName = query.value(2).toString();
    link.installationId = query.value(3).toString();
    link.installationName = query.value(4).toString();
    link.keyLabel = query.value(5).toString();
    link.keyFingerprint = query.value(6).toString();
    link.cursor = query.value(7).toLongLong();
    link.status = query.value(8).toString();
    link.linkedAt = parseStamp(query.value(9));
    link.lastSyncAt = parseStamp(query.value(10));
    link.lastError = query.value(11).toString();
    return link;
}

bool SyncStore::saveLink(const SyncLink &link)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral(
        "INSERT INTO sync_link (id, server_url, organization_id, organization_name, installation_id, installation_name, "
        "key_label, key_fingerprint, change_cursor, status, linked_at, last_sync_at, last_error) "
        "VALUES (1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET server_url = excluded.server_url, organization_id = excluded.organization_id, "
        "organization_name = excluded.organization_name, installation_id = excluded.installation_id, "
        "installation_name = excluded.installation_name, key_label = excluded.key_label, "
        "key_fingerprint = excluded.key_fingerprint, change_cursor = excluded.change_cursor, status = excluded.status, "
        "linked_at = excluded.linked_at, last_sync_at = excluded.last_sync_at, last_error = excluded.last_error"));
    query.addBindValue(text(link.serverUrl));
    query.addBindValue(text(link.organizationId));
    query.addBindValue(text(link.organizationName));
    query.addBindValue(text(link.installationId));
    query.addBindValue(text(link.installationName));
    query.addBindValue(text(link.keyLabel));
    query.addBindValue(text(link.keyFingerprint));
    query.addBindValue(link.cursor);
    query.addBindValue(text(link.status));
    query.addBindValue(stamp(link.linkedAt));
    query.addBindValue(stamp(link.lastSyncAt));
    query.addBindValue(text(link.lastError));
    return query.exec() ? true : fail(tr("Lien avec Lyne Admin"), query.lastError().text());
}

bool SyncStore::setCursor(qint64 cursor)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE sync_link SET change_cursor = ? WHERE id = 1"));
    query.addBindValue(cursor);
    return query.exec() ? true : fail(tr("Curseur de synchronisation"), query.lastError().text());
}

bool SyncStore::setLinkStatus(const QString &status, const QString &error)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("UPDATE sync_link SET status = ?, last_error = ? WHERE id = 1"));
    query.addBindValue(text(status));
    query.addBindValue(text(error));
    return query.exec() ? true : fail(tr("Lien avec Lyne Admin"), query.lastError().text());
}

bool SyncStore::noteSync(const QDateTime &when, const QString &error)
{
    QSqlQuery query(m_database->handle());
    if (error.isEmpty()) {
        query.prepare(QStringLiteral("UPDATE sync_link SET last_sync_at = ?, last_error = '' WHERE id = 1"));
        query.addBindValue(stamp(when));
    } else {
        query.prepare(QStringLiteral("UPDATE sync_link SET last_error = ? WHERE id = 1"));
        query.addBindValue(error);
    }
    return query.exec() ? true : fail(tr("Lien avec Lyne Admin"), query.lastError().text());
}

bool SyncStore::clearAll()
{
    if (!begin())
        return false;
    for (const char *table : { "sync_outbox", "sync_services", "sync_media", "sync_link" }) {
        QSqlQuery query(m_database->handle());
        if (!query.exec(QStringLiteral("DELETE FROM %1").arg(QLatin1String(table)))) {
            const QString detail = query.lastError().text();
            rollback();
            return fail(tr("Retrait du lien"), detail);
        }
    }
    return commit();
}

// --- Services -------------------------------------------------------------------------------

SyncServiceState SyncStore::serviceState(const QString &serviceId) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM sync_services WHERE service_id = ?").arg(kStateColumns));
    query.addBindValue(serviceId);
    if (!query.exec() || !query.next())
        return {};
    return readState(query);
}

QList<SyncServiceState> SyncStore::serviceStates() const
{
    QList<SyncServiceState> states;
    QSqlQuery query(m_database->handle());
    if (query.exec(QStringLiteral("SELECT %1 FROM sync_services ORDER BY service_id").arg(kStateColumns))) {
        while (query.next())
            states.append(readState(query));
    }
    return states;
}

bool SyncStore::saveServiceState(const SyncServiceState &state)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral(
        "INSERT INTO sync_services (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(service_id) DO UPDATE SET base_revision = excluded.base_revision, base_checksum = excluded.base_checksum, "
        "local_checksum = excluded.local_checksum, state = excluded.state, remote_revision = excluded.remote_revision, "
        "remote_checksum = excluded.remote_checksum, remote_title = excluded.remote_title, "
        "remote_manifest = excluded.remote_manifest, message = excluded.message, updated_at = excluded.updated_at")
                      .arg(kStateColumns));
    query.addBindValue(text(state.serviceId));
    query.addBindValue(state.baseRevision);
    query.addBindValue(text(state.baseChecksum));
    query.addBindValue(text(state.localChecksum));
    query.addBindValue(text(state.state));
    query.addBindValue(state.remoteRevision);
    query.addBindValue(text(state.remoteChecksum));
    query.addBindValue(text(state.remoteTitle));
    query.addBindValue(text(QString::fromUtf8(state.remoteManifest)));
    query.addBindValue(text(state.message));
    query.addBindValue(stamp(QDateTime::currentDateTimeUtc()));
    return query.exec() ? true : fail(tr("État de synchronisation"), query.lastError().text());
}

bool SyncStore::removeServiceState(const QString &serviceId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM sync_services WHERE service_id = ?"));
    query.addBindValue(serviceId);
    return query.exec() ? true : fail(tr("État de synchronisation"), query.lastError().text());
}

// --- Médias -----------------------------------------------------------------------------------

namespace {

const QString kMediaColumns = QStringLiteral(
    "media_id, sha256, size, modified_at, state, message, pending_path, attempts, next_attempt_at, updated_at");

SyncMediaState readMedia(const QSqlQuery &query)
{
    SyncMediaState state;
    state.mediaId = query.value(0).toString();
    state.sha256 = query.value(1).toString();
    state.size = query.value(2).toLongLong();
    state.modifiedAt = parseStamp(query.value(3));
    state.state = query.value(4).toString();
    state.message = query.value(5).toString();
    state.pendingPath = query.value(6).toString();
    state.attempts = query.value(7).toInt();
    state.nextAttemptAt = parseStamp(query.value(8));
    state.updatedAt = parseStamp(query.value(9));
    return state;
}

} // namespace

SyncMediaState SyncStore::mediaState(const QString &mediaId) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM sync_media WHERE media_id = ?").arg(kMediaColumns));
    query.addBindValue(mediaId);
    if (!query.exec() || !query.next())
        return {};
    return readMedia(query);
}

QList<SyncMediaState> SyncStore::mediaStates() const
{
    QList<SyncMediaState> states;
    QSqlQuery query(m_database->handle());
    if (query.exec(QStringLiteral("SELECT %1 FROM sync_media ORDER BY media_id").arg(kMediaColumns))) {
        while (query.next())
            states.append(readMedia(query));
    }
    return states;
}

bool SyncStore::saveMediaState(const SyncMediaState &state)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral(
        "INSERT INTO sync_media (%1) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(media_id) DO UPDATE SET sha256 = excluded.sha256, size = excluded.size, modified_at = excluded.modified_at, "
        "state = excluded.state, message = excluded.message, pending_path = excluded.pending_path, attempts = excluded.attempts, "
        "next_attempt_at = excluded.next_attempt_at, updated_at = excluded.updated_at")
                      .arg(kMediaColumns));
    query.addBindValue(text(state.mediaId));
    query.addBindValue(text(state.sha256));
    query.addBindValue(state.size);
    query.addBindValue(stamp(state.modifiedAt));
    query.addBindValue(text(state.state));
    query.addBindValue(text(state.message));
    query.addBindValue(text(state.pendingPath));
    query.addBindValue(state.attempts);
    query.addBindValue(stamp(state.nextAttemptAt));
    query.addBindValue(stamp(QDateTime::currentDateTimeUtc()));
    return query.exec() ? true : fail(tr("État des médias"), query.lastError().text());
}

bool SyncStore::removeMediaState(const QString &mediaId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM sync_media WHERE media_id = ?"));
    query.addBindValue(mediaId);
    return query.exec() ? true : fail(tr("État des médias"), query.lastError().text());
}

// --- File d'envoi ---------------------------------------------------------------------------

bool SyncStore::enqueue(SyncOperation &operation)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral(
        "INSERT INTO sync_outbox (operation_id, service_id, action, base_revision, title, manifest, checksum, created_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(text(operation.operationId));
    query.addBindValue(text(operation.serviceId));
    query.addBindValue(text(operation.action));
    query.addBindValue(operation.baseRevision);
    query.addBindValue(text(operation.title));
    query.addBindValue(text(QString::fromUtf8(operation.manifest)));
    query.addBindValue(text(operation.checksum));
    query.addBindValue(stamp(operation.createdAt.isValid() ? operation.createdAt : QDateTime::currentDateTimeUtc()));
    if (!query.exec())
        return fail(tr("File d'envoi"), query.lastError().text());
    operation.seq = query.lastInsertId().toLongLong();
    return true;
}

QList<SyncOperation> SyncStore::pending() const
{
    QList<SyncOperation> operations;
    QSqlQuery query(m_database->handle());
    if (query.exec(QStringLiteral("SELECT %1 FROM sync_outbox ORDER BY seq").arg(kOperationColumns))) {
        while (query.next())
            operations.append(readOperation(query));
    }
    return operations;
}

SyncOperation SyncStore::pendingFor(const QString &serviceId) const
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("SELECT %1 FROM sync_outbox WHERE service_id = ? ORDER BY seq LIMIT 1").arg(kOperationColumns));
    query.addBindValue(serviceId);
    if (!query.exec() || !query.next())
        return {};
    return readOperation(query);
}

int SyncStore::pendingCount() const
{
    QSqlQuery query(m_database->handle());
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM sync_outbox")) || !query.next())
        return 0;
    return query.value(0).toInt();
}

bool SyncStore::replaceUnsent(const QString &operationId, const QString &title, const QByteArray &manifest, const QString &checksum)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral(
        "UPDATE sync_outbox SET title = ?, manifest = ?, checksum = ? WHERE operation_id = ? AND attempts = 0"));
    query.addBindValue(text(title));
    query.addBindValue(text(QString::fromUtf8(manifest)));
    query.addBindValue(text(checksum));
    query.addBindValue(operationId);
    if (!query.exec())
        return fail(tr("File d'envoi"), query.lastError().text());
    return query.numRowsAffected() == 1;
}

bool SyncStore::noteAttempt(const QStringList &operationIds, const QDateTime &when, const QString &error)
{
    for (const QString &operationId : operationIds) {
        QSqlQuery query(m_database->handle());
        query.prepare(QStringLiteral(
            "UPDATE sync_outbox SET attempts = attempts + 1, last_attempt_at = ?, last_error = ? WHERE operation_id = ?"));
        query.addBindValue(stamp(when));
        query.addBindValue(text(error));
        query.addBindValue(operationId);
        if (!query.exec())
            return fail(tr("File d'envoi"), query.lastError().text());
    }
    return true;
}

bool SyncStore::noteFailure(const QStringList &operationIds, const QString &error)
{
    for (const QString &operationId : operationIds) {
        QSqlQuery query(m_database->handle());
        query.prepare(QStringLiteral("UPDATE sync_outbox SET last_error = ? WHERE operation_id = ?"));
        query.addBindValue(text(error));
        query.addBindValue(operationId);
        if (!query.exec())
            return fail(tr("File d'envoi"), query.lastError().text());
    }
    return true;
}

bool SyncStore::removeOperation(const QString &operationId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM sync_outbox WHERE operation_id = ?"));
    query.addBindValue(operationId);
    return query.exec() ? true : fail(tr("File d'envoi"), query.lastError().text());
}

int SyncStore::removeOperationsFor(const QString &serviceId)
{
    QSqlQuery query(m_database->handle());
    query.prepare(QStringLiteral("DELETE FROM sync_outbox WHERE service_id = ?"));
    query.addBindValue(serviceId);
    if (!query.exec()) {
        fail(tr("File d'envoi"), query.lastError().text());
        return -1;
    }
    return query.numRowsAffected();
}

} // namespace lyne
