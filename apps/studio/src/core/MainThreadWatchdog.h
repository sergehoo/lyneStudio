#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QList>
#include <QMutex>
#include <QObject>

#include <atomic>
#include <thread>

namespace lyne {

// Le retard du fil principal (celui de l'interface et des commandes) : un fil à part y poste un message toutes les
// `periodMs` et note le temps mis à le traiter. Une lecture de fichier, un calcul ou une attente sur ce fil se voient
// comme un retard ; au-delà de 50 ms, un clic ou un raccourci du direct répond en retard.
class MainThreadWatchdog : public QObject
{
    Q_OBJECT
public:
    struct Stats {
        int samples = 0;
        double p50Ms = 0;
        double p99Ms = 0;
        double maxMs = 0;
        int over50 = 0;
        int over100 = 0;
        QJsonObject toJson() const;
    };

    explicit MainThreadWatchdog(QObject *parent = nullptr);   // à créer sur le fil principal
    ~MainThreadWatchdog() override;

    void start(int periodMs = 10);
    void stop();
    bool isRunning() const { return m_running.load(); }
    Stats stats() const;

    static Stats compute(QList<double> latenciesMs);

private:
    void record(qint64 postedNs);

    QElapsedTimer m_clock;
    std::thread m_poster;
    std::atomic<bool> m_running { false };
    mutable QMutex m_mutex;
    QList<double> m_latencies;
};

} // namespace lyne
