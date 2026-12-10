#include "core/SystemMonitor.h"

#include "core/Journal.h"

#include <QDateTime>
#include <QStorageInfo>

#if defined(Q_OS_UNIX)
#include <sys/resource.h>
#endif
#if defined(Q_OS_MACOS)
#include <mach/mach.h>
#endif

namespace lyne {

namespace {

// Temps processeur consommé par ce processus, en microsecondes ; -1 si inconnu.
qint64 processCpuMicros()
{
#if defined(Q_OS_UNIX)
    rusage usage {};
    if (getrusage(RUSAGE_SELF, &usage) != 0)
        return -1;
    return qint64(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000000
        + usage.ru_utime.tv_usec + usage.ru_stime.tv_usec;
#else
    return -1;
#endif
}

// Mémoire résidente de ce processus, en mégaoctets ; -1 si inconnue.
int processMemoryMegabytes()
{
#if defined(Q_OS_MACOS)
    mach_task_basic_info info {};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS)
        return -1;
    return int(info.resident_size / (1024 * 1024));
#else
    return -1;
#endif
}

} // namespace

SystemMonitor::SystemMonitor(const QString &watchedPath, QObject *parent)
    : QObject(parent)
    , m_path(watchedPath)
{
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &SystemMonitor::refresh);
    m_timer.start();
    refresh();
}

QString SystemMonitor::storageFreeText() const
{
    if (m_storageFree < 0)
        return {};
    const double gigabytes = m_storageFree / (1024.0 * 1024.0 * 1024.0);
    return gigabytes >= 10.0 ? tr("%1 Go libres").arg(qRound(gigabytes)) : tr("%1 Go libres").arg(gigabytes, 0, 'f', 1);
}

void SystemMonitor::refresh()
{
    const QStorageInfo storage(m_path);
    m_storageFree = storage.isValid() ? storage.bytesAvailable() : -1;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 cpu = processCpuMicros();
    if (cpu >= 0 && m_lastCpuMicros >= 0 && now > m_lastWallMs)
        m_cpuPercent = int(qBound(qint64(0), (cpu - m_lastCpuMicros) / (10 * (now - m_lastWallMs)), qint64(999)));
    m_lastCpuMicros = cpu;
    m_lastWallMs = now;
    m_memoryMegabytes = processMemoryMegabytes();

    // L'alerte d'espace disque n'est journalisée qu'au franchissement du seuil.
    if (isStorageLow() && !m_lowStorageReported) {
        m_lowStorageReported = true;
        logWarning(QStringLiteral("système"), tr("Espace disque faible sur le volume de la bibliothèque : %1.").arg(storageFreeText()));
    } else if (!isStorageLow()) {
        m_lowStorageReported = false;
    }

    emit updated();
}

} // namespace lyne
