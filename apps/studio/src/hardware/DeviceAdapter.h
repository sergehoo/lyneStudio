#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

namespace lyne {

// Niveau de confiance affiché pour une intégration. Rien n'est « validé »
// sur la seule foi d'un nom de protocole.
enum class Certification {
    Unknown,             // pas encore sondé
    Validated,           // modèle et version testés sur matériel réel
    ProtocolCompatible,  // protocole reconnu, validation partielle
    Unsupported,         // non pris en charge (motif + solution de repli)
    SimulatedOnly,       // essayé uniquement contre un simulateur : non certifié
};

enum class DeviceCategory {
    AudioConsole,
    Camera,
    VideoSwitcher,
    CaptureCard,
    LedProcessor,
    Encoder,
};

// Base commune des adaptateurs matériels et logiciels. Chaque adaptateur
// publie son état, les capacités réellement constatées sur l'appareil
// connecté et de quoi établir un diagnostic. Une commande qui n'apparaît pas
// dans capabilities() ne doit pas être proposée à l'opérateur.
class DeviceAdapter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString adapterId READ adapterId CONSTANT)
    Q_PROPERTY(QString displayName READ displayName NOTIFY infoChanged)
    Q_PROPERTY(QString protocol READ protocol CONSTANT)
    Q_PROPERTY(QString connection READ connectionName NOTIFY connectionChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectionChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY connectionChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY connectionChanged)
    Q_PROPERTY(QStringList capabilities READ capabilities NOTIFY capabilitiesChanged)
    Q_PROPERTY(QString certification READ certificationLabel NOTIFY infoChanged)
    Q_PROPERTY(int latencyMs READ latencyMs NOTIFY infoChanged)

public:
    enum class Connection { Disconnected, Connecting, Connected, Failed };

    DeviceAdapter(QString adapterId, DeviceCategory category, QString protocol, QObject *parent = nullptr);

    QString adapterId() const { return m_adapterId; }
    DeviceCategory category() const { return m_category; }
    QString protocol() const { return m_protocol; }
    virtual QString displayName() const = 0;

    Connection connection() const { return m_connection; }
    QString connectionName() const;
    bool isConnected() const { return m_connection == Connection::Connected; }
    bool isBusy() const { return m_connection == Connection::Connecting; }
    QString lastError() const { return m_lastError; }
    QStringList capabilities() const { return m_capabilities; }
    Q_INVOKABLE bool hasCapability(const QString &capability) const { return m_capabilities.contains(capability); }
    Certification certification() const { return m_certification; }
    QString certificationLabel() const;
    int latencyMs() const { return m_latencyMs; }

    Q_INVOKABLE virtual void connectDevice() = 0;
    Q_INVOKABLE virtual void disconnectDevice() = 0;
    virtual QJsonObject diagnostics() const;

    static QString certificationLabel(Certification certification);

signals:
    void infoChanged();
    void connectionChanged();
    void capabilitiesChanged();

protected:
    void setConnection(Connection connection, const QString &error = {});
    void setCapabilities(const QStringList &capabilities);
    void addCapability(const QString &capability);
    void setCertification(Certification certification);
    void setLatencyMs(int latencyMs);

private:
    QString m_adapterId;
    DeviceCategory m_category;
    QString m_protocol;
    Connection m_connection = Connection::Disconnected;
    QString m_lastError;
    QStringList m_capabilities;
    Certification m_certification = Certification::Unknown;
    int m_latencyMs = -1;
};

} // namespace lyne
