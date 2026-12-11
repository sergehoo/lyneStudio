#include "app/PresentationImporter.h"

#include "app/StudioController.h"
#include "content/PdfPages.h"
#include "core/Journal.h"
#include "data/Library.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImageReader>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("présentation");
constexpr int kFlatWidth = 1920;
constexpr int kOfficeTimeoutMs = 180000;

QString uniqueName(const QString &directory, const QString &fileName)
{
    return QDir(directory).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces).left(8) + QLatin1Char('-') + fileName);
}

// Remplace dans une diapositive les références « pptx-media:N » par les identifiants de la bibliothèque.
QJsonValue remapMedia(const QJsonValue &value, const QHash<QString, QString> &ids)
{
    if (value.isObject()) {
        QJsonObject object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            it.value() = remapMedia(it.value(), ids);
        return object;
    }
    if (value.isArray()) {
        QJsonArray array = value.toArray();
        QJsonArray out;
        for (const QJsonValue &item : array) {
            const QJsonValue mapped = remapMedia(item, ids);
            // Un objet dont le média n'a pas pu être repris (vidéo illisible) quitte la diapositive.
            if (mapped.isObject() && mapped.toObject().value(QStringLiteral("mediaId")).toString().startsWith(QLatin1String(PptxReader::kMediaPrefix)))
                continue;
            out.append(mapped);
        }
        return out;
    }
    if (value.isString() && value.toString().startsWith(QLatin1String(PptxReader::kMediaPrefix)) && ids.contains(value.toString()))
        return ids.value(value.toString());
    return value;
}
} // namespace

