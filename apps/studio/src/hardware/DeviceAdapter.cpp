#include "hardware/DeviceAdapter.h"

#include <QJsonArray>

namespace lyne {

DeviceAdapter::DeviceAdapter(QString adapterId, DeviceCategory category, QString protocol, QObject *parent)
    : QObject(parent)
    , m_adapterId(std::move(adapterId))
    , m_category(category)
    , m_protocol(std::move(protocol))
{
}

QString DeviceAdapter::connectionName() const
{
    switch (m_connection) {
    case Connection::Disconnected:
        return QStringLiteral("disconnected");
    case Connection::Connecting:
        return QStringLiteral("connecting");
    case Connection::Connected:
        return QStringLiteral("connected");
    case Connection::Failed:
        return QStringLiteral("failed");
    }
    return QStringLiteral("disconnected");
}

QString DeviceAdapter::certificationLabel(Certification certification)
{
    switch (certification) {
    case Certification::Unknown:
        return tr("Non sondé");
    case Certification::Validated:
        return tr("Validé");
    case Certification::ProtocolCompatible:
        return tr("Compatible protocole (non validé)");
    case Certification::Unsupported:
        return tr("Non pris en charge");
    case Certification::SimulatedOnly:
        return tr("Simulateur — non certifié");
    }
    return {};
}

QString DeviceAdapter::certificationLabel() const
{
    return certificationLabel(m_certification);
}

QJsonObject DeviceAdapter::diagnostics() const
{
    return {
        { QStringLiteral("adapterId"), m_adapterId },
        { QStringLiteral("displayName"), displayName() },
        { QStringLiteral("protocol"), m_protocol },
        { QStringLiteral("connection"), connectionName() },
        { QStringLiteral("lastError"), m_lastError },
        { QStringLiteral("capabilities"), QJsonArray::fromStringList(m_capabilities) },
        { QStringLiteral("certification"), certificationLabel() },
        { QStringLiteral("latencyMs"), m_latencyMs },
    };
}

void DeviceAdapter::setConnection(Connection connection, const QString &error)
{
    if (m_connection == connection && m_lastError == error)
        return;
    m_connection = connection;
    m_lastError = error;
    emit connectionChanged();
}

void DeviceAdapter::setCapabilities(const QStringList &capabilities)
{
    if (m_capabilities == capabilities)
        return;
    m_capabilities = capabilities;
    emit capabilitiesChanged();
}

void DeviceAdapter::addCapability(const QString &capability)
{
    if (m_capabilities.contains(capability))
        return;
    m_capabilities.append(capability);
    emit capabilitiesChanged();
}

void DeviceAdapter::setCertification(Certification certification)
{
    if (m_certification == certification)
        return;
    m_certification = certification;
    emit infoChanged();
}

void DeviceAdapter::setLatencyMs(int latencyMs)
{
    if (m_latencyMs == latencyMs)
        return;
    m_latencyMs = latencyMs;
    emit infoChanged();
}

} // namespace lyne
