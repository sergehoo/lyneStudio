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
