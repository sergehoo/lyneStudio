#include "core/Journal.h"

#include <QDir>
#include <QTextStream>
#include <QtDebug>

namespace lyne {

namespace {
Journal *g_instance = nullptr;
}

Journal::Journal(QObject *parent)
    : QAbstractListModel(parent)
{
    if (!g_instance)
        g_instance = this;
}

Journal::~Journal()
{
    if (g_instance == this)
        g_instance = nullptr;
}

Journal *Journal::instance()
{
    return g_instance;
}

bool Journal::openLogFile(const QString &directory)
{
    QDir dir(directory);
    if (!dir.mkpath(QStringLiteral(".")))
        return false;

    if (m_file.isOpen())
        m_file.close();

    const QString name = QStringLiteral("lyne-studio-%1.log")
                             .arg(QDate::currentDate().toString(Qt::ISODate));
    m_file.setFileName(dir.filePath(name));
    const bool ok = m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    emit logFilePathChanged();
    return ok;
}

QString Journal::logFileDisplayPath() const
{
    QString path = m_file.fileName();
    const QString home = QDir::homePath();
    if (!home.isEmpty() && path.startsWith(home))
        path.replace(0, home.size(), QStringLiteral("~"));
    return path;
}

int Journal::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant Journal::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};

    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case TimeRole:
        return entry.time.toString(QStringLiteral("HH:mm:ss.zzz"));
    case LevelRole:
        return levelName(entry.level);
    case CategoryRole:
        return entry.category;
    case MessageRole:
    case Qt::DisplayRole:
        return entry.message;
    default:
        return {};
    }
}

QHash<int, QByteArray> Journal::roleNames() const
{
    return {
        { TimeRole, "time" },
        { LevelRole, "level" },
        { CategoryRole, "category" },
        { MessageRole, "message" },
    };
}

QString Journal::lastMessage() const
{
    return m_entries.isEmpty() ? QString() : m_entries.constLast().message;
}

QString Journal::lastLevel() const
{
    return m_entries.isEmpty() ? QString() : levelName(m_entries.constLast().level);
}

QString Journal::levelName(Level level)
{
    switch (level) {
    case Level::Info:
        return QStringLiteral("info");
    case Level::Warning:
        return QStringLiteral("avertissement");
    case Level::Error:
        return QStringLiteral("erreur");
    }
    return QStringLiteral("info");
}

QString Journal::formatLine(const Entry &entry)
{
    return QStringLiteral("%1 [%2] [%3] %4")
        .arg(entry.time.toString(Qt::ISODateWithMs),
             levelName(entry.level).toUpper(),
             entry.category,
             entry.message);
}

void Journal::append(Level level, const QString &category, const QString &message)
{
    const Entry entry { QDateTime::currentDateTime(), level, category, message };

    if (m_entries.size() >= kMaxEntries) {
        beginRemoveRows({}, 0, 0);
        m_entries.removeFirst();
        endRemoveRows();
    }

    beginInsertRows({}, int(m_entries.size()), int(m_entries.size()));
    m_entries.append(entry);
    endInsertRows();

    if (m_file.isOpen()) {
        QTextStream stream(&m_file);
        stream << formatLine(entry) << '\n';
        stream.flush();
    }

    emit countChanged();
    emit entryAppended(level, category, message);
}

void Journal::info(const QString &category, const QString &message)
{
    append(Level::Info, category, message);
}

void Journal::warning(const QString &category, const QString &message)
{
    append(Level::Warning, category, message);
}

void Journal::error(const QString &category, const QString &message)
{
    append(Level::Error, category, message);
}

QString Journal::exportTo(const QUrl &fileUrl) const
{
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (path.isEmpty())
        return tr("Aucun fichier de destination indiqué.");

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return tr("Impossible d'écrire « %1 » : %2").arg(path, file.errorString());

    QTextStream stream(&file);
    for (const Entry &entry : m_entries)
        stream << formatLine(entry) << '\n';
    return {};
}

void Journal::clear()
{
    if (m_entries.isEmpty())
        return;
    beginResetModel();
    m_entries.clear();
    endResetModel();
    emit countChanged();
}

void logInfo(const QString &category, const QString &message)
{
    if (auto *journal = Journal::instance())
        journal->info(category, message);
    else
        qInfo().noquote() << '[' << category << ']' << message;
}

void logWarning(const QString &category, const QString &message)
{
    if (auto *journal = Journal::instance())
        journal->warning(category, message);
    else
        qWarning().noquote() << '[' << category << ']' << message;
}

void logError(const QString &category, const QString &message)
{
    if (auto *journal = Journal::instance())
        journal->error(category, message);
    else
        qCritical().noquote() << '[' << category << ']' << message;
}

} // namespace lyne
