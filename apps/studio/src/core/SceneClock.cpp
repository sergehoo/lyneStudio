#include "core/SceneClock.h"

#include <QElapsedTimer>

namespace lyne {

qint64 SceneClock::nowMs()
{
    static QElapsedTimer clock = [] {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return clock.elapsed();
}

} // namespace lyne
