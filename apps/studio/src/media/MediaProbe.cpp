#include "media/MediaProbe.h"

#include "media/NativeMediaInspector.h"
#include "outputs/NativeWindowTools.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QMimeDatabase>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>

namespace lyne {

namespace {
// Nombre d'images à obtenir avant de déclarer une vidéo lisible.
constexpr int kFramesRequired = 3;

QString firstNonEmpty(const QString &a, const QString &b)
{
    return a.isEmpty() ? b : a;
}
} // namespace

QJsonObject MediaProbeResult::toJson() const
{
    return {
        { QStringLiteral("ok"), ok },
        { QStringLiteral("kind"), kind },
        { QStringLiteral("error"), error },
        { QStringLiteral("path"), path },
        { QStringLiteral("container"), container },
        { QStringLiteral("videoCodec"), videoCodec },
        { QStringLiteral("audioCodec"), audioCodec },
        { QStringLiteral("width"), resolution.width() },
        { QStringLiteral("height"), resolution.height() },
        { QStringLiteral("frameRate"), frameRate },
        { QStringLiteral("durationMs"), durationMs },
        { QStringLiteral("hasVideo"), hasVideo },
        { QStringLiteral("hasAudio"), hasAudio },
        { QStringLiteral("framesDecoded"), framesDecoded },
        { QStringLiteral("firstFrameMs"), firstFrameMs },
        { QStringLiteral("frameStorage"), frameStorage },
        { QStringLiteral("pixelFormat"), pixelFormat },
        { QStringLiteral("audioSampleRate"), audioSampleRate },
        { QStringLiteral("audioChannels"), audioChannels },
        { QStringLiteral("hardwareDecode"),
          hardwareDecode < 0 ? QStringLiteral("inconnu") : (hardwareDecode ? QStringLiteral("oui") : QStringLiteral("non")) },
    };
}

QString MediaProbeResult::summary() const
{
    if (!ok)
        return QObject::tr("Illisible sur ce poste — %1").arg(error);

    const QString unknown = QObject::tr("non identifié");
    QStringList parts;

    if (kind == QLatin1String("image")) {
        parts << QObject::tr("Image lisible") << container
              << QStringLiteral("%1 × %2").arg(resolution.width()).arg(resolution.height());
        return parts.join(QStringLiteral(" — "));
    }

    parts << (kind == QLatin1String("audio") ? QObject::tr("Audio lisible") : QObject::tr("Vidéo lisible"));
    parts << QObject::tr("conteneur %1").arg(container.isEmpty() ? unknown : container);
    if (hasVideo) {
        parts << QObject::tr("vidéo %1").arg(videoCodec.isEmpty() ? unknown : videoCodec);
        if (resolution.isValid())
            parts << QStringLiteral("%1 × %2").arg(resolution.width()).arg(resolution.height());
        if (frameRate > 0.0)
            parts << QObject::tr("%1 i/s").arg(frameRate, 0, 'f', 2);
    }
    if (hasAudio) {
        QString audio = QObject::tr("audio %1").arg(audioCodec.isEmpty() ? unknown : audioCodec);
        if (audioSampleRate > 0)
            audio += QObject::tr(", %1 Hz, %n canal(aux)", nullptr, audioChannels).arg(audioSampleRate);
        parts << audio;
    }
    if (durationMs > 0)
        parts << QObject::tr("%1 s").arg(durationMs / 1000.0, 0, 'f', 1);
    if (hasVideo && hardwareDecode >= 0)
        parts << (hardwareDecode ? QObject::tr("décodage matériel disponible pour ce codec")
                                 : QObject::tr("pas de décodage matériel pour ce codec (décodage logiciel)"));
    if (hasVideo && !frameStorage.isEmpty())
        parts << QObject::tr("images reçues en %1 (%2), première image en %3 ms")
                     .arg(frameStorage, pixelFormat)
                     .arg(firstFrameMs);
    return parts.join(QStringLiteral(" — "));
}

MediaProbe::MediaProbe(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<lyne::MediaProbeResult>();
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        finish(false, tr("Délai dépassé : aucune donnée décodée en %1 s.").arg(m_timeout.interval() / 1000.0, 0, 'f', 0));
    });
}

MediaProbe::~MediaProbe()
{
    releaseObjects();
}

MediaProbeResult MediaProbe::probeBlocking(const QUrl &source, int timeoutMs)
{
    MediaProbe probe;
    MediaProbeResult result;
    bool done = false;
    QEventLoop loop;
    connect(&probe, &MediaProbe::finished, &loop, [&](const MediaProbeResult &r) {
        result = r;
        done = true;
        loop.quit();
    });
    probe.start(source, timeoutMs);
    if (!done)
        loop.exec();
    return result;
}

