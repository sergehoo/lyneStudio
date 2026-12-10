#include "media/MediaImporter.h"

#include "core/Journal.h"
#include "data/Library.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("média");
}

MediaImporter::MediaImporter(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
    // ffmpeg n'est pas livré avec Lyne : la conversion n'est proposée que si
    // l'outil est déjà installé sur le poste.
    m_converterPath = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (m_converterPath.isEmpty()) {
        m_converterPath = QStandardPaths::findExecutable(
            QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
    }
    connect(&m_probe, &MediaProbe::finished, this, &MediaImporter::onProbeFinished);
}

MediaImporter::~MediaImporter()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

QString MediaImporter::stateText() const
{
    switch (m_state) {
    case State::Probing:
        return tr("Test de décodage en cours…");
    case State::Copying:
        return tr("Copie dans la bibliothèque…");
    case State::Converting:
        return tr("Conversion en MP4 (H.264/AAC)… L'original n'est pas modifié.");
    case State::Idle:
        break;
    }
    return {};
}

void MediaImporter::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void MediaImporter::finish(bool ok, const QString &message, const QString &mediaId)
{
    m_relinkId.clear();
    m_probingConverted = false;
    setState(State::Idle);
    if (ok)
        logInfo(kCategory, message);
    else
        logError(kCategory, message);
    emit stateChanged();
    emit finished(ok, message, mediaId);
}

QString MediaImporter::managedPathFor(const QString &sourcePath, const QString &suffix) const
{
    const QFileInfo info(sourcePath);
    const QString extension = suffix.isEmpty() ? info.suffix() : suffix;
    const QString base = info.completeBaseName();
    const QDir directory(m_library->mediaDirectory());

    // Nom lisible, rendu unique sans jamais écraser un fichier existant.
    QString candidate = directory.filePath(QStringLiteral("%1.%2").arg(base, extension));
    int counter = 2;
    while (QFile::exists(candidate))
        candidate = directory.filePath(QStringLiteral("%1-%2.%3").arg(base).arg(counter++).arg(extension));
    return candidate;
}

void MediaImporter::importFile(const QUrl &source, const QString &rightsStatus, bool copy)
{
    if (isBusy() || source.isEmpty())
        return;
    m_source = source;
    m_rightsStatus = rightsStatus;
    m_copy = copy;
    m_relinkId.clear();
    m_convertible.clear();
    m_probingConverted = false;
    m_originalName = QFileInfo(source.toLocalFile()).completeBaseName();
    m_originalSource = source.toLocalFile();

    logInfo(kCategory, tr("Import : test de décodage de %1").arg(QFileInfo(m_originalSource).fileName()));
    setState(State::Probing);
    m_probe.start(source);
}

void MediaImporter::relink(const QString &mediaId, const QUrl &newLocation)
{
    if (isBusy() || newLocation.isEmpty())
        return;
    if (m_library->mediaAsset(mediaId).id.isEmpty()) {
        finish(false, tr("Média introuvable dans la bibliothèque."));
        return;
    }
    m_source = newLocation;
    m_relinkId = mediaId;
    m_copy = false;
    m_convertible.clear();
    m_probingConverted = false;
    setState(State::Probing);
    m_probe.start(newLocation);
}

void MediaImporter::cancel()
{
    if (m_state == State::Converting && m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
        QFile::remove(m_convertedPath);  // on ne laisse pas de fichier à moitié écrit
        finish(false, tr("Conversion annulée. L'original n'a pas été modifié."));
    }
}

void MediaImporter::onProbeFinished(const MediaProbeResult &result)
{
    if (m_state != State::Probing)
        return;

    const QString fileName = QFileInfo(result.path).fileName();

    if (!result.ok) {
        if (m_probingConverted) {
            QFile::remove(m_convertedPath);
            finish(false, tr("La copie convertie de « %1 » reste illisible : %2").arg(m_originalName, result.error));
            return;
        }
        // Fichier présent mais illisible : c'est le cas où une conversion peut aider.
        const bool present = QFileInfo::exists(result.path) && QFileInfo(result.path).size() > 0;
        if (present && m_relinkId.isEmpty())
            m_convertible = m_source;
        QString message = tr("« %1 » n'a pas été ajouté : %2").arg(fileName, result.error);
        if (present && m_relinkId.isEmpty()) {
            message += isConverterAvailable()
                ? tr(" Vous pouvez lancer la conversion depuis Lyne.")
                : tr(" L'outil de conversion ffmpeg n'est pas installé sur ce poste.");
        }
        finish(false, message);
        return;
    }

    if (!m_relinkId.isEmpty()) {
        MediaAsset asset = m_library->mediaAsset(m_relinkId);
        asset.path = result.path;
        asset.managed = false;
        asset.size = QFileInfo(result.path).size();
        asset.durationMs = result.durationMs;
        asset.width = result.resolution.width();
        asset.height = result.resolution.height();
        asset.videoCodec = result.videoCodec;
        asset.audioCodec = result.audioCodec;
        const QString id = asset.id;
        if (!m_library->saveMedia(asset))
            finish(false, m_library->lastError());
        else
            finish(true, tr("« %1 » relié à %2").arg(asset.name, result.path), id);
        return;
    }

    if (m_probingConverted) {
        storeAsset(result, m_convertedPath, true);
        return;
    }
    if (m_copy) {
        startCopy(result);
        return;
    }
    storeAsset(result, result.path, false);
}

void MediaImporter::startCopy(const MediaProbeResult &result)
{
    const QString target = managedPathFor(result.path);
    setState(State::Copying);

    // La copie d'un gros fichier ne doit pas figer la régie.
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, watcher, result, target] {
        watcher->deleteLater();
        if (!watcher->result()) {
            QFile::remove(target);
            finish(false, tr("Copie impossible vers %1 (espace disque ou droits d'accès).").arg(target));
            return;
        }
        storeAsset(result, target, true);
    });
    const QString source = result.path;
    watcher->setFuture(QtConcurrent::run([source, target] { return QFile::copy(source, target); }));
}

