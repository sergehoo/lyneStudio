#include "data/Database.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace lyne {

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Database", text);
}
} // namespace

QList<QStringList> Database::migrations()
{
    return {
        // --- Version 1 : schéma initial -------------------------------------
        {
            QStringLiteral("CREATE TABLE settings ("
                           " key TEXT PRIMARY KEY,"
                           " value TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE themes ("
                           " id TEXT PRIMARY KEY,"
                           " name TEXT NOT NULL,"
                           " style TEXT NOT NULL,"
                           " builtin INTEGER NOT NULL DEFAULT 0,"
                           " updated_at TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE media ("
                           " id TEXT PRIMARY KEY,"
                           " name TEXT NOT NULL,"
                           " kind TEXT NOT NULL,"
                           " path TEXT NOT NULL,"
                           " managed INTEGER NOT NULL DEFAULT 0,"
                           " size INTEGER NOT NULL DEFAULT 0,"
                           " duration_ms INTEGER NOT NULL DEFAULT 0,"
                           " width INTEGER NOT NULL DEFAULT 0,"
                           " height INTEGER NOT NULL DEFAULT 0,"
                           " video_codec TEXT NOT NULL DEFAULT '',"
                           " audio_codec TEXT NOT NULL DEFAULT '',"
                           " provenance TEXT NOT NULL DEFAULT '{}',"
                           " imported_at TEXT NOT NULL,"
                           " updated_at TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE songs ("
                           " id TEXT PRIMARY KEY,"
                           " title TEXT NOT NULL,"
                           " author TEXT NOT NULL DEFAULT '',"
                           " copyright TEXT NOT NULL DEFAULT '',"
                           " sections TEXT NOT NULL DEFAULT '[]',"
                           " sequence TEXT NOT NULL DEFAULT '[]',"
                           " search_text TEXT NOT NULL DEFAULT '',"
                           " provenance TEXT NOT NULL DEFAULT '{}',"
                           " updated_at TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE bible_translations ("
                           " id TEXT PRIMARY KEY,"
                           " name TEXT NOT NULL,"
                           " abbreviation TEXT NOT NULL,"
                           " language TEXT NOT NULL DEFAULT '',"
                           " books TEXT NOT NULL DEFAULT '[]',"
                           " verse_count INTEGER NOT NULL DEFAULT 0,"
                           " provenance TEXT NOT NULL DEFAULT '{}',"
                           " imported_at TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE bible_verses ("
                           " translation_id TEXT NOT NULL REFERENCES bible_translations(id) ON DELETE CASCADE,"
                           " book INTEGER NOT NULL,"
                           " chapter INTEGER NOT NULL,"
                           " verse INTEGER NOT NULL,"
                           " text TEXT NOT NULL,"
                           " PRIMARY KEY (translation_id, book, chapter, verse)) WITHOUT ROWID"),

            QStringLiteral("CREATE TABLE services ("
                           " id TEXT PRIMARY KEY,"
                           " name TEXT NOT NULL,"
                           " service_date TEXT NOT NULL DEFAULT '',"
                           " status TEXT NOT NULL DEFAULT 'preparation',"
                           " item_count INTEGER NOT NULL DEFAULT 0,"
                           " document TEXT NOT NULL,"
                           " revision INTEGER NOT NULL DEFAULT 1,"
                           " created_at TEXT NOT NULL,"
                           " updated_at TEXT NOT NULL)"),

            QStringLiteral("CREATE INDEX services_by_update ON services(updated_at DESC)"),
        },

        // --- Version 2 : télécommandes jumelées, sessions et journal de contrôle ---
        // Aucun secret n'est stocké : ni clé privée, ni jeton, ni code en clair.
        {
            QStringLiteral("CREATE TABLE schema_migrations ("
                           " version INTEGER PRIMARY KEY,"
                           " applied_at TEXT NOT NULL)"),

            QStringLiteral("CREATE TABLE paired_devices ("
                           " id TEXT PRIMARY KEY,"
                           " installation_id TEXT NOT NULL,"
                           " name TEXT NOT NULL,"
                           " platform TEXT NOT NULL DEFAULT '',"
                           " public_key TEXT NOT NULL,"
                           " key_fingerprint TEXT NOT NULL,"
                           " role TEXT NOT NULL,"
                           " scopes_json TEXT NOT NULL DEFAULT '[]',"
                           " status TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'revoked')),"
                           " paired_at TEXT NOT NULL,"
                           " last_seen_at TEXT NOT NULL DEFAULT '',"
                           " revoked_at TEXT NOT NULL DEFAULT '',"
                           " auth_epoch INTEGER NOT NULL DEFAULT 1)"),
            QStringLiteral("CREATE UNIQUE INDEX paired_devices_by_key ON paired_devices(installation_id, key_fingerprint)"),
            QStringLiteral("CREATE INDEX paired_devices_by_status ON paired_devices(installation_id, status)"),

            QStringLiteral("CREATE TABLE pending_pairings ("
                           " id TEXT PRIMARY KEY,"
                           " secret_hash TEXT NOT NULL,"
                           " code_hash TEXT NOT NULL DEFAULT '',"
                           " requested_name TEXT NOT NULL DEFAULT '',"
                           " requested_platform TEXT NOT NULL DEFAULT '',"
                           " requested_public_key TEXT NOT NULL DEFAULT '',"
                           " created_at TEXT NOT NULL,"
                           " expires_at TEXT NOT NULL,"
                           " attempt_count INTEGER NOT NULL DEFAULT 0,"
                           " status TEXT NOT NULL DEFAULT 'pending' CHECK (status IN"
                           " ('pending', 'awaiting_approval', 'approved', 'refused', 'expired', 'locked', 'superseded')))"),
            QStringLiteral("CREATE INDEX pending_pairings_by_expiry ON pending_pairings(expires_at)"),

            QStringLiteral("CREATE TABLE remote_sessions ("
                           " id TEXT PRIMARY KEY,"
                           " device_id TEXT NOT NULL REFERENCES paired_devices(id) ON DELETE CASCADE,"
                           " connected_at TEXT NOT NULL,"
                           " last_seen_at TEXT NOT NULL,"
                           " closed_at TEXT NOT NULL DEFAULT '',"
                           " close_reason TEXT NOT NULL DEFAULT '')"),
            QStringLiteral("CREATE INDEX remote_sessions_by_device ON remote_sessions(device_id, connected_at)"),

            // Journal en ajout seul : les déclencheurs refusent toute modification ou suppression.
            QStringLiteral("CREATE TABLE control_audit_events ("
                           " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           " device_id TEXT NOT NULL DEFAULT '',"
                           " event_type TEXT NOT NULL,"
                           " command_id TEXT,"
                           " outcome TEXT NOT NULL DEFAULT '',"
                           " created_at TEXT NOT NULL,"
                           " metadata_json TEXT NOT NULL DEFAULT '{}')"),
            QStringLiteral("CREATE INDEX control_audit_by_device ON control_audit_events(device_id, created_at)"),
            QStringLiteral("CREATE UNIQUE INDEX control_audit_by_command ON control_audit_events(command_id)"
                           " WHERE command_id IS NOT NULL"),
            QStringLiteral("CREATE TRIGGER control_audit_no_update BEFORE UPDATE ON control_audit_events"
                           " BEGIN SELECT RAISE(ABORT, 'journal de controle en ajout seul'); END"),
            QStringLiteral("CREATE TRIGGER control_audit_no_delete BEFORE DELETE ON control_audit_events"
                           " BEGIN SELECT RAISE(ABORT, 'journal de controle en ajout seul'); END"),
        },

        // --- Version 3 : synchronisation avec Lyne Admin ------------------------------
        // La clé privée du poste n'est pas ici : elle reste dans le Trousseau.
        {
            // Le lien du poste avec une organisation : zéro ou une ligne.
            QStringLiteral("CREATE TABLE sync_link ("
                           " id INTEGER PRIMARY KEY CHECK (id = 1),"
                           " server_url TEXT NOT NULL,"
                           " organization_id TEXT NOT NULL,"
                           " organization_name TEXT NOT NULL DEFAULT '',"
                           " installation_id TEXT NOT NULL,"
                           " installation_name TEXT NOT NULL DEFAULT '',"
                           " key_label TEXT NOT NULL,"
                           " key_fingerprint TEXT NOT NULL DEFAULT '',"
                           " change_cursor INTEGER NOT NULL DEFAULT 0,"
                           " status TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'revoked')),"
                           " linked_at TEXT NOT NULL,"
                           " last_sync_at TEXT NOT NULL DEFAULT '',"
                           " last_error TEXT NOT NULL DEFAULT '')"),

            // Où en est chaque service par rapport au serveur. Une révision reçue
            // mais pas encore appliquée (conflit, service ouvert) est gardée ici.
            QStringLiteral("CREATE TABLE sync_services ("
                           " service_id TEXT PRIMARY KEY,"
                           " base_revision INTEGER NOT NULL DEFAULT 0,"
                           " base_checksum TEXT NOT NULL DEFAULT '',"
                           " local_checksum TEXT NOT NULL DEFAULT '',"
                           " state TEXT NOT NULL DEFAULT 'synced'"
                           "   CHECK (state IN ('synced', 'conflict', 'update', 'rejected', 'ignored')),"
                           " remote_revision INTEGER NOT NULL DEFAULT 0,"
                           " remote_checksum TEXT NOT NULL DEFAULT '',"
                           " remote_title TEXT NOT NULL DEFAULT '',"
                           " remote_manifest TEXT NOT NULL DEFAULT '',"
                           " message TEXT NOT NULL DEFAULT '',"
                           " updated_at TEXT NOT NULL)"),

            // File d'envoi : chaque publication y est figée avec un identifiant
            // stable, et y reste tant que le serveur n'a pas répondu.
            QStringLiteral("CREATE TABLE sync_outbox ("
                           " seq INTEGER PRIMARY KEY AUTOINCREMENT,"
                           " operation_id TEXT NOT NULL UNIQUE,"
                           " service_id TEXT NOT NULL,"
                           " action TEXT NOT NULL CHECK (action IN ('create', 'revise')),"
                           " base_revision INTEGER NOT NULL,"
                           " title TEXT NOT NULL,"
                           " manifest TEXT NOT NULL,"
                           " checksum TEXT NOT NULL,"
                           " created_at TEXT NOT NULL,"
                           " attempts INTEGER NOT NULL DEFAULT 0,"
                           " last_attempt_at TEXT NOT NULL DEFAULT '',"
                           " last_error TEXT NOT NULL DEFAULT '')"),
            QStringLiteral("CREATE INDEX sync_outbox_by_service ON sync_outbox(service_id)"),
        },

        // --- Version 4 : médias échangés avec Lyne Admin ------------------------------
        // Où en est chaque média cité par un service synchronisé : déposé sur le
        // serveur, reçu, absent du serveur, refusé, illisible sur ce poste.
        {
            QStringLiteral("CREATE TABLE sync_media ("
                           " media_id TEXT PRIMARY KEY,"
                           " sha256 TEXT NOT NULL DEFAULT '',"
                           " size INTEGER NOT NULL DEFAULT 0,"
                           " modified_at TEXT NOT NULL DEFAULT '',"
                           " state TEXT NOT NULL DEFAULT 'unknown'"
                           "   CHECK (state IN ('unknown', 'uploaded', 'downloaded', 'received', 'absent', 'differs', 'refused', 'unreadable')),"
                           " message TEXT NOT NULL DEFAULT '',"
                           " pending_path TEXT NOT NULL DEFAULT '',"
                           " attempts INTEGER NOT NULL DEFAULT 0,"
                           " next_attempt_at TEXT NOT NULL DEFAULT '',"
                           " updated_at TEXT NOT NULL)"),
        },

        // --- Version 5 : bibliothèque de contenus enrichie ----------------------------
        // Repères posés par l'organisation sur n'importe quel contenu (chant, média,
        // élément gardé, modèle de titre) : favori, mots-clés, langue, catégorie. Et les
        // éléments du déroulé gardés pour être réutilisés (annonces, titres, versets…).
        {
            QStringLiteral("CREATE TABLE content_marks ("
                           " kind TEXT NOT NULL,"
                           " content_id TEXT NOT NULL,"
                           " favorite INTEGER NOT NULL DEFAULT 0,"
                           " tags TEXT NOT NULL DEFAULT '[]',"
                           " language TEXT NOT NULL DEFAULT '',"
                           " category TEXT NOT NULL DEFAULT '',"
                           " updated_at TEXT NOT NULL,"
                           " PRIMARY KEY (kind, content_id)) WITHOUT ROWID"),
            QStringLiteral("CREATE TABLE library_items ("
                           " id TEXT PRIMARY KEY,"
                           " kind TEXT NOT NULL,"
                           " title TEXT NOT NULL,"
                           " search_text TEXT NOT NULL DEFAULT '',"
                           " content TEXT NOT NULL,"
                           " provenance TEXT NOT NULL DEFAULT '{}',"
                           " created_at TEXT NOT NULL,"
                           " updated_at TEXT NOT NULL)"),
        },
        // Version 6 : dossiers de rangement des médias, listes de lecture.
        {
            QStringLiteral("ALTER TABLE media ADD COLUMN folder TEXT NOT NULL DEFAULT ''"),
            QStringLiteral("CREATE TABLE playlists ("
                           " id TEXT PRIMARY KEY,"
                           " name TEXT NOT NULL,"
                           " media_ids TEXT NOT NULL DEFAULT '[]',"
                           " created_at TEXT NOT NULL,"
                           " updated_at TEXT NOT NULL)"),
        },
    };
}

