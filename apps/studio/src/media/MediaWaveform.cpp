#include "media/MediaWaveform.h"

#include "media/MediaPoster.h"
#include "media/NativeAudioPeaks.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QEventLoop>
#include <QFileInfo>
#include <QPainter>
#include <QRunnable>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace lyne {

namespace {

// Le plus fort niveau d'un tampon décodé, de 0 à 1, quel que soit le format des échantillons.
float peakOf(const QAudioBuffer &buffer)
{
    const QAudioFormat format = buffer.format();
    const qsizetype count = buffer.sampleCount();
    float peak = 0;
    switch (format.sampleFormat()) {
    case QAudioFormat::Int16: {
        const auto *data = buffer.constData<qint16>();
        for (qsizetype i = 0; i < count; ++i)
            peak = std::max(peak, std::abs(float(data[i])) / 32768.0f);
        break;
    }
    case QAudioFormat::Int32: {
        const auto *data = buffer.constData<qint32>();
        for (qsizetype i = 0; i < count; ++i)
            peak = std::max(peak, std::abs(float(data[i])) / 2147483648.0f);
        break;
    }
    case QAudioFormat::Float: {
        const auto *data = buffer.constData<float>();
        for (qsizetype i = 0; i < count; ++i)
            peak = std::max(peak, std::abs(data[i]));
        break;
    }
    case QAudioFormat::UInt8: {
        const auto *data = buffer.constData<quint8>();
        for (qsizetype i = 0; i < count; ++i)
            peak = std::max(peak, std::abs(float(data[i]) - 128.0f) / 128.0f);
        break;
    }
    default:
        break;
    }
    return std::min(peak, 1.0f);
}

class WaveformResponse : public QQuickImageResponse, public QRunnable
{
public:
    WaveformResponse(const QString &path, const QSize &size)
        : m_path(path)
        , m_size(size.isValid() && !size.isEmpty() ? size : QSize(600, 48))
    {
        setAutoDelete(false);
    }

    void run() override
    {
        const QVector<float> levels = MediaWaveformProvider::levels(m_path, m_size.width());
        if (!levels.isEmpty())
            m_image = MediaWaveformProvider::draw(levels, m_size, QColor(255, 255, 255, 200));
        emit finished();
    }

    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override
    {
        return m_image.isNull() ? QStringLiteral("Aucun son lisible dans ce fichier.") : QString();
    }

private:
    QString m_path;
    QSize m_size;
    QImage m_image;
};

}  // namespace

MediaWaveformProvider::MediaWaveformProvider()
{
    m_pool.setMaxThreadCount(1);   // un décodage à la fois : jamais de quoi gêner le direct
}

QQuickImageResponse *MediaWaveformProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *response = new WaveformResponse(MediaPosterProvider::pathFromId(id), requestedSize);
    m_pool.start(response);
    return response;
}

QVector<float> MediaWaveformProvider::levels(const QString &filePath, int columns, int timeoutMs)
{
    if (filePath.isEmpty() || !QFileInfo(filePath).isFile() || columns <= 0)
        return {};
    QList<QPair<qint64, float>> peaks;   // (début du tampon en µs, niveau)
    if (const auto native = native::audioPeaks(filePath, timeoutMs)) {
        peaks = *native;     // lecteur du système, synchrone : rien ne lui survit
    } else if (!decodeWithQt(filePath, timeoutMs, &peaks)) {
        return {};
    }
    if (peaks.isEmpty())
        return {};

    const qint64 end = std::max<qint64>(1, peaks.constLast().first + 1);
    QVector<float> levels(columns, 0.0f);
    for (const auto &[time, peak] : std::as_const(peaks)) {
        const int column = std::clamp(int(double(time) / double(end) * columns), 0, columns - 1);
        levels[column] = std::max(levels[column], peak);
    }
    // Une tranche sans tampon (fichier court, image large) prend le niveau de sa voisine.
    for (int i = 1; i < columns; ++i) {
        if (levels[i] == 0.0f)
            levels[i] = levels[i - 1];
    }
    return levels;
}

bool MediaWaveformProvider::decodeWithQt(const QString &filePath, int timeoutMs, QList<QPair<qint64, float>> *peaks)
{
    // Le décodeur vit dans ce fil, avec sa propre boucle d'événements.
    QAudioDecoder decoder;
    QAudioFormat wanted;
    wanted.setSampleFormat(QAudioFormat::Float);
    wanted.setChannelCount(1);
    wanted.setSampleRate(8000);    // assez pour un niveau par tranche, bien moins de calcul
    decoder.setAudioFormat(wanted);
    decoder.setSource(QUrl::fromLocalFile(filePath));

    QEventLoop loop;
    bool failed = false;
    QObject::connect(&decoder, &QAudioDecoder::bufferReady, &loop, [&] {
        while (decoder.bufferAvailable()) {
            const QAudioBuffer buffer = decoder.read();
            if (buffer.isValid())
                peaks->append({ buffer.startTime(), peakOf(buffer) });
        }
    });
    QObject::connect(&decoder, &QAudioDecoder::finished, &loop, &QEventLoop::quit);
    QObject::connect(&decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), &loop, [&] {
        failed = true;
        loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    decoder.start();
    loop.exec();
    decoder.stop();
    return !failed;
}

QImage MediaWaveformProvider::draw(const QVector<float> &levels, const QSize &size, const QColor &color)
{
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setPen(color);
    const double middle = size.height() / 2.0;
    // À l'échelle du plus fort niveau du fichier : un son discret montre sa forme aussi bien qu'un son fort.
    const float loudest = levels.isEmpty() ? 0.0f : *std::max_element(levels.cbegin(), levels.cend());
    const float gain = loudest > 0.001f ? 0.9f / loudest : 0.0f;
    for (int x = 0; x < size.width(); ++x) {
        const float level = levels.value(int(double(x) / size.width() * levels.size())) * gain;
        const double half = std::max(0.5, level * middle);
        painter.drawLine(QPointF(x + 0.5, middle - half), QPointF(x + 0.5, middle + half));
    }
    return image;
}

}  // namespace lyne
