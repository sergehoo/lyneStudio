#include "core/MainThreadWatchdog.h"

#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace lyne {

namespace {

double percentile(const QList<double> &sorted, double share)
{
    if (sorted.isEmpty())
        return 0;
    const qsizetype rank = std::clamp<qsizetype>(qsizetype(std::ceil(share * sorted.size())) - 1, 0, sorted.size() - 1);
    return sorted.at(rank);
}

double round2(double value)
{
    return std::round(value * 100.0) / 100.0;
}

} // namespace

QJsonObject MainThreadWatchdog::Stats::toJson() const
{
    return { { QStringLiteral("samples"), samples }, { QStringLiteral("p50Ms"), round2(p50Ms) },
             { QStringLiteral("p99Ms"), round2(p99Ms) }, { QStringLiteral("maxMs"), round2(maxMs) },
             { QStringLiteral("over50"), over50 }, { QStringLiteral("over100"), over100 } };
}

MainThreadWatchdog::MainThreadWatchdog(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
}

MainThreadWatchdog::~MainThreadWatchdog()
{
    stop();
}

void MainThreadWatchdog::start(int periodMs)
{
    stop();
    {
        QMutexLocker lock(&m_mutex);
        m_latencies.clear();
    }
    m_running = true;
    const int period = std::max(1, periodMs);
    m_poster = std::thread([this, period] {
        while (m_running.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(period));
            const qint64 posted = m_clock.nsecsElapsed();
            // Le message est traité par la boucle du fil principal, comme un clic ; il est abandonné si l'objet n'existe plus.
            QMetaObject::invokeMethod(this, [this, posted] { record(posted); }, Qt::QueuedConnection);
        }
    });
}

void MainThreadWatchdog::stop()
{
    m_running = false;
    if (m_poster.joinable())
        m_poster.join();
}

void MainThreadWatchdog::record(qint64 postedNs)
{
    if (!m_running.load())
        return;   // posté juste avant l'arrêt : la mesure est close
    const double latency = double(m_clock.nsecsElapsed() - postedNs) / 1e6;
    QMutexLocker lock(&m_mutex);
    m_latencies.append(latency);
}

MainThreadWatchdog::Stats MainThreadWatchdog::stats() const
{
    QList<double> latencies;
    {
        QMutexLocker lock(&m_mutex);
        latencies = m_latencies;
    }
    return compute(latencies);
}

MainThreadWatchdog::Stats MainThreadWatchdog::compute(QList<double> latenciesMs)
{
    Stats stats;
    stats.samples = int(latenciesMs.size());
    if (latenciesMs.isEmpty())
        return stats;
    std::sort(latenciesMs.begin(), latenciesMs.end());
    stats.p50Ms = percentile(latenciesMs, 0.50);
    stats.p99Ms = percentile(latenciesMs, 0.99);
    stats.maxMs = latenciesMs.constLast();
    for (double latency : std::as_const(latenciesMs)) {
        if (latency > 50.0)
            ++stats.over50;
        if (latency > 100.0)
            ++stats.over100;
    }
    return stats;
}

} // namespace lyne
