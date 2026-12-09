#pragma once

#include <QAbstractListModel>
#include <QJsonArray>
#include <QString>
#include <QTimer>

namespace lyne {

// Liste des ports série vus par le système (USB-série, RS-232/422, ports
// Bluetooth…). Un port listé n'est pas un appareil reconnu : il faudra un
// adaptateur (VISCA, par exemple) pour dire ce qui répond au bout du câble.
class SerialPortScanner : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool autoRefresh READ autoRefresh WRITE setAutoRefresh NOTIFY autoRefreshChanged)

public:
    enum Roles {
        PortNameRole = Qt::UserRole + 1,
        LocationRole,
        DescriptionRole,
        ManufacturerRole,
        SerialNumberRole,
        UsbIdRole,
    };

    struct Port {
        QString portName;
        QString location;
        QString description;
        QString manufacturer;
        QString serialNumber;
        QString usbId;  // "VID:PID" en hexadécimal, vide si le port n'est pas USB

        bool operator==(const Port &other) const = default;
    };

    explicit SerialPortScanner(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_ports.size()); }
    bool autoRefresh() const { return m_timer.isActive(); }
    void setAutoRefresh(bool enabled);
    const QList<Port> &ports() const { return m_ports; }
    QJsonArray toJson() const;

    Q_INVOKABLE void refresh();

    // Ouvre puis referme le port pour vérifier qu'il est accessible. Renvoie
    // un compte rendu lisible. N'envoie aucune donnée à l'appareil.
    Q_INVOKABLE QString testOpen(int row);

signals:
    void countChanged();
    void autoRefreshChanged();

private:
    QList<Port> m_ports;
    QTimer m_timer;
    bool m_firstScan = true;
};

} // namespace lyne
