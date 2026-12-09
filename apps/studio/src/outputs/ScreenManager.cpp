#include "outputs/ScreenManager.h"

#include "core/Journal.h"

#include <QGuiApplication>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("écrans");
}

QString ScreenInfo::resolutionText() const
{
    QString text = QStringLiteral("%1 × %2 px").arg(pixelSize.width()).arg(pixelSize.height());
    if (refreshRate > 0.0)
        text += QStringLiteral(" · %1 Hz").arg(refreshRate, 0, 'f', refreshRate == qRound(refreshRate) ? 0 : 2);
    if (!qFuzzyCompare(devicePixelRatio, 1.0))
        text += QStringLiteral(" · échelle ×%1").arg(devicePixelRatio, 0, 'g', 3);
    return text;
}

QString ScreenInfo::positionText() const
{
    return QStringLiteral("(%1, %2)").arg(geometry.x()).arg(geometry.y());
}

ScreenManager::ScreenManager(QObject *parent)
    : QAbstractListModel(parent)
{
    qRegisterMetaType<lyne::ScreenInfo>();

    auto *app = qGuiApp;
    for (QScreen *screen : app->screens())
        onScreenAdded(screen);

    connect(app, &QGuiApplication::screenAdded, this, &ScreenManager::onScreenAdded);
    connect(app, &QGuiApplication::screenRemoved, this, &ScreenManager::onScreenRemoved);
    connect(app, &QGuiApplication::primaryScreenChanged, this, &ScreenManager::onPrimaryChanged);
}

int ScreenManager::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant ScreenManager::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};

    const ScreenInfo &info = m_entries.at(index.row()).info;
    switch (role) {
    case IdRole:
        return info.id;
    case NameRole:
    case Qt::DisplayRole:
        return info.name;
    case DetailsRole: {
        QStringList parts;
        if (!info.manufacturer.isEmpty())
            parts << info.manufacturer;
        if (!info.model.isEmpty() && info.model != info.name)
            parts << info.model;
        if (!info.serialNumber.isEmpty())
            parts << tr("n° de série %1").arg(info.serialNumber);
        return parts.join(QStringLiteral(" · "));
    }
    case ResolutionRole:
        return info.resolutionText();
    case PositionRole:
        return info.positionText();
    case RefreshRateRole:
        return info.refreshRate;
    case PrimaryRole:
        return info.primary;
    default:
        return {};
    }
}

QHash<int, QByteArray> ScreenManager::roleNames() const
{
    return {
        { IdRole, "screenId" },
        { NameRole, "name" },
        { DetailsRole, "details" },
        { ResolutionRole, "resolution" },
        { PositionRole, "position" },
        { RefreshRateRole, "refreshRate" },
        { PrimaryRole, "primary" },
    };
}

QList<ScreenInfo> ScreenManager::screens() const
{
    QList<ScreenInfo> result;
    result.reserve(m_entries.size());
    for (const Entry &entry : m_entries)
        result.append(entry.info);
    return result;
}

QStringList ScreenManager::screenIds() const
{
    QStringList ids;
    for (const Entry &entry : m_entries)
        ids.append(entry.info.id);
    return ids;
}

QScreen *ScreenManager::screenById(const QString &id) const
{
    for (const Entry &entry : m_entries) {
        if (entry.info.id == id)
            return entry.screen;
    }
    return nullptr;
}

ScreenInfo ScreenManager::infoById(const QString &id) const
{
    for (const Entry &entry : m_entries) {
        if (entry.info.id == id)
            return entry.info;
    }
    return {};
}

QString ScreenManager::idAt(int row) const
{
    return (row >= 0 && row < m_entries.size()) ? m_entries.at(row).info.id : QString();
}

QString ScreenManager::nameOf(const QString &id) const
{
    return infoById(id).name;
}

QString ScreenManager::primaryId() const
{
    for (const Entry &entry : m_entries) {
        if (entry.info.primary)
            return entry.info.id;
    }
    return m_entries.isEmpty() ? QString() : m_entries.constFirst().info.id;
}

int ScreenManager::indexOf(QScreen *screen) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).screen == screen)
            return i;
    }
    return -1;
}

QString ScreenManager::makeUniqueId(QScreen *screen) const
{
    // Le nom, le constructeur, le modèle et le numéro de série survivent à un
    // débranchement. Deux écrans identiques sans numéro de série reçoivent un
    // suffixe d'ordre : leur identité n'est alors stable que si l'ordre de
    // connexion l'est (limite documentée).
    const QString base = QStringList { screen->name(), screen->manufacturer(), screen->model(),
                                       screen->serialNumber() }
                             .join(QLatin1Char('|'));
    QString candidate = base;
    int suffix = 2;
    while (screenById(candidate))
        candidate = QStringLiteral("%1#%2").arg(base).arg(suffix++);
    return candidate;
}

ScreenInfo ScreenManager::describe(QScreen *screen, const QString &id) const
{
    ScreenInfo info;
    info.id = id;
    info.name = screen->name();
    info.manufacturer = screen->manufacturer();
    info.model = screen->model();
    info.serialNumber = screen->serialNumber();
    info.geometry = screen->geometry();
    info.devicePixelRatio = screen->devicePixelRatio();
    info.pixelSize = (QSizeF(screen->size()) * screen->devicePixelRatio()).toSize();
    info.refreshRate = screen->refreshRate();
    info.primary = (screen == qGuiApp->primaryScreen());
    return info;
}

void ScreenManager::onScreenAdded(QScreen *screen)
{
    if (!screen || indexOf(screen) >= 0)
        return;

    const QString id = makeUniqueId(screen);
    const ScreenInfo info = describe(screen, id);

    beginInsertRows({}, int(m_entries.size()), int(m_entries.size()));
    m_entries.append({ screen, info });
    endInsertRows();

    connect(screen, &QScreen::geometryChanged, this, [this, screen] { refreshEntry(screen); });
    connect(screen, &QScreen::refreshRateChanged, this, [this, screen] { refreshEntry(screen); });
    connect(screen, &QScreen::physicalDotsPerInchChanged, this, [this, screen] { refreshEntry(screen); });

    logInfo(kCategory, tr("Écran détecté : %1 — %2, position %3%4")
                           .arg(info.name, info.resolutionText(), info.positionText(),
                                info.primary ? tr(" (principal)") : QString()));
    emit countChanged();
    emit screenConnected(info);
}

void ScreenManager::onScreenRemoved(QScreen *screen)
{
    const int row = indexOf(screen);
    if (row < 0)
        return;

    const ScreenInfo info = m_entries.at(row).info;
    if (screen)
        screen->disconnect(this);

    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();

    logWarning(kCategory, tr("Écran déconnecté : %1 — %2").arg(info.name, info.resolutionText()));
    emit countChanged();
    emit screenDisconnected(info);
}

void ScreenManager::onPrimaryChanged()
{
    for (int i = 0; i < m_entries.size(); ++i) {
        Entry &entry = m_entries[i];
        const bool primary = (entry.screen == qGuiApp->primaryScreen());
        if (entry.info.primary != primary) {
            entry.info.primary = primary;
            emit dataChanged(index(i), index(i), { PrimaryRole });
        }
    }
}

void ScreenManager::refreshEntry(QScreen *screen)
{
    const int row = indexOf(screen);
    if (row < 0)
        return;

    Entry &entry = m_entries[row];
    const QRect previousGeometry = entry.info.geometry;
    entry.info = describe(screen, entry.info.id);
    emit dataChanged(index(row), index(row));

    if (entry.info.geometry != previousGeometry)
        emit screenGeometryChanged(entry.info.id);
}

} // namespace lyne