void MediaProbe::start(const QUrl &source, int timeoutMs)
{
    // Une nouvelle demande remplace silencieusement un test en cours.
    m_timeout.stop();
    releaseObjects();

    m_result = {};
    m_source = source;
    m_mimeName.clear();
    m_loaded = false;
    m_running = true;
    m_clock.start();
    m_result.path = source.isLocalFile() ? source.toLocalFile() : source.toString();
    m_timeout.setInterval(timeoutMs);

    if (source.isLocalFile()) {
        const QFileInfo info(m_result.path);
        if (!info.exists()) {
            finish(false, tr("Fichier introuvable : %1").arg(m_result.path));
            return;
        }
        if (!info.isFile() || !info.isReadable()) {
            finish(false, tr("Fichier inaccessible en lecture : %1").arg(m_result.path));
            return;
        }
        if (info.size() == 0) {
            finish(false, tr("Fichier vide : %1").arg(m_result.path));
            return;
        }
        const QMimeType mime = QMimeDatabase().mimeTypeForFile(info);
        m_mimeName = mime.name();
        if (mime.name().startsWith(QLatin1String("image/"))) {
            probeImage(m_result.path);
            return;
        }
    }

    m_timeout.start();
    probeMedia(source);
}

void MediaProbe::probeImage(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QString format = QString::fromLatin1(reader.format()).toUpper();
    const QImage image = reader.read();
    if (image.isNull()) {
        finish(false, tr("Image illisible : %1").arg(reader.errorString()));
        return;
    }

    m_result.kind = QStringLiteral("image");
    m_result.container = format;
    m_result.resolution = image.size();
    m_result.framesDecoded = 1;
    m_result.firstFrameMs = m_clock.elapsed();
    finish(true);
}

void MediaProbe::probeMedia(const QUrl &source)
{
    m_player = new QMediaPlayer(this);
    m_sink = new QVideoSink(this);
    m_player->setVideoSink(m_sink);

    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &text) {
        if (error == QMediaPlayer::NoError)
            return;
        if (error == QMediaPlayer::FormatError || error == QMediaPlayer::ResourceError)
            finish(false, unsupportedMessage());
        else
            finish(false, text.isEmpty() ? tr("Erreur de lecture sans description.") : text);
    });

    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        switch (status) {
        case QMediaPlayer::LoadedMedia:
        case QMediaPlayer::BufferedMedia:
            if (!m_loaded)
                onMediaLoaded();
            break;
        case QMediaPlayer::InvalidMedia:
            finish(false, unsupportedMessage());
            break;
        case QMediaPlayer::EndOfMedia:
            if (m_result.framesDecoded > 0)
                finish(true);
            else if (m_result.hasVideo)
                // Écran en veille, le système ne livre aucune image : le fichier n'y est pour rien.
                finish(false, native::isMainDisplayAsleep()
                           ? tr("Aucune image n'a pu être décodée : l'écran de ce poste est en veille, et le système ne livre alors "
                                "aucune image vidéo. Rallumez l'écran, puis réessayez.")
                           : tr("Aucune image n'a pu être décodée."));
            break;
        default:
            break;
        }
    });

    connect(m_sink, &QVideoSink::videoFrameChanged, this, &MediaProbe::onVideoFrame);
    m_player->setSource(source);
}

void MediaProbe::collectMetadata()
{
    const QMediaMetaData meta = m_player->metaData();
    const auto videoTracks = m_player->videoTracks();
    const auto audioTracks = m_player->audioTracks();
    const QMediaMetaData video = videoTracks.value(qMax(0, m_player->activeVideoTrack()));
    const QMediaMetaData audio = audioTracks.value(qMax(0, m_player->activeAudioTrack()));

    m_result.hasVideo = m_player->hasVideo();
    m_result.hasAudio = m_player->hasAudio();
    m_result.durationMs = m_player->duration();
    m_result.container = meta.stringValue(QMediaMetaData::FileFormat);
    m_result.videoCodec = firstNonEmpty(video.stringValue(QMediaMetaData::VideoCodec),
                                        meta.stringValue(QMediaMetaData::VideoCodec));
    m_result.audioCodec = firstNonEmpty(audio.stringValue(QMediaMetaData::AudioCodec),
                                        meta.stringValue(QMediaMetaData::AudioCodec));

    QVariant resolution = video.value(QMediaMetaData::Resolution);
    if (!resolution.isValid())
        resolution = meta.value(QMediaMetaData::Resolution);
    if (resolution.isValid())
        m_result.resolution = resolution.toSize();

    QVariant frameRate = video.value(QMediaMetaData::VideoFrameRate);
    if (!frameRate.isValid())
        frameRate = meta.value(QMediaMetaData::VideoFrameRate);
    if (frameRate.isValid())
        m_result.frameRate = frameRate.toDouble();

    // Ce que le backend Qt ne dit pas, on le demande au système quand une
    // inspection native existe pour cette plateforme.
    if (m_source.isLocalFile()) {
        const native::MediaFileInfo info = native::inspectMediaFile(m_source.toLocalFile());
        if (info.available) {
            if (m_result.videoCodec.isEmpty())
                m_result.videoCodec = info.videoCodec;
            if (m_result.audioCodec.isEmpty())
                m_result.audioCodec = info.audioCodec;
            if (m_result.frameRate <= 0.0)
                m_result.frameRate = info.frameRate;
            m_result.audioSampleRate = info.audioSampleRate;
            m_result.audioChannels = info.audioChannels;
            m_result.hardwareDecode = info.hardwareDecode;
        }
    }
    if (m_result.container.isEmpty())
        m_result.container = m_mimeName;
}

