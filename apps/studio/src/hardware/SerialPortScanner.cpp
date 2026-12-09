#include "hardware/SerialPortScanner.h"

#include "core/Journal.h"

#include <QJsonObject>
#include <QSerialPort>
#include <QSerialPortInfo>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("ports série");
}

SerialPortScanner::SerialPortScanner(QObject *parent)
    : QAbstractListModel(parent)
{
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &SerialPortScanner::refresh);
}

int SerialPortScanner::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_ports.size());
}

QVariant SerialPortScanner::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_ports.size())
        return {};

    const Port &port = m_ports.at(index.row());
    switch (role) {
    case PortNameRole:
    case Qt::DisplayRole:
        return port.portName;
    case LocationRole:
        return port.location;
    case DescriptionRole:
        return port.description;
    case ManufacturerRole:
        return port.manufacturer;
    case SerialNumberRole:
        return port.serialNumber;
    case UsbIdRole:
        return port.usbId;
    default:
        return {};
    }
}

QHash<int, QByteArray> SerialPortScanner::roleNames() const
{
    return {
        { PortNameRole, "portName" },
        { LocationRole, "location" },
        { DescriptionRole, "description" },
        { ManufacturerRole, "manufacturer" },
        { SerialNumberRole, "serialNumber" },
        { UsbIdRole, "usbId" },
    };
}

void SerialPortScanner::setAutoRefresh(bool enabled)
{
    if (enabled == m_timer.isActive())
        return;
    if (enabled)
        m_timer.start();
    else
        m_timer.stop();
    emit autoRefreshChanged();
}

QJsonArray SerialPortScanner::toJson() const
{
    QJsonArray array;
    for (const Port &port : m_ports) {
        array.append(QJsonObject {
            { QStringLiteral("portName"), port.portName },
            { QStringLiteral("location"), port.location },
            { QStringLiteral("description"), port.description },
            { QStringLiteral("manufacturer"), port.manufacturer },
            { QStringLiteral("serialNumber"), port.serialNumber },
            { QStringLiteral("usbId"), port.usbId },
        });
    }
    return array;
}

void SerialPortScanner::refresh()
{
    QList<Port> found;
    const auto infos = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : infos) {
        Port port;
        port.portName = info.portName();
        port.location = info.systemLocation();
        port.description = info.description();
        port.manufacturer = info.manufacturer();
        port.serialNumber = info.serialNumber();
        if (info.hasVendorIdentifier() && info.hasProductIdentifier()) {
            port.usbId = QStringLiteral("%1:%2")
                             .arg(info.vendorIdentifier(), 4, 16, QLatin1Char('0'))
                             .arg(info.productIdentifier(), 4, 16, QLatin1Char('0'));
        }
        found.append(port);
    }

    if (found == m_ports && !m_firstScan)
        return;

    // Journalise les arrivées et les départs après le premier relevé.
    if (!m_firstScan) {
        for (const Port &port : found) {
            if (!m_ports.contains(port))
                logInfo(kCategory, tr("Port série apparu : %1 (%2)").arg(port.portName, port.location));
        }
        for (const Port &port : std::as_const(m_ports)) {
            if (!found.contains(port))
                logWarning(kCategory, tr("Port série disparu : %1 (%2)").arg(port.portName, port.location));
        }
    } else {
        logInfo(kCategory, tr("%n port(s) série détecté(s).", nullptr, int(found.size())));
    }

    beginResetModel();
    m_ports = found;
    endResetModel();
    m_firstScan = false;
    emit countChanged();
}

QString SerialPortScanner::testOpen(int row)
{
    if (row < 0 || row >= m_ports.size())
        return tr("Aucun port sélectionné.");

    const Port &port = m_ports.at(row);
    QSerialPort serial;
    serial.setPortName(port.location.isEmpty() ? port.portName : port.location);
    serial.setBaudRate(QSerialPort::Baud9600);

    if (!serial.open(QIODevice::ReadWrite)) {
        const QString message = tr("Ouverture de %1 impossible : %2").arg(port.portName, serial.errorString());
        logWarning(kCategory, message);
        return message;
    }

    serial.close();
    const QString message = tr("Port %1 ouvert puis refermé sans erreur (9600 bauds, aucune donnée envoyée).").arg(port.portName);
    logInfo(kCategory, message);
    return message;
}

} // namespace lyne
