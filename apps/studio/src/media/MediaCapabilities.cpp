#include "media/MediaCapabilities.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QMediaFormat>

namespace lyne {

MediaCapabilities::MediaCapabilities(QObject *parent)
    : QObject(parent)
{
    QMediaFormat format;

    for (const auto fileFormat : format.supportedFileFormats(QMediaFormat::Decode))
        m_containers << QMediaFormat::fileFormatName(fileFormat);
    for (const auto codec : format.supportedVideoCodecs(QMediaFormat::Decode))
        m_videoCodecs << QMediaFormat::videoCodecName(codec);
    for (const auto codec : format.supportedAudioCodecs(QMediaFormat::Decode))
        m_audioCodecs << QMediaFormat::audioCodecName(codec);

    m_containers.sort(Qt::CaseInsensitive);
    m_videoCodecs.sort(Qt::CaseInsensitive);
    m_audioCodecs.sort(Qt::CaseInsensitive);

    // Greffons de backend présents (ffmpeg, darwin, windows…). Le backend
    // effectivement chargé peut être imposé par QT_MEDIA_BACKEND.
    const auto libraryPaths = QCoreApplication::libraryPaths();
    for (const QString &path : libraryPaths) {
        const QDir dir(path + QStringLiteral("/multimedia"));
        const auto files = dir.entryInfoList(QDir::Files);
        for (const QFileInfo &file : files) {
            const QString name = file.completeBaseName();
            if (!m_backendPlugins.contains(name))
                m_backendPlugins << name;
        }
    }
    m_forcedBackend = qEnvironmentVariable("QT_MEDIA_BACKEND");
}

QJsonObject MediaCapabilities::toJson() const
{
    return {
        { QStringLiteral("containers"), QJsonArray::fromStringList(m_containers) },
        { QStringLiteral("videoCodecs"), QJsonArray::fromStringList(m_videoCodecs) },
        { QStringLiteral("audioCodecs"), QJsonArray::fromStringList(m_audioCodecs) },
        { QStringLiteral("backendPlugins"), QJsonArray::fromStringList(m_backendPlugins) },
        { QStringLiteral("forcedBackend"), m_forcedBackend },
    };
}

} // namespace lyne