QString MediaProbe::unsupportedMessage() const
{
    // Le backend ne dit pas pourquoi : on donne au moins le type du fichier
    // et la marche à suivre.
    const QString type = m_mimeName.isEmpty() ? tr("type inconnu") : m_mimeName;
    return tr("Fichier de type %1 illisible par le backend multimédia de ce poste : conteneur ou codec non "
              "pris en charge, ou fichier endommagé. L'original n'est pas modifié. Si le fichier est sain, "
              "le convertir hors direct en H.264/AAC (MP4) le rendra lisible.")
        .arg(type);
}

void MediaProbe::onMediaLoaded()
{
    m_loaded = true;
    collectMetadata();

    if (m_result.hasVideo) {
        m_result.kind = QStringLiteral("video");
        m_player->play();
    } else if (m_result.hasAudio) {
        m_result.kind = QStringLiteral("audio");
        startAudioDecodeCheck(m_source);
    } else {
        finish(false, tr("Aucune piste audio ou vidéo exploitable dans ce fichier."));
    }
}

void MediaProbe::onVideoFrame(const QVideoFrame &frame)
{
    if (!m_running || !frame.isValid())
        return;

    ++m_result.framesDecoded;
    if (m_result.framesDecoded == 1) {
        m_result.firstFrameMs = m_clock.elapsed();
        m_result.frameStorage = (frame.handleType() == QVideoFrame::RhiTextureHandle)
            ? tr("texture GPU")
            : tr("mémoire centrale");
        m_result.pixelFormat = QVideoFrameFormat::pixelFormatToString(frame.pixelFormat());
        if (!m_result.resolution.isValid())
            m_result.resolution = frame.size();
    }

    if (m_result.framesDecoded >= kFramesRequired)
        finish(true);
}

void MediaProbe::startAudioDecodeCheck(const QUrl &source)
{
    m_audioDecoder = new QAudioDecoder(this);

    connect(m_audioDecoder, &QAudioDecoder::bufferReady, this, [this] {
        const QAudioBuffer buffer = m_audioDecoder->read();
        if (buffer.isValid() && buffer.frameCount() > 0) {
            m_result.framesDecoded = 1;
            m_result.firstFrameMs = m_clock.elapsed();
            finish(true);
        }
    });
    connect(m_audioDecoder, QOverload<QAudioDecoder::Error>::of(&QAudioDecoder::error), this,
            [this](QAudioDecoder::Error) {
                const QString text = m_audioDecoder ? m_audioDecoder->errorString() : QString();
                finish(false, text.isEmpty() ? tr("Décodage audio impossible.") : text);
            });
    connect(m_audioDecoder, &QAudioDecoder::finished, this, [this] {
        if (m_running)
            finish(false, tr("Aucun échantillon audio n'a pu être décodé."));
    });

    m_audioDecoder->setSource(source);
    m_audioDecoder->start();
}

void MediaProbe::finish(bool ok, const QString &error)
{
    if (!m_running)
        return;

    m_running = false;
    m_timeout.stop();
    m_result.ok = ok;
    m_result.error = error;
    releaseObjects();
    emit finished(m_result);
}

void MediaProbe::releaseObjects()
{
    if (m_sink) {
        m_sink->disconnect(this);
        m_sink->deleteLater();
        m_sink = nullptr;
    }
    if (m_player) {
        m_player->disconnect(this);
        m_player->stop();
        m_player->deleteLater();
        m_player = nullptr;
    }
    if (m_audioDecoder) {
        m_audioDecoder->disconnect(this);
        m_audioDecoder->stop();
        m_audioDecoder->deleteLater();
        m_audioDecoder = nullptr;
    }
}

} // namespace lyne
