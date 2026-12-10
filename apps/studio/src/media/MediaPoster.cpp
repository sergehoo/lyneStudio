#include "media/MediaPoster.h"

#include "media/NativeMediaInspector.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QRunnable>
#include <QSaveFile>
#include <QUrl>

namespace lyne {

namespace {

class PosterResponse : public QQuickImageResponse, public QRunnable
{
public:
    PosterResponse(const QString &path, const QString &cacheDirectory)
        : m_path(path)
        , m_cacheDirectory(cacheDirectory)
    {
        setAutoDelete(false);   // le moteur QML détruit la réponse quand il n'en a plus besoin
    }

    void run() override
    {
        m_image = MediaPosterProvider::posterFor(m_path, m_cacheDirectory);
        emit finished();
    }

    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }

    QString errorString() const override
    {
        return m_image.isNull() ? QStringLiteral("Aucune image n'a pu être tirée de ce fichier.") : QString();
    }

private:
    QString m_path;
    QString m_cacheDirectory;
    QImage m_image;
};

} // namespace

MediaPosterProvider::MediaPosterProvider(const QString &cacheDirectory)
    : m_cacheDirectory(cacheDirectory)
{
    m_pool.setMaxThreadCount(2);   // jamais de quoi gêner le décodage du direct
}

QString MediaPosterProvider::pathFromId(const QString &id)
{
    const QString decoded = QUrl::fromPercentEncoding(id.toUtf8());
    const QUrl url(decoded);
    return url.isLocalFile() ? url.toLocalFile() : decoded;
}

QString MediaPosterProvider::cacheFileFor(const QString &filePath, const QString &cacheDirectory)
{
    const QFileInfo file(filePath);
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(file.absoluteFilePath().toUtf8());
    hash.addData(QByteArray::number(file.size()));
    hash.addData(QByteArray::number(file.lastModified().toMSecsSinceEpoch()));
    return QDir(cacheDirectory).filePath(QString::fromLatin1(hash.result().toHex()) + QStringLiteral(".jpg"));
}

QImage MediaPosterProvider::posterFor(const QString &filePath, const QString &cacheDirectory)
{
    if (filePath.isEmpty() || !QFileInfo(filePath).isFile())
        return {};
    const QString cached = cacheFileFor(filePath, cacheDirectory);
    QImage image;
    if (QFileInfo::exists(cached) && image.load(cached))
        return image;

    // Une vignette à la fois est fabriquée : deux demandes pour le même fichier n'en font qu'une.
    static QMutex making;
    QMutexLocker lock(&making);
    if (QFileInfo::exists(cached) && image.load(cached))
        return image;
    image = native::posterFrame(filePath, kPosterWidth);
    if (image.isNull())
        return {};
    if (QDir().mkpath(cacheDirectory)) {
        QSaveFile out(cached);
        if (out.open(QIODevice::WriteOnly) && image.convertToFormat(QImage::Format_RGB888).save(&out, "JPG", 85))
            out.commit();
    }
    return image;
}

QQuickImageResponse *MediaPosterProvider::requestImageResponse(const QString &id, const QSize &)
{
    auto *response = new PosterResponse(pathFromId(id), m_cacheDirectory);
    m_pool.start(response);
    return response;
}

} // namespace lyne
