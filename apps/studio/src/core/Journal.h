#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QFile>
#include <QString>
#include <QUrl>

namespace lyne {

// Journal technique local : mémoire (affichage) + fichier texte (diagnostic).
// Toutes les écritures se font sur le fil principal.
class Journal : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY countChanged)
    Q_PROPERTY(QString lastLevel READ lastLevel NOTIFY countChanged)
    Q_PROPERTY(QString logFilePath READ logFilePath NOTIFY logFilePathChanged)
    Q_PROPERTY(QString logFileDisplayPath READ logFileDisplayPath NOTIFY logFilePathChanged)

public:
    enum class Level { Info, Warning, Error };
    Q_ENUM(Level)

    enum Roles {
        TimeRole = Qt::UserRole + 1,
        LevelRole,
        CategoryRole,
        MessageRole,
    };

    struct Entry {
        QDateTime time;
        Level level;
        QString category;
        QString message;
    };

    explicit Journal(QObject *parent = nullptr);
    ~Journal() override;

    // Instance active (la première créée). Peut être nulle dans les tests.
    static Journal *instance();

    // Ouvre le fichier journal du jour dans `directory` (créé si besoin).
    bool openLogFile(const QString &directory);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_entries.size()); }
    QString lastMessage() const;
    QString lastLevel() const;
    QString logFilePath() const { return m_file.fileName(); }
    // Même chemin, dossier personnel abrégé en « ~ » pour l'affichage.
    QString logFileDisplayPath() const;
    const QList<Entry> &entries() const { return m_entries; }

    void append(Level level, const QString &category, const QString &message);

    Q_INVOKABLE void info(const QString &category, const QString &message);
    Q_INVOKABLE void warning(const QString &category, const QString &message);
    Q_INVOKABLE void error(const QString &category, const QString &message);

    // Exporte le journal en mémoire vers un fichier texte. Renvoie un message
    // d'erreur lisible, ou une chaîne vide en cas de succès.
    Q_INVOKABLE QString exportTo(const QUrl &fileUrl) const;
    Q_INVOKABLE void clear();

    static QString levelName(Level level);

signals:
    void countChanged();
    void logFilePathChanged();
    void entryAppended(lyne::Journal::Level level, const QString &category, const QString &message);

private:
    static QString formatLine(const Entry &entry);

    QList<Entry> m_entries;
    QFile m_file;
    static constexpr int kMaxEntries = 2000;
};

// Raccourcis utilisables depuis n'importe quel module ; retombent sur
// qInfo/qWarning quand aucun journal n'est actif.
void logInfo(const QString &category, const QString &message);
void logWarning(const QString &category, const QString &message);
void logError(const QString &category, const QString &message);

} // namespace lyne
