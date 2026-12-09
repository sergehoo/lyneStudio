#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QSize>
#include <QString>

namespace lyne {

// Description d'un écran tel que le système d'exploitation le présente.
struct ScreenInfo {
    QString id;            // clé stable entre déconnexion et reconnexion
    QString name;
    QString manufacturer;
    QString model;
    QString serialNumber;
    QRect geometry;        // points logiques dans le bureau virtuel
    QSize pixelSize;       // pixels physiques
    qreal devicePixelRatio = 1.0;
    qreal refreshRate = 0.0;
    bool primary = false;

    QString resolutionText() const;
    QString positionText() const;
};

// Liste observable des écrans détectés. L'ordre suit QGuiApplication::screens().
class ScreenManager : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        DetailsRole,
        ResolutionRole,
        PositionRole,
        RefreshRateRole,
        PrimaryRole,
    };

    explicit ScreenManager(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_entries.size()); }
    QList<ScreenInfo> screens() const;
    QStringList screenIds() const;
    QScreen *screenById(const QString &id) const;
    ScreenInfo infoById(const QString &id) const;

    Q_INVOKABLE QString idAt(int row) const;
    Q_INVOKABLE QString nameOf(const QString &id) const;
    Q_INVOKABLE QString primaryId() const;

signals:
    void countChanged();
    void screenConnected(const lyne::ScreenInfo &info);
    void screenDisconnected(const lyne::ScreenInfo &info);
    void screenGeometryChanged(const QString &id);

private:
    struct Entry {
        QPointer<QScreen> screen;
        ScreenInfo info;
    };

    void onScreenAdded(QScreen *screen);
    void onScreenRemoved(QScreen *screen);
    void onPrimaryChanged();
    void refreshEntry(QScreen *screen);
    ScreenInfo describe(QScreen *screen, const QString &id) const;
    QString makeUniqueId(QScreen *screen) const;
    int indexOf(QScreen *screen) const;

    QList<Entry> m_entries;
};

} // namespace lyne

Q_DECLARE_METATYPE(lyne::ScreenInfo)
