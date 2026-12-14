#include "outputs/OutputTap.h"

#include "core/Journal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QRunnable>
#include <QQuickWindow>
#include <rhi/qrhi.h>

#include <algorithm>
#include <chrono>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("sortie");
constexpr int kTargetWidth = 960;      // largeur de l'image gardée pour le cadre (pixels)
constexpr int kFlushAfterMs = 40;      // sans nouvelle trame passé ce délai, la relecture est terminée à part

// Termine les relectures en attente, sur le fil de rendu et hors de toute trame : attend que le processeur
// graphique ait fini la dernière trame envoyée (déjà à l'écran), puis livre les pixels relus.
class FlushJob : public QRunnable
{
public:
    FlushJob(QQuickWindow *window, std::shared_ptr<std::atomic<bool>> flushing)
        : m_window(window), m_flushing(std::move(flushing)) {}
    ~FlushJob() override { *m_flushing = false; }
    void run() override
    {
        if (QRhi *rhi = m_window->rhi(); rhi && !rhi->isRecordingFrame())
            rhi->finish();
    }

private:
    QQuickWindow *m_window;   // la fenêtre possède ce travail : elle vit au moins aussi longtemps
    std::shared_ptr<std::atomic<bool>> m_flushing;
};

qint64 steadyMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

OutputTap::OutputTap(QObject *parent)
    : QObject(parent)
{
    // Un seul fil de conversion : les images arrivent dans l'ordre et ne s'empilent pas.
    m_pool.setMaxThreadCount(1);
    m_pool.setObjectName(QStringLiteral("lyne-output-tap"));
    m_pacer.setInterval(40);
    connect(&m_pacer, &QTimer::timeout, this, &OutputTap::tick);
    m_rateClock.setInterval(1000);
    connect(&m_rateClock, &QTimer::timeout, this, [this] {
        const qint64 now = steadyMs();
        const double seconds = qMax<qint64>(1, now - m_rateSince) / 1000.0;
        m_rateSince = now;
        const qreal rendered = m_framesRendered.exchange(0) / seconds;
        const qreal captured = m_framesCaptured.exchange(0) / seconds;
        if (qAbs(rendered - m_renderRate) > 0.05 || qAbs(captured - m_captureRate) > 0.05) {
            m_renderRate = rendered;
            m_captureRate = captured;
            emit rateChanged();
        }
    });
}

OutputTap::~OutputTap()
{
    attach(nullptr);
    m_pool.waitForDone();
}

bool OutputTap::shouldCapture(qint64 now, qint64 lastCapture, bool pending, int intervalMs)
{
    return !pending && now - lastCapture >= intervalMs;
}

bool OutputTap::shouldRefresh(qint64 now, qint64 lastFrame, bool missed, bool pending, int intervalMs)
{
    return missed && !pending && now - lastFrame >= intervalMs;
}

bool OutputTap::shouldFlush(qint64 now, qint64 captureAt, qint64 lastFrame, bool pending, bool flushing)
{
    return pending && !flushing && now - captureAt >= kFlushAfterMs && now - lastFrame >= kFlushAfterMs;
}

int OutputTap::intervalFor(const QSize &pixels)
{
    // ~12 images par seconde jusqu'au 1080p ; moins au-delà, pour garder le même débit de relecture.
    const qint64 area = qint64(qMax(1, pixels.width())) * qMax(1, pixels.height());
    const qint64 reference = 1920LL * 1080LL;
    return int(std::clamp<qint64>(80 * area / reference, 80, 400));
}

QImage OutputTap::toImage(const QByteArray &data, const QSize &size, PixelLayout layout, bool yUp, int targetWidth)
{
    if (layout == PixelLayout::Unsupported || size.isEmpty() || data.isEmpty())
        return {};
    const qsizetype bytesPerLine = data.size() / size.height();
    if (bytesPerLine < qsizetype(size.width()) * 4)
        return {};
    // BGRA en mémoire = ARGB32 sur une machine petit-boutiste ; l'alpha du tampon d'affichage n'a pas de sens ici.
    const QImage::Format format = layout == PixelLayout::Bgra8 ? QImage::Format_RGB32 : QImage::Format_RGBX8888;
    QImage view(reinterpret_cast<const uchar *>(data.constData()), size.width(), size.height(), bytesPerLine, format);
    QImage image = view.convertToFormat(QImage::Format_RGB32);   // copie : `data` peut disparaître ensuite
    if (yUp)
        image = image.flipped(Qt::Vertical);
    if (targetWidth > 0 && image.width() > targetWidth)
        image = image.scaledToWidth(targetWidth, Qt::SmoothTransformation);
    return image;
}

void OutputTap::attach(QQuickWindow *window)
{
    if (window == m_window.data() && (window || !m_renderConnection))
        return;
    if (m_renderConnection)
        disconnect(m_renderConnection);
    m_renderConnection = {};
    m_window = window;
    // Toute image encore en route appartient à l'ancienne fenêtre : elle sera ignorée.
    m_generation.fetch_add(1);
    m_pending = false;
    m_missed = false;
    m_lastCaptureAt = 0;
    if (window) {
        m_intervalMs = intervalFor(window->size() * window->devicePixelRatio());
        m_renderConnection = connect(window, &QQuickWindow::afterRendering, this,
                                     [this, window] { onAfterRendering(window); }, Qt::DirectConnection);
    }
    if (!m_frame.isNull() && !window) {
        m_frame = {};
        m_sourceSize = {};
        emit frameChanged();
    }
    updateEnabled();
}

