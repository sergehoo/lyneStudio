#include "media/SrtReceiver.h"

#include "media/FrameQueue.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMutexLocker>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>

#include <chrono>
#include <cstring>

#ifdef LYNE_HAS_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/hwcontext.h>
}
#endif

namespace lyne {

namespace {
constexpr qint64 kFirstDataMs = 3000;     // après la connexion, attente des premières données
constexpr qint64 kSilenceProbeMs = 300;   // ensuite, attente d'une lecture : un silence se voit vite

constexpr qint64 kSilenceReopenMs = 6000;   // silence au-delà duquel l'écoute est rouverte

qint64 nowMs()
{
    static const QElapsedTimer timer = [] {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return timer.elapsed();
}

#ifdef LYNE_HAS_FFMPEG
QString avError(int code)
{
    char text[256] = {};
    av_strerror(code, text, sizeof text);
    return QString::fromUtf8(text);
}

// L'arrêt demandé interrompt toute attente de FFmpeg (écoute, lecture).
int interrupted(void *flag)
{
    return static_cast<std::atomic<bool> *>(flag)->load() ? 1 : 0;
}

AVPixelFormat preferHardware(AVCodecContext *, const AVPixelFormat *formats)
{
    for (const AVPixelFormat *format = formats; *format != AV_PIX_FMT_NONE; ++format) {
        if (*format == AV_PIX_FMT_VIDEOTOOLBOX)
            return *format;
    }
    return formats[0];
}

void copyPlane(uchar *to, int toStride, const uint8_t *from, int fromStride, int width, int rows)
{
    for (int row = 0; row < rows; ++row)
        std::memcpy(to + qsizetype(row) * toStride, from + qsizetype(row) * fromStride, size_t(width));
}

// Une image décodée (NV12 du décodeur matériel, ou YUV 4:2:0 du décodeur logiciel) en image Qt.
QVideoFrame toVideoFrame(const AVFrame *frame)
{
    const int width = frame->width;
    const int height = frame->height;
    if (frame->format == AV_PIX_FMT_NV12) {
        QVideoFrame out(QVideoFrameFormat(QSize(width, height), QVideoFrameFormat::Format_NV12));
        if (!out.map(QVideoFrame::WriteOnly))
            return {};
        copyPlane(out.bits(0), out.bytesPerLine(0), frame->data[0], frame->linesize[0], width, height);
        copyPlane(out.bits(1), out.bytesPerLine(1), frame->data[1], frame->linesize[1], width + (width & 1), (height + 1) / 2);
        out.unmap();
        return out;
    }
    if (frame->format == AV_PIX_FMT_YUV420P || frame->format == AV_PIX_FMT_YUVJ420P) {
        QVideoFrame out(QVideoFrameFormat(QSize(width, height), QVideoFrameFormat::Format_YUV420P));
        if (!out.map(QVideoFrame::WriteOnly))
            return {};
        copyPlane(out.bits(0), out.bytesPerLine(0), frame->data[0], frame->linesize[0], width, height);
        copyPlane(out.bits(1), out.bytesPerLine(1), frame->data[1], frame->linesize[1], (width + 1) / 2, (height + 1) / 2);
        copyPlane(out.bits(2), out.bytesPerLine(2), frame->data[2], frame->linesize[2], (width + 1) / 2, (height + 1) / 2);
        out.unmap();
        return out;
    }
    return {};
}
#endif

} // namespace

SrtReceiver::SrtReceiver(const Settings &settings, QVideoSink *sink, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_sink(sink)
{
}

SrtReceiver::~SrtReceiver()
{
    stop();
}

bool SrtReceiver::available()
{
#ifdef LYNE_HAS_FFMPEG
    return true;
#else
    return false;
#endif
}

void SrtReceiver::start()
{
    if (m_thread.joinable())
        return;
    m_stop = false;
    m_thread = std::thread([this] { run(); });
}

void SrtReceiver::stop()
{
    m_stop = true;
    if (m_thread.joinable())
        m_thread.join();
}

QString SrtReceiver::stateName() const
{
    QMutexLocker lock(&m_mutex);
    return m_state.name();
}

QString SrtReceiver::stateLabel() const
{
    QMutexLocker lock(&m_mutex);
    return m_state.label();
}

bool SrtReceiver::visible() const
{
    QMutexLocker lock(&m_mutex);
    return m_state.visibleAt(nowMs());
}

int SrtReceiver::frames() const
{
    QMutexLocker lock(&m_mutex);
    return m_state.frames();
}

int SrtReceiver::dropped() const
{
    QMutexLocker lock(&m_mutex);
    return m_dropped;
}

QString SrtReceiver::decoder() const
{
    QMutexLocker lock(&m_mutex);
    return m_decoder;
}

void SrtReceiver::publish(const SourceState &state, int dropped)
{
    bool changed = false;
    {
        QMutexLocker lock(&m_mutex);
        m_state = state;
        m_dropped = dropped;
        changed = state.name() != m_lastName || state.attempts() != 0;
        m_lastName = state.name();
    }
    if (changed)
        emit stateChanged();   // d'un autre fil : livré au fil principal par la connexion
}

void SrtReceiver::run()
{
    SourceState state;
    state.start(nowMs());
#ifndef LYNE_HAS_FFMPEG
    state.failed(nowMs(), tr("la réception SRT n'est pas dans cette construction de Lyne (tools/build-media-deps.sh)"), true);
    publish(state, 0);
#else
    av_log_set_level(AV_LOG_ERROR);
    publish(state, 0);
    QVideoSink *sink = m_sink.data();
    FrameQueue queue(80, 4);
    QHash<int, QVideoFrame> pending;
    int nextId = 0;
    const auto deliver = [&] {
        std::optional<FrameQueue::Entry> shown;
        while (const auto entry = queue.take(nowMs()))
            shown = entry;
        if (!shown)
            return;
        // Les images sautées par la file sont oubliées ; la plus récente part vers le fil principal.
        for (auto it = pending.begin(); it != pending.end();) {
            if (it.key() < shown->id)
                it = pending.erase(it);
            else
                ++it;
        }
        const QVideoFrame frame = pending.take(shown->id);
        if (sink && frame.isValid())
            QMetaObject::invokeMethod(sink, [sink, frame] { sink->setVideoFrame(frame); }, Qt::QueuedConnection);
    };

    while (!m_stop) {
        if (state.state() == SourceState::State::Reconnecting) {
            if (!state.retryDue(nowMs())) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            state.retrying(nowMs());
            publish(state, queue.dropped());
        }

        // --- Écoute : le téléphone appelle. Attente courte, pour revenir voir si l'arrêt est demandé.
        AVFormatContext *format = avformat_alloc_context();
        format->interrupt_callback = { &interrupted, &m_stop };
        format->probesize = 1000000;
        format->max_analyze_duration = 1000000;
        const bool caller = !m_settings.host.isEmpty();
        AVDictionary *options = nullptr;
        av_dict_set(&options, "mode", caller ? "caller" : "listener", 0);
        av_dict_set_int(&options, "latency", qint64(m_settings.latencyMs) * 1000, 0);
        if (caller) {
            av_dict_set_int(&options, "connect_timeout", 2000, 0);
            if (!m_settings.streamId.isEmpty())
                av_dict_set(&options, "streamid", m_settings.streamId.toUtf8().constData(), 0);
        } else {
            av_dict_set_int(&options, "listen_timeout", 1000000, 0);
        }
        // Premières images : jusqu'à 3 s. Un téléphone se connecte avant que son codeur ait produit une image (essai réel :
        // Lyne Broadcast sur Samsung) ; avec 0,3 s, Lyne le prenait pour « personne » et coupait la liaison. Ensuite, 0,3 s
        // (voir plus bas) : un téléphone qui se tait se voit vite.
        av_dict_set_int(&options, "timeout", kFirstDataMs * 1000, 0);
        if (!m_settings.passphrase.isEmpty()) {
            av_dict_set(&options, "passphrase", m_settings.passphrase.toUtf8().constData(), 0);
            av_dict_set(&options, "pbkeylen", "16", 0);
        }
        const QByteArray url = (caller ? QStringLiteral("srt://%1:%2").arg(m_settings.host).arg(m_settings.port)
                                       : QStringLiteral("srt://0.0.0.0:%1").arg(m_settings.port)).toUtf8();
        int status = avformat_open_input(&format, url.constData(), nullptr, &options);
        av_dict_free(&options);
        if (status < 0) {
            if (m_stop)
                break;
            if (caller) {
                // La passerelle refuse tant que le téléphone ne publie pas : on attend, sans parler d'erreur.
                for (int i = 0; i < 10 && !m_stop; ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            const QString text = avError(status);
            if (status == AVERROR(ETIMEDOUT) || status == AVERROR(EAGAIN) || text.contains(QLatin1String("timed out"), Qt::CaseInsensitive))
                continue;   // personne ne s'est connecté : on réécoute
            const bool taken = status == AVERROR(EADDRINUSE) || text.contains(QLatin1String("in use"), Qt::CaseInsensitive);
            state.failed(nowMs(), taken ? tr("le port %1 est déjà pris : choisissez-en un autre").arg(m_settings.port)
                                        : tr("réception impossible : %1").arg(text), false);
            publish(state, queue.dropped());
            continue;
        }

        // --- Un téléphone est connecté : son flux vidéo, son décodeur (matériel si possible).
        AVCodecContext *codec = nullptr;
        AVBufferRef *hardware = nullptr;
        int stream = -1;
        const AVCodec *decoder = nullptr;
        if (avformat_find_stream_info(format, nullptr) >= 0)
            stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
        // Le flux est là : attente courte désormais, pour voir vite un téléphone qui se tait.
        if (format->pb && av_opt_set_int(format->pb, "rw_timeout", kSilenceProbeMs * 1000, AV_OPT_SEARCH_CHILDREN) < 0)
            qWarning("SRT : attente de lecture non réglable, un téléphone muet sera vu plus tard.");
        if (stream >= 0 && decoder) {
            codec = avcodec_alloc_context3(decoder);
            avcodec_parameters_to_context(codec, format->streams[stream]->codecpar);
            codec->flags |= AV_CODEC_FLAG_LOW_DELAY;
            if (av_hwdevice_ctx_create(&hardware, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, nullptr, nullptr, 0) >= 0) {
                codec->hw_device_ctx = av_buffer_ref(hardware);
                codec->get_format = preferHardware;
            }
            if (avcodec_open2(codec, decoder, nullptr) < 0)
                avcodec_free_context(&codec);
        }
        if (!codec) {
            av_buffer_unref(&hardware);
            avformat_close_input(&format);
            if (m_stop)
                break;
            state.failed(nowMs(), tr("le téléphone n'envoie pas de vidéo lisible (H.264 ou HEVC attendue)"), false);
            publish(state, queue.dropped());
            continue;
        }
        {
            QMutexLocker lock(&m_mutex);
            m_decoder = hardware ? tr("VideoToolbox (matériel)") : tr("logiciel");
        }
        queue.reset();
        pending.clear();
        AVPacket *packet = av_packet_alloc();
        AVFrame *frame = av_frame_alloc();
        AVFrame *transferred = av_frame_alloc();
        const AVRational timeBase = format->streams[stream]->time_base;
        const qint64 connectedAt = nowMs();
        while (!m_stop) {
            status = av_read_frame(format, packet);
            const qint64 now = nowMs();
            if (status == AVERROR(EAGAIN) || status == AVERROR(ETIMEDOUT)) {
                state.tick(now);       // le Wi-Fi se tait : figée, puis perdue ; la connexion reste ouverte un moment
                deliver();
                // Un téléphone disparu sans un mot (batterie, Wi-Fi coupé) : le réseau ne le dit pas toujours. Après un
                // long silence, on ferme et on rouvre l'écoute pour qu'il puisse revenir.
                const qint64 silentSince = qMax(connectedAt, state.lastFrameAt());
                if (now - silentSince > kSilenceReopenMs) {
                    state.disconnected(now);
                    publish(state, queue.dropped());
                    break;
                }
                publish(state, queue.dropped());
                continue;
            }
            if (status < 0) {
                state.disconnected(now);   // fin ou coupure : on rouvrira l'écoute
                publish(state, queue.dropped());
                break;
            }
            if (packet->stream_index == stream && avcodec_send_packet(codec, packet) >= 0) {
                while (avcodec_receive_frame(codec, frame) >= 0) {
                    const AVFrame *picture = frame;
                    if (frame->format == AV_PIX_FMT_VIDEOTOOLBOX) {
                        av_frame_unref(transferred);
                        if (av_hwframe_transfer_data(transferred, frame, 0) < 0)
                            continue;
                        picture = transferred;
                    }
                    const QVideoFrame video = toVideoFrame(picture);
                    if (!video.isValid())
                        continue;
                    const qint64 pts = frame->best_effort_timestamp == AV_NOPTS_VALUE
                                           ? now : av_rescale_q(frame->best_effort_timestamp, timeBase, AVRational { 1, 1000 });
                    const int id = nextId++;
                    pending.insert(id, video);
                    queue.push(pts, id, now);
                    state.frame(now);
                }
            }
            av_packet_unref(packet);
            deliver();
            publish(state, queue.dropped());
        }
        av_frame_free(&transferred);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        av_buffer_unref(&hardware);
        avformat_close_input(&format);
    }
#endif
    state.stop();
    publish(state, 0);
}

} // namespace lyne