PresentationImporter::PresentationImporter(Library *library, StudioController *studio, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_studio(studio)
{
    connect(&m_analysisWatcher, &QFutureWatcher<PptxAnalysis>::finished, this, [this] {
        m_analysis = m_analysisWatcher.result();
        setState(false, {});
        if (m_analysis.ok)
            logInfo(kCategory, tr("Analyse de « %1 » : %2 diapositive(s), %3 repris, %4 convertis, %5 à vérifier, %6 ignorés.")
                                   .arg(m_analysis.fileName).arg(m_analysis.slides.size()).arg(m_analysis.count(QStringLiteral("kept")))
                                   .arg(m_analysis.count(QStringLiteral("converted"))).arg(m_analysis.count(QStringLiteral("fallback")))
                                   .arg(m_analysis.count(QStringLiteral("ignored"))));
        else
            logWarning(kCategory, tr("Analyse de « %1 » impossible : %2").arg(m_analysis.fileName, m_analysis.error));
        emit analyzed(m_analysis.ok, m_analysis.ok ? QString() : m_analysis.error);
    });
    connect(&m_extractWatcher, &QFutureWatcher<QList<Extracted>>::finished, this, [this] {
        m_extracted = m_extractWatcher.result();
        m_videosToProbe.clear();
        for (int i = 0; i < m_extracted.size(); ++i) {
            if (m_extracted.at(i).kind == QLatin1String("video") && m_extracted.at(i).readable)
                m_videosToProbe << i;
        }
        probeNextVideo();
    });
    connect(&m_flatWatcher, &QFutureWatcher<QPair<QList<Extracted>, QString>>::finished, this, [this] {
        const auto result = m_flatWatcher.result();
        finishFlat(result.first, result.second);
    });
}

PresentationImporter::~PresentationImporter()
{
    m_analysisWatcher.waitForFinished();
    m_extractWatcher.waitForFinished();
    m_flatWatcher.waitForFinished();
}

bool PresentationImporter::isFlatAvailable() const
{
    return PdfPages::available() && !OfficeRenderer::soffice().isEmpty();
}

QString PresentationImporter::flatUnavailableReason() const
{
    if (!PdfPages::available())
        return tr("Le rendu des diapositives en images n'est pas encore écrit pour ce système.");
    if (OfficeRenderer::soffice().isEmpty())
        return tr("LibreOffice n'est pas installé sur ce poste : l'import aplati a besoin de lui pour dessiner les diapositives "
                  "(libreoffice.org). L'import modifiable, lui, fonctionne sans.");
    return {};
}

void PresentationImporter::setState(bool busy, const QString &text)
{
    m_busy = busy;
    m_stateText = text;
    emit changed();
}

void PresentationImporter::reset()
{
    if (m_busy)
        return;
    m_analysis = PptxAnalysis();
    m_extracted.clear();
    emit changed();
}

void PresentationImporter::analyze(const QUrl &file)
{
    if (m_busy)
        return;
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    const QStringList fonts = QFontDatabase::families();
    m_analysis = PptxAnalysis();
    setState(true, tr("Analyse de « %1 »…").arg(QFileInfo(path).fileName()));
    m_analysisWatcher.setFuture(QtConcurrent::run([path, fonts] { return PptxReader::analyze(path, fonts); }));
}

// --- Import modifiable --------------------------------------------------------------------------------

void PresentationImporter::importEditable(const QString &rightsStatus)
{
    if (m_busy || !m_analysis.ok)
        return;
    m_rights = rightsStatus;
    setState(true, tr("Import de « %1 » : extraction des images et vidéos…").arg(m_analysis.fileName));
    const QString file = m_analysis.path;
    const QList<PptxMedia> media = m_analysis.media;
    const QString directory = m_library->mediaDirectory();
    m_extractWatcher.setFuture(QtConcurrent::run([file, media, directory] {
        QDir().mkpath(directory);
        QList<Extracted> out;
        for (int i = 0; i < media.size(); ++i) {
            Extracted e;
            e.index = i;
            e.kind = media.at(i).kind;
            const QByteArray bytes = PptxReader::part(file, media.at(i).zipPath);
            if (bytes.isEmpty()) {
                e.readable = false;
                e.note = QStringLiteral("absent du fichier");
                out << e;
                continue;
            }
            e.path = uniqueName(directory, media.at(i).fileName);
            QFile target(e.path);
            if (!target.open(QIODevice::WriteOnly) || target.write(bytes) != bytes.size()) {
                e.readable = false;
                e.note = QStringLiteral("écriture impossible : %1").arg(target.errorString());
                out << e;
                continue;
            }
            target.close();
            e.size = bytes.size();
            if (e.kind == QLatin1String("image")) {
                QImageReader reader(e.path);
                e.dimensions = reader.size();
                e.readable = reader.canRead();
                if (!e.readable)
                    e.note = QStringLiteral("image illisible");
            }
            out << e;
        }
        return out;
    }));
}

// Une vidéo n'entre dans la bibliothèque qu'après un vrai test de décodage, comme tout média.
void PresentationImporter::probeNextVideo()
{
    if (m_videosToProbe.isEmpty()) {
        finishEditable();
        return;
    }
    const int index = m_videosToProbe.takeFirst();
    setState(true, tr("Import de « %1 » : test de décodage de la vidéo…").arg(m_analysis.fileName));
    auto *probe = new MediaProbe(this);
    m_probe = probe;
    connect(probe, &MediaProbe::finished, this, [this, probe, index](const MediaProbeResult &result) {
        Extracted &e = m_extracted[index];
        e.readable = result.ok && result.hasVideo;
        if (e.readable) {
            // Dimensions, durée et codecs, gardés pour la fiche du média.
            e.dimensions = result.resolution;
            e.note = QStringLiteral("%1|%2|%3").arg(result.durationMs).arg(result.videoCodec, result.audioCodec);
        } else {
            e.note = result.error;
        }
        probe->deleteLater();
        probeNextVideo();
    });
    probe->start(QUrl::fromLocalFile(m_extracted.at(index).path), 10000);
}

QString PresentationImporter::keepOriginal() const
{
    // Une copie du fichier d'origine, gardée à côté de la bibliothèque : l'original n'est pas touché.
    const QString directory = QFileInfo(m_library->mediaDirectory()).dir().filePath(QStringLiteral("presentations"));
    QDir().mkpath(directory);
    const QString kept = QDir(directory).filePath(m_analysis.sha256.left(12) + QLatin1Char('-') + m_analysis.fileName);
    if (!QFileInfo::exists(kept))
        QFile::copy(m_analysis.path, kept);
    return kept;
}

QString PresentationImporter::registerMedia(const Extracted &file, const QString &displayName)
{
    MediaAsset asset;
    asset.name = displayName;
    asset.kind = file.kind;
    asset.path = file.path;
    asset.managed = true;
    asset.size = file.size;
    asset.width = file.dimensions.width();
    asset.height = file.dimensions.height();
    if (file.kind == QLatin1String("video")) {
        const QStringList parts = file.note.split(QLatin1Char('|'));
        asset.durationMs = parts.value(0).toLongLong();
        asset.videoCodec = parts.value(1);
        asset.audioCodec = parts.value(2);
    }
    asset.provenance.source = tr("Présentation « %1 »").arg(m_analysis.fileName);
    asset.provenance.rightsStatus = m_rights.isEmpty() ? QStringLiteral("unknown") : m_rights;
    return m_library->saveMedia(asset) ? asset.id : QString();
}

void PresentationImporter::finishEditable()
{
    // Médias : enregistrés dans la bibliothèque ; ceux qui n'ont pas pu l'être sont retirés des diapositives.
    QHash<QString, QString> ids;
    for (const Extracted &e : std::as_const(m_extracted)) {
        const PptxMedia &source = m_analysis.media.at(e.index);
        if (!e.readable) {
            if (!e.path.isEmpty())
                QFile::remove(e.path);
            m_analysis.report << PptxReportLine { 0, e.kind == QLatin1String("video") ? tr("Vidéo") : tr("Image"), QStringLiteral("ignored"),
                                                  tr("« %1 » illisible sur ce poste (%2) : retirée. Convertissez-la depuis l'onglet Médias.")
                                                      .arg(source.fileName, e.note) };
            continue;
        }
        const QString id = registerMedia(e, QStringLiteral("%1 — %2").arg(m_analysis.title, source.fileName));
        if (!id.isEmpty())
            ids.insert(QString::fromLatin1(PptxReader::kMediaPrefix) + QString::number(e.index), id);
    }

    ServiceItem item;
    item.kind = QStringLiteral("presentation");
    item.title = m_analysis.title;
    for (const PptxSlide &source : std::as_const(m_analysis.slides)) {
        Slide slide;
        // Le repère est le titre : la zone Édition numérote elle-même les diapositives.
        slide.label = source.title + (source.hidden ? tr(" (masquée dans PowerPoint)") : QString());
        slide.notes = source.notes;
        slide.content = remapMedia(source.content, ids).toObject();
        item.slides << slide;
    }
    const QString kept = keepOriginal();
    QJsonArray lines;
    for (const PptxReportLine &line : std::as_const(m_analysis.report))
        lines.append(QJsonObject { { QStringLiteral("slide"), line.slide }, { QStringLiteral("element"), line.element },
                                   { QStringLiteral("outcome"), line.outcome }, { QStringLiteral("detail"), line.detail } });
    item.payload = QJsonObject {
        { QStringLiteral("source"), m_analysis.fileName },
        { QStringLiteral("sha256"), m_analysis.sha256 },
        { QStringLiteral("mode"), QStringLiteral("editable") },
        { QStringLiteral("original"), kept },
        { QStringLiteral("report"), lines },
    };
    const int index = m_studio->addBuiltItem(item);
    setState(false, {});
    const QString message = index >= 0
        ? tr("« %1 » importée : %2 diapositive(s) modifiable(s) — %3 élément(s) à vérifier, %4 ignoré(s).")
              .arg(m_analysis.title).arg(item.slides.size()).arg(m_analysis.count(QStringLiteral("fallback")))
              .arg(m_analysis.count(QStringLiteral("ignored")))
        : tr("Import de « %1 » impossible : ouvrez d'abord un service.").arg(m_analysis.title);
    (index >= 0 ? logInfo(kCategory, message) : logWarning(kCategory, message));
    emit finished(index >= 0, message, index);
}

// --- Import aplati -----------------------------------------------------------------------------------

void PresentationImporter::importFlat(const QString &rightsStatus)
{
    if (m_busy || !m_analysis.ok)
        return;
    if (!isFlatAvailable()) {
        emit finished(false, flatUnavailableReason(), -1);
        return;
    }
    m_rights = rightsStatus;
    setState(true, tr("Import aplati de « %1 » : LibreOffice dessine les diapositives…").arg(m_analysis.fileName));
    const QString file = m_analysis.path;
    const QString directory = m_library->mediaDirectory();
    const QString base = QFileInfo(file).completeBaseName();
    m_flatWatcher.setFuture(QtConcurrent::run([file, directory, base] {
        QList<Extracted> pages;
        QTemporaryDir work;
        // Une copie sous un nom simple : le chemin d'origine n'est jamais passé à un autre programme.
        const QString copy = QDir(work.path()).filePath(QStringLiteral("presentation.pptx"));
        if (!QFile::copy(file, copy))
            return qMakePair(pages, QStringLiteral("copie de travail impossible"));
        QString error;
        const QString pdf = OfficeRenderer::toPdf(copy, work.path(), kOfficeTimeoutMs, &error);
        if (pdf.isEmpty())
            return qMakePair(pages, error);
        const QList<QImage> images = PdfPages::render(pdf, kFlatWidth, &error);
        if (images.isEmpty())
            return qMakePair(pages, error);
        QDir().mkpath(directory);
        for (int i = 0; i < images.size(); ++i) {
            Extracted page;
            page.index = i + 1;
            page.kind = QStringLiteral("image");
            page.path = uniqueName(directory, QStringLiteral("%1-diapositive-%2.png").arg(base).arg(i + 1, 2, 10, QLatin1Char('0')));
            page.dimensions = images.at(i).size();
            if (!images.at(i).save(page.path, "PNG"))
                return qMakePair(QList<Extracted>(), QStringLiteral("écriture impossible : %1").arg(page.path));
            page.size = QFileInfo(page.path).size();
            pages << page;
        }
        return qMakePair(pages, QString());
    }));
}

void PresentationImporter::finishFlat(const QList<Extracted> &pages, const QString &error)
{
    if (pages.isEmpty()) {
        setState(false, {});
        const QString message = tr("Import aplati de « %1 » impossible : %2").arg(m_analysis.fileName, error);
        logWarning(kCategory, message);
        emit finished(false, message, -1);
        return;
    }
    // Les diapositives masquées ne sont pas dessinées par LibreOffice : les titres et notes suivent celles qui le sont.
    QList<PptxSlide> shown;
    for (const PptxSlide &slide : std::as_const(m_analysis.slides)) {
        if (!slide.hidden)
            shown << slide;
    }
    const bool matched = shown.size() == pages.size();
    ServiceItem item;
    item.kind = QStringLiteral("presentation");
    item.title = m_analysis.title;
    for (const Extracted &page : pages) {
        const PptxSlide *source = matched ? &shown.at(page.index - 1) : nullptr;
        const QString id = registerMedia(page, QStringLiteral("%1 — diapositive %2").arg(m_analysis.title).arg(page.index));
        Slide slide;
        slide.label = source ? source->title : tr("Diapositive %1").arg(page.index);
        slide.notes = source ? source->notes : QString();
        slide.content = QJsonObject {
            { QStringLiteral("layout"), QStringLiteral("blank") },
            { QStringLiteral("background"), QJsonObject { { QStringLiteral("type"), QStringLiteral("media") }, { QStringLiteral("mediaId"), id },
                                                          { QStringLiteral("fit"), QStringLiteral("contain") } } },
            { QStringLiteral("objects"), QJsonArray() },
        };
        if (source && source->content.contains(QStringLiteral("transition")))
            slide.content.insert(QStringLiteral("transition"), source->content.value(QStringLiteral("transition")));
        item.slides << slide;
    }
    item.payload = QJsonObject {
        { QStringLiteral("source"), m_analysis.fileName },
        { QStringLiteral("sha256"), m_analysis.sha256 },
        { QStringLiteral("mode"), QStringLiteral("flat") },
        { QStringLiteral("original"), keepOriginal() },
    };
    const int index = m_studio->addBuiltItem(item);
    setState(false, {});
    QString message = index >= 0 ? tr("« %1 » importée aplatie : %2 image(s), apparence gardée, texte non modifiable.").arg(m_analysis.title).arg(pages.size())
                                 : tr("Import de « %1 » impossible : ouvrez d'abord un service.").arg(m_analysis.title);
    if (index >= 0 && !matched)
        message += tr(" Le nombre de pages dessinées ne correspond pas aux diapositives : titres et notes non repris.");
    (index >= 0 ? logInfo(kCategory, message) : logWarning(kCategory, message));
    emit finished(index >= 0, message, index);
}

} // namespace lyne