void OutputTap::addViewer()
{
    ++m_viewers;
    updateEnabled();
}

void OutputTap::removeViewer()
{
    m_viewers = qMax(0, m_viewers - 1);
    updateEnabled();
}

void OutputTap::setSuspended(bool suspended)
{
    m_suspended = suspended;
    updateEnabled();
}

void OutputTap::updateEnabled()
{
    const bool enabled = m_window && m_viewers > 0 && !m_suspended;
    if (enabled == m_enabled.load())
        return;
    m_enabled = enabled;
    if (enabled) {
        m_rateSince = steadyMs();
        m_framesRendered = 0;
        m_framesCaptured = 0;
        m_pacer.start();
        m_rateClock.start();
        // Une image tout de suite : le cadre n'attend pas le prochain changement à l'écran.
        m_missed = true;
        m_window->update();
    } else {
        // Plus personne ne regarde : une image encore en route (relecture ou conversion) ne sera pas livrée,
        // et la prochaine prise repartira d'un état propre (constaté : une image livrée après l'arrêt).
        m_generation.fetch_add(1);
        m_pending = false;
        m_pacer.stop();
        m_rateClock.stop();
        if (m_renderRate != 0 || m_captureRate != 0) {
            m_renderRate = 0;
            m_captureRate = 0;
            emit rateChanged();
        }
    }
    emit watchingChanged();
}

// Fil de rendu, juste après le dessin de l'image et avant son envoi à l'écran.
void OutputTap::onAfterRendering(QQuickWindow *window)
{
    if (!m_enabled.load())
        return;
    const qint64 now = steadyMs();
    m_lastFrameAt = now;
    m_framesRendered.fetch_add(1);
    if (!shouldCapture(now, m_lastCaptureAt.load(), m_pending.load(), m_intervalMs.load())) {
        m_missed = true;
        return;
    }
    QRhi *rhi = window->rhi();
    QRhiSwapChain *swapChain = window->swapChain();
    QRhiCommandBuffer *commands = swapChain ? swapChain->currentFrameCommandBuffer() : nullptr;
    if (!rhi || !commands)
        return;

    m_pending = true;
    m_missed = false;
    m_lastCaptureAt = now;
    const quint64 generation = m_generation.load();
    const bool yUp = rhi->isYUpInFramebuffer();

    // Relecture du tampon d'affichage de cette image ; le résultat arrive quand le processeur graphique a fini.
    auto *result = new QRhiReadbackResult;
    result->completed = [this, result, generation, yUp] {
        const QByteArray data = result->data;
        const QSize size = result->pixelSize;
        const PixelLayout layout = result->format == QRhiTexture::BGRA8 ? PixelLayout::Bgra8
                                 : (result->format == QRhiTexture::RGBA8 ? PixelLayout::Rgba8 : PixelLayout::Unsupported);
        const int format = int(result->format);
        // La relecture est finie côté processeur graphique : une autre peut partir.
        if (generation == m_generation.load())
            m_pending = false;
        // Le résultat ne peut pas se détruire pendant l'exécution de sa propre fonction : il l'est plus tard.
        QMetaObject::invokeMethod(QCoreApplication::instance(), [result] { delete result; }, Qt::QueuedConnection);
        if (generation != m_generation.load())
            return;   // image d'une fenêtre qui n'est plus suivie
        m_framesCaptured.fetch_add(1);
        m_pool.start([this, data, size, layout, yUp, generation, format] {
            const QImage image = toImage(data, size, layout, yUp, kTargetWidth);
            QMetaObject::invokeMethod(this, [this, image, size, generation, format] {
                if (image.isNull())
                    setError(tr("Image de la sortie illisible (format de rendu %1 non pris en charge).").arg(format));
                deliver(image, size, generation);
            }, Qt::QueuedConnection);
        });
    };
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    batch->readBackTexture(QRhiReadbackDescription(), result);
    commands->resourceUpdate(batch);
}

void OutputTap::deliver(const QImage &image, const QSize &source, quint64 generation)
{
    if (generation != m_generation.load() || image.isNull())
        return;
    if (!m_error.isEmpty())
        setError({});
    m_frame = image;
    m_sourceSize = source;
    m_frameTime = QDateTime::currentMSecsSinceEpoch();
    ++m_serial;
    emit frameChanged();
}

// Fil principal : la dernière image rendue a-t-elle été relue ? Sinon, on en redemande une.
void OutputTap::tick()
{
    if (!m_enabled.load() || !m_window)
        return;
    const qint64 now = steadyMs();
    if (shouldFlush(now, m_lastCaptureAt.load(), m_lastFrameAt.load(), m_pending.load(), m_flushing->load())) {
        *m_flushing = true;
        m_window->scheduleRenderJob(new FlushJob(m_window, m_flushing), QQuickWindow::NoStage);
        return;
    }
    if (shouldRefresh(now, m_lastFrameAt.load(), m_missed.load(), m_pending.load(), m_intervalMs.load())) {
        m_missed = false;
        m_window->update();
    }
}

void OutputTap::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    if (!error.isEmpty())
        logWarning(kCategory, error);
    emit errorChanged();
}

} // namespace lyne
