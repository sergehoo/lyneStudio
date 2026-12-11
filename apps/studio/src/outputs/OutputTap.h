#pragma once

#include <QImage>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>

class QQuickWindow;

namespace lyne {

// Prise d'image d'une sortie : l'image que la fenêtre de sortie vient réellement
// de rendre (son tampon d'affichage), relue après chaque image, sans en ajouter
// une et sans faire attendre le fil de rendu. La relecture est asynchrone ; la
// conversion et la réduction se font sur un fil à part. Le cadre de la régie
// montre ainsi ce que la sortie affiche, pas un second rendu calculé à côté.
//
// Coût maîtrisé : au plus une relecture tous les `intervalMs` (selon la taille
// de la sortie), une seule en cours à la fois, et rien du tout tant qu'aucun
// cadre ne regarde cette sortie.
class OutputTap : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool watching READ isWatching NOTIFY watchingChanged)
    Q_PROPERTY(int frameSerial READ frameSerial NOTIFY frameChanged)
    Q_PROPERTY(QSize sourceSize READ sourceSize NOTIFY frameChanged)
    Q_PROPERTY(qint64 frameTime READ frameTime NOTIFY frameChanged)
    Q_PROPERTY(qreal renderRate READ renderRate NOTIFY rateChanged)
    Q_PROPERTY(qreal captureRate READ captureRate NOTIFY rateChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit OutputTap(QObject *parent = nullptr);
    ~OutputTap() override;

    // Fenêtre de sortie à relire (nullptr : plus de fenêtre). À appeler AVANT de masquer la fenêtre.
    void attach(QQuickWindow *window);
    // Un cadre regarde (ou ne regarde plus) cette sortie : la prise d'image ne tourne que s'il y en a un.
    void addViewer();
    void removeViewer();
    // Pour mesurer le coût de la prise d'image : la suspendre sans toucher aux cadres.
    void setSuspended(bool suspended);

    bool isWatching() const { return m_enabled.load(); }
    int frameSerial() const { return m_serial; }
    QSize sourceSize() const { return m_sourceSize; }
    qint64 frameTime() const { return m_frameTime; }
    qreal renderRate() const { return m_renderRate; }
    qreal captureRate() const { return m_captureRate; }
    QString error() const { return m_error; }
    QImage frame() const { return m_frame; }

    // --- Règles pures (essais unitaires) ---------------------------------------------------------------
    // Une image vient d'être rendue à `now` : faut-il la relire ?
    static bool shouldCapture(qint64 now, qint64 lastCapture, bool pending, int intervalMs);
    // Des images ont été rendues sans être relues, puis plus rien : redemander une image pour que le
    // cadre montre bien la dernière.
    static bool shouldRefresh(qint64 now, qint64 lastFrame, bool missed, bool pending, int intervalMs);
    // Une relecture attend une trame suivante pour se terminer, mais la sortie n'en rend plus (image fixe) :
    // la terminer sur le fil de rendu, entre deux trames, sans en rendre une de plus. Vaut aussi quand une
    // trame a suivi la relecture : si le processeur graphique n'avait pas fini à son début, elle ne l'a pas
    // terminée, et la suivante ne viendra peut-être jamais.
    static bool shouldFlush(qint64 now, qint64 captureAt, qint64 lastFrame, bool pending, bool flushing);
    // Intervalle entre deux relectures selon la taille de la sortie (en pixels).
    static int intervalFor(const QSize &pixels);
    // Pixels relus (format de texture du rendu) → image réduite à `targetWidth`. `format` : 0 RGBA8,
    // 1 BGRA8 (voir QRhiTexture::Format) ; `yUp` : rendu OpenGL, à retourner. Image nulle si illisible.
    enum class PixelLayout { Rgba8, Bgra8, Unsupported };
    static QImage toImage(const QByteArray &data, const QSize &size, PixelLayout layout, bool yUp, int targetWidth);

signals:
    void watchingChanged();
    void frameChanged();
    void rateChanged();
    void errorChanged();

private:
    void updateEnabled();
    void onAfterRendering(QQuickWindow *window);   // fil de rendu
    void deliver(const QImage &image, const QSize &source, quint64 generation);
    void tick();
    void setError(const QString &error);

    QPointer<QQuickWindow> m_window;
    QMetaObject::Connection m_renderConnection;
    int m_viewers = 0;
    bool m_suspended = false;

    // Partagé avec le fil de rendu et le fil de conversion.
    std::atomic<bool> m_enabled { false };
    std::atomic<bool> m_pending { false };
    std::atomic<bool> m_missed { false };
    std::atomic<qint64> m_lastCaptureAt { 0 };
    std::shared_ptr<std::atomic<bool>> m_flushing = std::make_shared<std::atomic<bool>>(false);
    std::atomic<qint64> m_lastFrameAt { 0 };
    std::atomic<int> m_framesRendered { 0 };
    std::atomic<int> m_framesCaptured { 0 };
    std::atomic<int> m_intervalMs { 80 };
    std::atomic<quint64> m_generation { 0 };

    QThreadPool m_pool;
    QTimer m_pacer;
    QTimer m_rateClock;
    qint64 m_rateSince = 0;

    QImage m_frame;
    QSize m_sourceSize;
    qint64 m_frameTime = 0;
    int m_serial = 0;
    qreal m_renderRate = 0;
    qreal m_captureRate = 0;
    QString m_error;
};

} // namespace lyne
