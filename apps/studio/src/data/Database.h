#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace lyne {

// Base locale SQLite de Lyne Studio : ouverture, migrations versionnées et
// sauvegarde avant migration. Tout reste sur le poste ; aucune connexion
// réseau n'est jamais nécessaire.
class Database
{
public:
    // Version du schéma que ce programme sait lire et écrire.
    static constexpr int kSchemaVersion = 3;

    Database();
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    // Ouvre (et crée au besoin) la base. Une base plus ancienne est
    // sauvegardée puis migrée ; une base plus récente que ce programme est
    // refusée sans être modifiée. Renvoie false et renseigne lastError().
    bool open(const QString &filePath);
    void close();
    bool isOpen() const;

    QString filePath() const { return m_filePath; }
    QString lastError() const { return m_lastError; }
    int schemaVersion() const;

    // Copie de sauvegarde créée lors de la dernière migration, s'il y en a eu une.
    QString lastBackupPath() const { return m_lastBackupPath; }

    // Sauvegarde à la demande vers un fichier (la base reste ouverte).
    bool backupTo(const QString &targetPath);

    QSqlDatabase handle() const;

    // Instructions de chaque migration, par version d'arrivée (index 0 → version 1).
    static QList<QStringList> migrations();

private:
    bool applyPragmas();
    bool migrate(int fromVersion);
    bool execute(const QString &sql);
    QString backupBeforeMigration(int fromVersion);

    QString m_connectionName;
    QString m_filePath;
    QString m_lastError;
    QString m_lastBackupPath;
};

} // namespace lyne