void MediaImporter::storeAsset(const MediaProbeResult &result, const QString &path, bool managed)
{
    MediaAsset asset;
    asset.name = m_originalName;
    asset.kind = result.kind;
    asset.path = path;
    asset.managed = managed;
    asset.size = QFileInfo(path).size();
    asset.durationMs = result.durationMs;
    asset.width = result.resolution.width();
    asset.height = result.resolution.height();
    asset.videoCodec = result.videoCodec;
    asset.audioCodec = result.audioCodec;
    asset.provenance.source = m_originalSource;
    asset.provenance.rightsStatus = m_rightsStatus.isEmpty() ? QStringLiteral("unknown") : m_rightsStatus;
    if (m_probingConverted)
        asset.provenance.license = tr("Copie convertie par Lyne ; original conservé à son emplacement.");

    if (!m_library->saveMedia(asset)) {
        finish(false, m_library->lastError());
        return;
    }
    m_convertible.clear();
    finish(true, tr("Média ajouté à la bibliothèque : %1 — %2").arg(asset.name, result.summary()), asset.id);
}

void MediaImporter::convertAndImport(const QString &rightsStatus)
{
    if (isBusy() || m_convertible.isEmpty())
        return;
    if (!isConverterAvailable()) {
        finish(false, tr("Conversion impossible : l'outil ffmpeg n'est pas installé sur ce poste."));
        return;
    }

    m_rightsStatus = rightsStatus;
    m_source = m_convertible;
    m_originalSource = m_convertible.toLocalFile();
    m_originalName = QFileInfo(m_originalSource).completeBaseName();
    m_convertedPath = managedPathFor(m_originalSource, QStringLiteral("mp4"));

    m_process = new QProcess(this);
    m_process->setProgram(m_converterPath);
    // -n : ne jamais écraser un fichier ; la source n'est ouverte qu'en lecture.
    m_process->setArguments({
        QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-n"),
        QStringLiteral("-i"), m_originalSource,
        QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"), QStringLiteral("fast"),
        QStringLiteral("-crf"), QStringLiteral("20"), QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
        QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-b:a"), QStringLiteral("192k"),
        QStringLiteral("-movflags"), QStringLiteral("+faststart"),
        m_convertedPath,
    });

    connect(m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        QProcess *process = m_process;
        m_process = nullptr;
        const QString errors = QString::fromUtf8(process->readAllStandardError()).trimmed();
        process->deleteLater();

        if (status != QProcess::NormalExit || exitCode != 0 || !QFile::exists(m_convertedPath)) {
            QFile::remove(m_convertedPath);
            finish(false, tr("Conversion de « %1 » échouée : %2 L'original n'a pas été modifié.")
                              .arg(m_originalName, errors.isEmpty() ? tr("erreur de ffmpeg.") : errors.left(300)));
            return;
        }
        // La copie convertie passe le même test de décodage que tout autre fichier.
        m_probingConverted = true;
        setState(State::Probing);
        m_probe.start(QUrl::fromLocalFile(m_convertedPath));
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process)
            return;
        m_process->deleteLater();
        m_process = nullptr;
        finish(false, tr("Impossible de lancer ffmpeg (%1).").arg(m_converterPath));
    });

    logInfo(kCategory, tr("Conversion hors direct de %1 vers %2").arg(QFileInfo(m_originalSource).fileName(),
                                                                     QFileInfo(m_convertedPath).fileName()));
    setState(State::Converting);
    m_process->start();
}

} // namespace lyne
