#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>

namespace lyne {

// Ce que le backend multimédia de CETTE machine déclare savoir décoder.
// Une déclaration du backend n'est pas une validation : seul un test de
// décodage (MediaProbe) confirme qu'un fichier donné est lisible.
class MediaCapabilities : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList containers READ containers CONSTANT)
    Q_PROPERTY(QStringList videoCodecs READ videoCodecs CONSTANT)
    Q_PROPERTY(QStringList audioCodecs READ audioCodecs CONSTANT)
    Q_PROPERTY(QStringList backendPlugins READ backendPlugins CONSTANT)
    Q_PROPERTY(QString forcedBackend READ forcedBackend CONSTANT)

public:
    explicit MediaCapabilities(QObject *parent = nullptr);

    QStringList containers() const { return m_containers; }
    QStringList videoCodecs() const { return m_videoCodecs; }
    QStringList audioCodecs() const { return m_audioCodecs; }
    QStringList backendPlugins() const { return m_backendPlugins; }
    QString forcedBackend() const { return m_forcedBackend; }

    QJsonObject toJson() const;

private:
    QStringList m_containers;
    QStringList m_videoCodecs;
    QStringList m_audioCodecs;
    QStringList m_backendPlugins;
    QString m_forcedBackend;
};

} // namespace lyne
