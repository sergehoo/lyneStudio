#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

namespace lyne {

// Indicateurs compacts pour l'opérateur : espace disque de la bibliothèque,
// charge processeur et mémoire de Lyne Studio. Ils informent ; l'application
// ne modifie jamais d'elle-même la gestion des ressources du système.
// Une mesure indisponible sur la plateforme vaut -1 et n'est pas affichée.
class SystemMonitor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int cpuPercent READ cpuPercent NOTIFY updated)
    Q_PROPERTY(int memoryMegabytes READ memoryMegabytes NOTIFY updated)
    Q_PROPERTY(qint64 storageFreeBytes READ storageFreeBytes NOTIFY updated)
    Q_PROPERTY(QString storageFreeText READ storageFreeText NOTIFY updated)
    Q_PROPERTY(bool storageLow READ isStorageLow NOTIFY updated)

public:
    // En dessous de ce seuil, l'espace libre est signalé à l'opérateur.
    static constexpr qint64 kLowStorageBytes = 2LL * 1024 * 1024 * 1024;

    explicit SystemMonitor(const QString &watchedPath, QObject *parent = nullptr);

    int cpuPercent() const { return m_cpuPercent; }
    int memoryMegabytes() const { return m_memoryMegabytes; }
    qint64 storageFreeBytes() const { return m_storageFree; }
    QString storageFreeText() const;
    bool isStorageLow() const { return m_storageFree >= 0 && m_storageFree < kLowStorageBytes; }

    void refresh();

signals:
    void updated();

private:
    QString m_path;
    QTimer m_timer;
    qint64 m_storageFree = -1;
    qint64 m_lastCpuMicros = -1;
    qint64 m_lastWallMs = 0;
    int m_cpuPercent = -1;
    int m_memoryMegabytes = -1;
    bool m_lowStorageReported = false;
};

} // namespace lyne