Database::Database()
    : m_connectionName(QStringLiteral("lyne-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

Database::~Database()
{
    close();
}

QSqlDatabase Database::handle() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool Database::isOpen() const
{
    return QSqlDatabase::contains(m_connectionName) && handle().isOpen();
}

void Database::close()
{
    if (!QSqlDatabase::contains(m_connectionName))
        return;
    {
        QSqlDatabase db = handle();
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

bool Database::execute(const QString &sql)
{
    QSqlQuery query(handle());
    if (!query.exec(sql)) {
        m_lastError = tr("Erreur SQL : %1 — %2").arg(query.lastError().text(), sql.left(80));
        return false;
    }
    return true;
}

int Database::schemaVersion() const
{
    QSqlQuery query(handle());
    if (query.exec(QStringLiteral("PRAGMA user_version")) && query.next())
        return query.value(0).toInt();
    return -1;
}

bool Database::applyPragmas()
{
    // WAL + synchronous FULL : une écriture validée survit à un arrêt brutal
    // de l'application comme à une coupure de courant.
    return execute(QStringLiteral("PRAGMA journal_mode = WAL"))
        && execute(QStringLiteral("PRAGMA synchronous = FULL"))
        && execute(QStringLiteral("PRAGMA foreign_keys = ON"));
}

bool Database::open(const QString &filePath)
{
    close();
    m_lastError.clear();
    m_lastBackupPath.clear();
    m_filePath = filePath;

    const QFileInfo info(filePath);
    if (!QDir().mkpath(info.absolutePath())) {
        m_lastError = tr("Impossible de créer le dossier %1.").arg(info.absolutePath());
        return false;
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    if (!db.isValid()) {
        m_lastError = tr("Pilote SQLite indisponible dans cette installation de Qt.");
        return false;
    }
    db.setDatabaseName(filePath);
    if (!db.open()) {
        m_lastError = tr("Ouverture de la base impossible : %1").arg(db.lastError().text());
        close();
        return false;
    }

    const int version = schemaVersion();
    if (version < 0) {
        m_lastError = tr("Ce fichier n'est pas une base Lyne lisible : %1").arg(filePath);
        close();
        return false;
    }
    if (version > kSchemaVersion) {
        // Base écrite par une version plus récente : on n'y touche pas.
        m_lastError = tr("Cette base a été créée par une version plus récente de Lyne Studio "
                         "(schéma %1, ce programme connaît le schéma %2). Elle n'a pas été modifiée.")
                          .arg(version)
                          .arg(kSchemaVersion);
        close();
        return false;
    }

    if (!applyPragmas()) {
        close();
        return false;
    }

    if (version < kSchemaVersion && !migrate(version)) {
        close();
        return false;
    }
    return true;
}

QString Database::backupBeforeMigration(int fromVersion)
{
    // Une base vide (version 0) n'a rien à sauvegarder.
    if (fromVersion == 0)
        return {};

    const QFileInfo info(m_filePath);
    const QString target = info.absolutePath()
        + QStringLiteral("/%1.schema-%2.%3.sauvegarde")
              .arg(info.fileName())
              .arg(fromVersion)
              .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    return backupTo(target) ? target : QString();
}

bool Database::backupTo(const QString &targetPath)
{
    if (!isOpen()) {
        m_lastError = tr("Aucune base ouverte à sauvegarder.");
        return false;
    }
    if (QFile::exists(targetPath) && !QFile::remove(targetPath)) {
        m_lastError = tr("Impossible de remplacer %1.").arg(targetPath);
        return false;
    }

    // VACUUM INTO produit une copie cohérente, y compris en mode WAL.
    QSqlQuery query(handle());
    query.prepare(QStringLiteral("VACUUM INTO ?"));
    query.addBindValue(targetPath);
    if (!query.exec()) {
        m_lastError = tr("Sauvegarde impossible vers %1 : %2").arg(targetPath, query.lastError().text());
        return false;
    }
    return true;
}

bool Database::migrate(int fromVersion)
{
    const QList<QStringList> steps = migrations();

    if (fromVersion > 0) {
        m_lastBackupPath = backupBeforeMigration(fromVersion);
        if (m_lastBackupPath.isEmpty()) {
            // Pas de migration sans filet.
            if (m_lastError.isEmpty())
                m_lastError = tr("Sauvegarde préalable impossible : migration annulée.");
            return false;
        }
    }

    QSqlDatabase db = handle();
    if (!db.transaction()) {
        m_lastError = tr("Impossible de démarrer la migration : %1").arg(db.lastError().text());
        return false;
    }

    for (int version = fromVersion; version < kSchemaVersion; ++version) {
        for (const QString &statement : steps.at(version)) {
            if (!execute(statement)) {
                db.rollback();
                return false;
            }
        }
    }

    // Registre des migrations (tenu depuis la version 2). Les versions déjà
    // en place avant sa création y figurent sans date.
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (int version = 1; version <= kSchemaVersion; ++version) {
        QSqlQuery record(db);
        record.prepare(QStringLiteral("INSERT OR IGNORE INTO schema_migrations (version, applied_at) VALUES (?, ?)"));
        record.addBindValue(version);
        record.addBindValue(version > fromVersion ? now : QStringLiteral(""));
        if (!record.exec()) {
            m_lastError = tr("Registre des migrations non mis à jour : %1").arg(record.lastError().text());
            db.rollback();
            return false;
        }
    }

    // user_version ne se paramètre pas : la valeur est une constante entière du programme.
    if (!execute(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion))) {
        db.rollback();
        return false;
    }

    if (!db.commit()) {
        m_lastError = tr("Migration non validée : %1").arg(db.lastError().text());
        db.rollback();
        return false;
    }
    return true;
}

} // namespace lyne
