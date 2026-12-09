#include "media/MediaLab.h"

#include "core/Journal.h"

#include <QDir>
#include <QFileInfo>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("média");
}

MediaLab::MediaLab(QObject *parent)
    : QObject(parent)
{
    connect(&m_probe, &MediaProbe::finished, this, [this](const MediaProbeResult &result) {
        m_result = result;
        m_probing = false;
        m_hasResult = true;

        if (result.ok)
            logInfo(kCategory, tr("Test de décodage réussi : %1 — %2").arg(lastFileName(), result.summary()));
        else
            logError(kCategory, tr("Test de décodage échoué : %1 — %2").arg(lastFileName(), result.error));

        emit changed();
        emit probeFinished(result.ok);
    });
}

QString MediaLab::lastSummary() const
{
    return m_hasResult ? m_result.summary() : QString();
}

QString MediaLab::lastFileName() const
{
    if (m_source.isEmpty())
        return {};
    return m_source.isLocalFile() ? QFileInfo(m_source.toLocalFile()).fileName() : m_source.toString();
}

QUrl MediaLab::toUrl(const QString &pathOrUrl)
{
    const QString trimmed = pathOrUrl.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (trimmed.startsWith(QLatin1String("file:")) || trimmed.startsWith(QLatin1String("http:"))
        || trimmed.startsWith(QLatin1String("https:")))
        return QUrl(trimmed);

    QString path = trimmed;
    if (path.startsWith(QLatin1String("~/")))
        path = QDir::homePath() + path.mid(1);
    return QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
}

void MediaLab::probe(const QString &pathOrUrl)
{
    const QUrl url = toUrl(pathOrUrl);
    if (url.isEmpty())
        return;

    m_source = url;
    m_probing = true;
    m_hasResult = false;
    emit changed();

    logInfo(kCategory, tr("Test de décodage : %1").arg(lastFileName()));
    m_probe.start(url);
}

} // namespace lyne
