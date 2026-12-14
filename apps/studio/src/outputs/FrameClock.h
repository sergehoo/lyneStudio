#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QList>
#include <QMetaObject>
#include <QMutex>
#include <QObject>
#include <QPointer>

#include <atomic>

class QQuickWindow;

namespace lyne {

// La cadence réelle d'une fenêtre de sortie : l'instant où chaque image est présentée (signal frameSwapped, émis
// par le fil de rendu). Une image en retard est un intervalle de plus d'une période et demie de l'écran ; au-delà
// de 50 ms, l'œil voit un à-coup. En mode « continu », chaque image en redemande une autre : on mesure ce que la
// sortie peut tenir, même quand rien ne bouge (sinon Qt ne redessine pas et il n'y a rien à mesurer).
class FrameClock : public QObject
{
    Q_OBJECT
public:
    struct Stats {
        int frames = 0;
        double refreshMs = 0;   // période de l'écran
        double fps = 0;
        double meanMs = 0;
        double p50Ms = 0;
        double p99Ms = 0;
        double maxMs = 0;
        int late = 0;           // intervalles > 1,5 période
        int over50 = 0;         // intervalles > 50 ms
        double lateShare = 0;   // late / intervalles
        QJsonObject toJson() const;
    };

    explicit FrameClock(QObject *parent = nullptr);
    ~FrameClock() override;

    void attach(QQuickWindow *window);   // nullptr : détache
    void start(bool continuous);
    void stop();
    bool isRunning() const { return m_running.load(); }
    Stats stats() const;

    // Calcul pur sur des instants en nanosecondes (essais).
    static Stats compute(const QList<qint64> &stampsNs, double refreshMs);

private:
    void onFrameSwapped();

    QPointer<QQuickWindow> m_window;
    QMetaObject::Connection m_connection;
    mutable QMutex m_mutex;
    QList<qint64> m_stamps;
    QElapsedTimer m_clock;
    std::atomic<bool> m_running { false };
    std::atomic<bool> m_continuous { false };
    double m_refreshMs = 1000.0 / 60.0;
};

} // namespace lyne
