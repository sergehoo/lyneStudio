#include "outputs/FrameClock.h"

#include <QQuickWindow>
#include <QScreen>

#include <algorithm>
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

QJsonObject FrameClock::Stats::toJson() const
{
    return { { QStringLiteral("frames"), frames }, { QStringLiteral("refreshMs"), round2(refreshMs) },
             { QStringLiteral("fps"), round2(fps) }, { QStringLiteral("meanMs"), round2(meanMs) },
             { QStringLiteral("p50Ms"), round2(p50Ms) }, { QStringLiteral("p99Ms"), round2(p99Ms) },
             { QStringLiteral("maxMs"), round2(maxMs) }, { QStringLiteral("late"), late },
             { QStringLiteral("over50"), over50 }, { QStringLiteral("lateShare"), round2(lateShare * 100) / 100 } };
}

FrameClock::FrameClock(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
}

FrameClock::~FrameClock()
{
    stop();
    disconnect(m_connection);
}

void FrameClock::attach(QQuickWindow *window)
{
    disconnect(m_connection);
    m_window = window;
    if (window) {
        // Période visée : celle de l'écran, plafonnée à 60 images/s (un écran à 120 Hz n'est pas tenu à 120).
        if (window->screen() && window->screen()->refreshRate() > 1)
            m_refreshMs = std::max(1000.0 / window->screen()->refreshRate(), 1000.0 / 60.0);
        // Fil de rendu : seulement noter l'instant, sous verrou, sans rien d'autre.
        m_connection = connect(window, &QQuickWindow::frameSwapped, this, [this] { onFrameSwapped(); }, Qt::DirectConnection);
    }
}

void FrameClock::start(bool continuous)
{
    {
        QMutexLocker lock(&m_mutex);
        m_stamps.clear();
        m_stamps.reserve(4096);
    }
    m_continuous = continuous;
    m_running = true;
    if (m_window)
        m_window->update();
}

void FrameClock::stop()
{
    m_running = false;
    m_continuous = false;
}

void FrameClock::onFrameSwapped()
{
    if (!m_running.load())
        return;
    {
        QMutexLocker lock(&m_mutex);
        m_stamps.append(m_clock.nsecsElapsed());
    }
    if (m_continuous.load() && m_window) {
        QPointer<QQuickWindow> window = m_window;
        QMetaObject::invokeMethod(window, [window] { if (window) window->update(); }, Qt::QueuedConnection);
    }
}

FrameClock::Stats FrameClock::stats() const
{
    QList<qint64> stamps;
    {
        QMutexLocker lock(&m_mutex);
        stamps = m_stamps;
    }
    return compute(stamps, m_refreshMs);
}

FrameClock::Stats FrameClock::compute(const QList<qint64> &stampsNs, double refreshMs)
{
    Stats stats;
    stats.frames = int(stampsNs.size());
    stats.refreshMs = refreshMs;
    if (stampsNs.size() < 2)
        return stats;
    QList<double> intervals;
    intervals.reserve(stampsNs.size() - 1);
    double sum = 0;
    for (qsizetype i = 1; i < stampsNs.size(); ++i) {
        const double ms = double(stampsNs.at(i) - stampsNs.at(i - 1)) / 1e6;
        intervals.append(ms);
        sum += ms;
        if (ms > refreshMs * 1.5)
            ++stats.late;
        if (ms > 50.0)
            ++stats.over50;
    }
    stats.meanMs = sum / intervals.size();
    stats.fps = stats.meanMs > 0 ? 1000.0 / stats.meanMs : 0;
    stats.lateShare = double(stats.late) / intervals.size();
    std::sort(intervals.begin(), intervals.end());
    stats.p50Ms = percentile(intervals, 0.50);
    stats.p99Ms = percentile(intervals, 0.99);
    stats.maxMs = intervals.constLast();
    return stats;
}

} // namespace lyne
