#include "app/StudioController.h"

#include "app/BibleDesk.h"

#include "content/Bible.h"
#include "content/SlideBuilder.h"
#include "content/SongParser.h"
#include "content/TitleTemplates.h"
#include "media/BackgroundTemplates.h"
#include "core/Journal.h"
#include "data/Library.h"
#include "data/ShowPackage.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"
#include "presentation/TextFit.h"

#include <QCryptographicHash>
#include <QRegularExpression>

#include <functional>
#include <QDir>
#include <QSet>
#include <QCoreApplication>
#include <QUrl>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

namespace lyne {

namespace {

const QString kCategory = QStringLiteral("régie");
const QString kLastService = QStringLiteral("app.lastServiceId");

QString formatDuration(qint64 milliseconds)
{
    const qint64 seconds = milliseconds / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString mediaKindLabel(const QString &kind)
{
    if (kind == QLatin1String("video"))
        return StudioController::tr("Vidéo");
    if (kind == QLatin1String("audio"))
        return StudioController::tr("Audio");
    return StudioController::tr("Image");
}

// Écrit une valeur dans un objet JSON imbriqué : « text.body.size ».
QJsonObject withValue(QJsonObject object, const QStringList &path, const QJsonValue &value)
{
    if (path.isEmpty())
        return object;
    const QString key = path.constFirst();
    if (path.size() == 1)
        object.insert(key, value);
    else
        object.insert(key, withValue(object.value(key).toObject(), path.mid(1), value));
    return object;
}

} // namespace

StudioController::StudioController(Library *library, ServiceDocument *document, LiveSession *live, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_document(document)
    , m_live(live)
    , m_services({ QStringLiteral("serviceId"), QStringLiteral("name"), QStringLiteral("date"), QStringLiteral("status"),
                   QStringLiteral("statusLabel"), QStringLiteral("itemCount"), QStringLiteral("updated"),
                   QStringLiteral("current") },
                 QStringLiteral("serviceId"), this)
    , m_songs({ QStringLiteral("songId"), QStringLiteral("title"), QStringLiteral("author"), QStringLiteral("sectionCount"),
                QStringLiteral("rights"), QStringLiteral("rightsLabel") },
              QStringLiteral("songId"), this)
    , m_media({ QStringLiteral("mediaId"), QStringLiteral("name"), QStringLiteral("kind"), QStringLiteral("kindLabel"),
                QStringLiteral("path"), QStringLiteral("source"), QStringLiteral("missing"), QStringLiteral("info"),
                QStringLiteral("rightsLabel"), QStringLiteral("managed"), QStringLiteral("folder"), QStringLiteral("durationMs"),
                QStringLiteral("thumbnailUrl") },
              QStringLiteral("mediaId"), this)
    , m_themes({ QStringLiteral("themeId"), QStringLiteral("name"), QStringLiteral("builtin"), QStringLiteral("preview") },
               QStringLiteral("themeId"), this)
    , m_translations({ QStringLiteral("translationId"), QStringLiteral("name"), QStringLiteral("abbreviation"),
                       QStringLiteral("language"), QStringLiteral("verseCount"), QStringLiteral("bookCount"),
                       QStringLiteral("rights"), QStringLiteral("rightsLabel"), QStringLiteral("source"), QStringLiteral("license") },
                     QStringLiteral("translationId"), this)
    , m_importer(library, this)
{
    connect(m_library, &Library::servicesChanged, this, &StudioController::refreshServices);
    connect(m_library, &Library::songsChanged, this, &StudioController::refreshSongs);
    connect(m_library, &Library::mediaChanged, this, &StudioController::refreshMedia);
    connect(m_library, &Library::mediaChanged, this, &StudioController::refreshPlaylists);   // noms et états des médias des listes
    connect(m_library, &Library::playlistsChanged, this, &StudioController::refreshPlaylists);
    connect(m_library, &Library::themesChanged, this, &StudioController::refreshThemes);
    connect(m_library, &Library::bibleChanged, this, &StudioController::refreshTranslations);

    const auto onDocument = [this] {
        refreshServices();
        emit documentChanged();
    };
    connect(m_document, &ServiceDocument::changed, this, onDocument);
    connect(m_document, &ServiceDocument::opened, this, onDocument);
    connect(m_document, &ServiceDocument::closed, this, onDocument);
    connect(m_document, &ServiceDocument::saveFailed, this, [this](const QString &message) {
        emit notice(QStringLiteral("error"), tr("Enregistrement impossible : %1").arg(message));
    });

    connect(&m_importer, &MediaImporter::finished, this, [this](bool ok, const QString &message, const QString &) {
        emit notice(ok ? QStringLiteral("info") : QStringLiteral("error"), message);
    });

    if (m_library->isOpen()) {
        refreshServices();
        refreshSongs();
        refreshMedia();
        refreshPlaylists();
        refreshThemes();
        refreshTranslations();
    }
}

// --- Rapports à l'opérateur ---------------------------------------------------------

bool StudioController::report(bool ok, const QString &failure)
{
    if (!ok) {
        logError(kCategory, failure);
        emit notice(QStringLiteral("error"), failure);
    }
    return ok;
}

void StudioController::warn(const QString &text)
{
    logWarning(kCategory, text);
    emit notice(QStringLiteral("warning"), text);
}

// --- Listes ---------------------------------------------------------------------------

void StudioController::refreshServices()
{
    QVariantList rows;
    const QString current = currentServiceId();
    const auto services = m_library->services();
    for (const ServiceSummary &summary : services) {
        QVariantMap row;
        row.insert(QStringLiteral("serviceId"), summary.id);
        row.insert(QStringLiteral("name"), summary.name);
        row.insert(QStringLiteral("date"), summary.date.isValid() ? QLocale().toString(summary.date, QStringLiteral("d MMMM yyyy")) : QString());
        row.insert(QStringLiteral("status"), summary.status);
        row.insert(QStringLiteral("statusLabel"), serviceStatusLabel(summary.status));
        row.insert(QStringLiteral("itemCount"), summary.itemCount);
        row.insert(QStringLiteral("updated"), QLocale().toString(summary.updatedAt, QStringLiteral("d MMM, HH:mm")));
        row.insert(QStringLiteral("current"), summary.id == current);
        rows.append(row);
    }
    m_services.sync(rows);
}

void StudioController::refreshSongs()
{
    QVariantList rows;
    const auto songs = m_library->songs(m_songSearch);
    for (const Song &song : songs) {
        QVariantMap row;
        row.insert(QStringLiteral("songId"), song.id);
        row.insert(QStringLiteral("title"), song.title);
        row.insert(QStringLiteral("author"), song.author);
        row.insert(QStringLiteral("sectionCount"), int(song.sections.size()));
        row.insert(QStringLiteral("rights"), song.provenance.rightsStatus);
        row.insert(QStringLiteral("rightsLabel"), rightsStatusLabel(song.provenance.rightsStatus));
        rows.append(row);
    }
    m_songs.sync(rows);
}

void StudioController::refreshMedia()
{
    QVariantList rows;
    const auto assets = m_library->media(m_mediaSearch);
    const QStringList folders = m_library->mediaFolders();
    if (folders != m_mediaFolders) {
        m_mediaFolders = folders;
        emit mediaFoldersChanged();
    }
    for (const MediaAsset &asset : assets) {
        if (!m_mediaFolder.isEmpty() && asset.folder != m_mediaFolder)
            continue;
        QStringList info { mediaKindLabel(asset.kind) };
        if (asset.width > 0 && asset.height > 0)
            info << QStringLiteral("%1 × %2").arg(asset.width).arg(asset.height);
        if (!asset.videoCodec.isEmpty())
            info << asset.videoCodec;
        else if (!asset.audioCodec.isEmpty())
            info << asset.audioCodec;
        if (asset.durationMs > 0)
            info << formatDuration(asset.durationMs);

        const bool present = asset.exists();
        QVariantMap row;
        row.insert(QStringLiteral("mediaId"), asset.id);
        row.insert(QStringLiteral("name"), asset.name);
        row.insert(QStringLiteral("kind"), asset.kind);
        row.insert(QStringLiteral("kindLabel"), mediaKindLabel(asset.kind));
        row.insert(QStringLiteral("path"), asset.path);
        row.insert(QStringLiteral("source"), present ? QUrl::fromLocalFile(asset.path).toString() : QString());
        row.insert(QStringLiteral("missing"), !present);
        row.insert(QStringLiteral("info"), info.join(QStringLiteral(" · ")));
        row.insert(QStringLiteral("rightsLabel"), rightsStatusLabel(asset.provenance.rightsStatus));
        row.insert(QStringLiteral("managed"), asset.managed);
        row.insert(QStringLiteral("folder"), asset.folder);
        row.insert(QStringLiteral("durationMs"), asset.durationMs);
        // Vignette : la vraie image d'une vidéo (première image utile), l'image elle-même ; rien pour un son.
        const QString fileUrl = QUrl::fromLocalFile(asset.path).toString();
        row.insert(QStringLiteral("thumbnailUrl"), !present ? QString()
                       : (asset.kind == QLatin1String("video") ? QStringLiteral("image://poster/") + QString::fromUtf8(QUrl::toPercentEncoding(fileUrl))
                       : (asset.kind == QLatin1String("image") ? fileUrl : QString())));
        rows.append(row);
    }
    m_media.sync(rows);
}

void StudioController::setMediaFolder(const QString &folder)
{
    if (m_mediaFolder == folder)
        return;
    m_mediaFolder = folder;
    refreshMedia();
    emit searchChanged();
}

void StudioController::refreshPlaylists()
{
    QVariantList lists;
    const QList<Playlist> playlists = m_library->playlists();
    for (const Playlist &list : playlists) {
        QVariantList entries;
        qint64 total = 0;
        bool complete = true;
        for (const QString &mediaId : list.mediaIds) {
            const MediaAsset asset = m_library->mediaAsset(mediaId);
            const bool present = !asset.id.isEmpty() && asset.exists();
            complete = complete && present;
            total += asset.durationMs;
            entries.append(QVariantMap {
                { QStringLiteral("mediaId"), mediaId },
                { QStringLiteral("name"), asset.id.isEmpty() ? tr("Média retiré de la bibliothèque") : asset.name },
                { QStringLiteral("kind"), asset.kind },
                { QStringLiteral("durationMs"), asset.durationMs },
                { QStringLiteral("missing"), !present },
            });
        }
        lists.append(QVariantMap {
            { QStringLiteral("id"), list.id },
            { QStringLiteral("name"), list.name },
            { QStringLiteral("count"), int(list.mediaIds.size()) },
            { QStringLiteral("durationMs"), total },
            { QStringLiteral("durationText"), formatDuration(total) },
            { QStringLiteral("complete"), complete },
            { QStringLiteral("entries"), entries },
        });
    }
    m_playlists = lists;
    emit playlistsChanged();
}

void StudioController::refreshThemes()
{
    QVariantList rows;
    const auto themes = m_library->themes();
    for (const Theme &theme : themes) {
        QVariantMap row;
        row.insert(QStringLiteral("themeId"), theme.id);
        row.insert(QStringLiteral("name"), theme.name);
        row.insert(QStringLiteral("builtin"), theme.builtin);
        row.insert(QStringLiteral("preview"), themePreview(theme.id));
        rows.append(row);
    }
    m_themes.sync(rows);
}

void StudioController::refreshTranslations()
{
    QVariantList rows;
    const auto translations = m_library->translations();
    for (const BibleTranslation &translation : translations) {
        QVariantMap row;
        row.insert(QStringLiteral("translationId"), translation.id);
        row.insert(QStringLiteral("name"), translation.name);
        row.insert(QStringLiteral("abbreviation"), translation.abbreviation);
        row.insert(QStringLiteral("language"), translation.language);
        row.insert(QStringLiteral("verseCount"), translation.verseCount);
        row.insert(QStringLiteral("bookCount"), int(translation.books.size()));
        row.insert(QStringLiteral("rights"), translation.provenance.rightsStatus);
        row.insert(QStringLiteral("rightsLabel"), rightsStatusLabel(translation.provenance.rightsStatus));
        row.insert(QStringLiteral("source"), translation.provenance.source);
        row.insert(QStringLiteral("license"), translation.provenance.license);
        rows.append(row);
    }
    m_translations.sync(rows);
}

void StudioController::setSongSearch(const QString &text)
{
    if (m_songSearch == text)
        return;
    m_songSearch = text;
    refreshSongs();
    emit searchChanged();
}

void StudioController::setMediaSearch(const QString &text)
{
    if (m_mediaSearch == text)
        return;
    m_mediaSearch = text;
    refreshMedia();
    emit searchChanged();
}

// --- État du document ------------------------------------------------------------------

QString StudioController::currentServiceId() const
{
    return m_document->service().id;
}

QString StudioController::serviceThemeId() const
{
    return m_document->service().themeId;
}

bool StudioController::canUndo() const
{
    return m_document->canUndo();
}

bool StudioController::canRedo() const
{
    return m_document->canRedo();
}

QString StudioController::undoText() const
{
    return m_document->undoText();
}

QString StudioController::redoText() const
{
    return m_document->redoText();
}

QString StudioController::libraryPath() const
{
    return m_library->directory();
}

bool StudioController::undo()
{
    return m_document->undo();
}

bool StudioController::redo()
{
    return m_document->redo();
}

// --- Services -----------------------------------------------------------------------------

void StudioController::reopenLastService()
{
    const QString id = m_library->setting(kLastService);
    if (!id.isEmpty() && m_library->hasService(id))
        m_document->open(id);
}

bool StudioController::newService(const QString &name)
{
    if (!report(m_document->create(name), tr("Création du service impossible : %1").arg(m_document->lastError())))
        return false;
    m_library->setSetting(kLastService, m_document->service().id);
    return true;
}

bool StudioController::openService(const QString &serviceId)
{
    if (serviceId == currentServiceId())
        return true;
    if (!report(m_document->open(serviceId), tr("Ouverture du service impossible : %1").arg(m_document->lastError())))
        return false;
    m_library->setSetting(kLastService, serviceId);
    return true;
}

bool StudioController::saveServiceAs(const QString &name)
{
    if (!report(m_document->saveAs(name), tr("Enregistrement sous un autre nom impossible : %1").arg(m_document->lastError())))
        return false;
    m_library->setSetting(kLastService, m_document->service().id);
    return true;
}

bool StudioController::renameService(const QString &name)
{
    return report(m_document->setName(name), tr("Renommage impossible : %1").arg(m_document->lastError()));
}

bool StudioController::deleteService(const QString &serviceId)
{
    if (serviceId == currentServiceId())
        m_document->close();
    const bool ok = m_library->deleteService(serviceId);
    if (ok)
        logWarning(kCategory, tr("Service supprimé de la bibliothèque."));
    return report(ok, tr("Suppression du service impossible : %1").arg(m_library->lastError()));
}

bool StudioController::setServiceTheme(const QString &themeId)
{
    return report(m_document->setThemeId(themeId), m_document->lastError());
}

bool StudioController::setServiceStatus(const QString &status)
{
    return report(m_document->setStatus(status), m_document->lastError());
}

QVariantMap StudioController::exportService(const QUrl &target)
{
    QVariantMap answer;
    QString path = pathFromUrl(target);
    if (!path.endsWith(QLatin1String(".lyne-show"), Qt::CaseInsensitive))
        path += QStringLiteral(".lyne-show");

    const ShowPackage::ExportResult result = ShowPackage::exportShow(*m_library, m_document->service(), path);
    QString message;
    if (result.ok) {
        message = tr("Service exporté : %1 (%n média(s), %2 Mo).", nullptr, result.mediaCount)
                      .arg(QFileInfo(path).fileName())
                      .arg(result.bytes / (1024.0 * 1024.0), 0, 'f', 1);
        if (!result.warnings.isEmpty())
            message += QLatin1Char(' ') + result.warnings.join(QLatin1Char(' '));
        logInfo(kCategory, message);
        emit notice(result.warnings.isEmpty() ? QStringLiteral("info") : QStringLiteral("warning"), message);
    } else {
        message = tr("Export impossible : %1").arg(result.error);
        report(false, message);
    }
    answer.insert(QStringLiteral("ok"), result.ok);
    answer.insert(QStringLiteral("message"), message);
    answer.insert(QStringLiteral("path"), path);
    return answer;
}

QVariantMap StudioController::importShow(const QUrl &source)
{
    QVariantMap answer;
    const ShowPackage::ImportResult result = ShowPackage::importShow(*m_library, pathFromUrl(source));
    QString message;
    if (result.ok) {
        message = tr("Service importé : « %1 » (%2 média(s) ajouté(s), %3 déjà présent(s)).")
                      .arg(result.serviceName)
                      .arg(result.mediaAdded)
                      .arg(result.mediaReused);
        if (!result.warnings.isEmpty())
            message += QLatin1Char(' ') + result.warnings.join(QLatin1Char(' '));
        logInfo(kCategory, message);
        emit notice(result.warnings.isEmpty() ? QStringLiteral("info") : QStringLiteral("warning"), message);
        openService(result.serviceId);
    } else {
        message = tr("Import impossible : %1").arg(result.error);
        report(false, message);
    }
    answer.insert(QStringLiteral("ok"), result.ok);
    answer.insert(QStringLiteral("message"), message);
    answer.insert(QStringLiteral("serviceId"), result.serviceId);
    return answer;
}

QVariantMap StudioController::backupLibrary(const QUrl &target)
{
    QString path = pathFromUrl(target);
    if (!path.endsWith(QLatin1String(".sqlite"), Qt::CaseInsensitive))
        path += QStringLiteral(".sqlite");

    const bool ok = m_library->database().backupTo(path);
    const QString message = ok
        ? tr("Base sauvegardée : %1 (%2 Mo). Elle contient services, chants, Bible, thèmes et réglages ; "
             "les fichiers médias n'y sont pas — exportez un service en .lyne-show pour les emporter.")
              .arg(QFileInfo(path).fileName())
              .arg(QFileInfo(path).size() / (1024.0 * 1024.0), 0, 'f', 1)
        : tr("Sauvegarde impossible : %1").arg(m_library->database().lastError());
    if (ok)
        logInfo(kCategory, message);
    else
        logError(kCategory, message);
    emit notice(ok ? QStringLiteral("info") : QStringLiteral("error"), message);
    return { { QStringLiteral("ok"), ok }, { QStringLiteral("message"), message }, { QStringLiteral("path"), path } };
}

// --- Déroulé -------------------------------------------------------------------------------

int StudioController::insertPosition() const
{
    const int selected = m_live->selectedItem();
    return selected >= 0 ? selected + 1 : -1;
}

int StudioController::addItemAndSelect(const ServiceItem &item)
{
    if (!m_document->isOpen()) {
        report(false, tr("Ouvrez ou créez d'abord un service."));
        return -1;
    }
    const int index = m_document->addItem(item, insertPosition());
    if (index < 0) {
        report(false, tr("Ajout au déroulé impossible : %1").arg(m_document->lastError()));
        return -1;
    }
    m_live->selectItem(index);
    return index;
}

int StudioController::addSong(const QString &songId)
{
    const Song song = m_library->song(songId);
    if (song.id.isEmpty()) {
        report(false, tr("Chant introuvable dans la bibliothèque."));
        return -1;
    }
    if (song.sections.isEmpty())
        warn(tr("« %1 » n'a aucune parole : l'élément est ajouté sans diapositive.").arg(song.title));
    return addItemAndSelect(SlideBuilder::songItem(song));
}

QVariantMap StudioController::lookupScripture(const QString &translationId, const QString &referenceText) const
{
    QVariantMap result;
    result.insert(QStringLiteral("ok"), false);

    const BibleTranslation translation = m_library->translation(translationId);
    if (translation.id.isEmpty()) {
        result.insert(QStringLiteral("error"), tr("Importez d'abord une traduction biblique que votre organisation a le droit d'utiliser."));
        return result;
    }
    const BibleReferenceParse parsed = parseBibleReference(referenceText);
    if (!parsed.error.isEmpty()) {
        result.insert(QStringLiteral("error"), parsed.error);
        return result;
    }

    const BibleReference &reference = parsed.reference;
    const QList<BibleVerse> verses = reference.wholeChapter()
        ? m_library->verses(translationId, reference.book, reference.chapter, 1, 9999)
        : m_library->verses(translationId, reference.book, reference.chapter, reference.verseFrom, reference.verseTo);
    if (verses.isEmpty()) {
        result.insert(QStringLiteral("error"),
                      tr("« %1 » ne figure pas dans la traduction %2.")
                          .arg(formatBibleReference(reference, &translation), translation.abbreviation));
        return result;
    }

    BibleReference shown = reference;
    if (!reference.wholeChapter()) {
        shown.verseFrom = verses.constFirst().verse;
        shown.verseTo = verses.constLast().verse;
    }
    QVariantList verseList;
    for (const BibleVerse &verse : verses)
        verseList.append(QVariantMap { { QStringLiteral("verse"), verse.verse }, { QStringLiteral("text"), verse.text } });

    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("title"), formatBibleReference(shown, &translation));
    result.insert(QStringLiteral("abbreviation"), translation.abbreviation);
    result.insert(QStringLiteral("verses"), verseList);
    return result;
}

int StudioController::addScripture(const QString &translationId, const QString &referenceText)
{
    const BibleTranslation translation = m_library->translation(translationId);
    // Références étendues comprises : plages à cheval sur des chapitres, listes, noms anglais, saisie rapide.
    const BiblePassageParse parsed = parseBiblePassage(referenceText);
    if (translation.id.isEmpty() || !parsed.error.isEmpty()) {
        report(false, translation.id.isEmpty() ? tr("Aucune traduction biblique sélectionnée.") : parsed.error);
        return -1;
    }
    if (parsed.passage.bookOnly()) {
        report(false, tr("Indiquez un chapitre ou des versets : « %1 3:16 », par exemple.").arg(bibleBookName(parsed.passage.book, &translation)));
        return -1;
    }
    const QList<BibleVerse> verses = BibleDesk::versesOf(m_library, translationId, parsed.passage);
    if (verses.isEmpty()) {
        report(false, tr("« %1 » ne figure pas dans la traduction %2.")
                          .arg(formatBiblePassage(parsed.passage, &translation), translation.abbreviation));
        return -1;
    }
    const SlideBuilder::Options layout = SlideBuilder::Options::fromJson(m_library->settingObject(QStringLiteral("bible.layout")));
    return addItemAndSelect(buildScripture(translation, parsed.passage, verses, layout));
}

namespace {

// Empreinte du texte des diapositives : différente dès qu'on en a retouché une à la main.
QString slidesDigest(const QList<Slide> &slides)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const Slide &slide : slides) {
        for (const QJsonValue &value : slide.content.value(QStringLiteral("objects")).toArray()) {
            const QJsonObject object = value.toObject();
            hash.addData(object.value(QStringLiteral("role")).toString().toUtf8());
            hash.addData(QByteArrayView("\x1f"));
            hash.addData(object.value(QStringLiteral("text")).toString().toUtf8());
            hash.addData(QByteArrayView("\x1e"));
        }
        hash.addData(QByteArrayView("\x1d"));
    }
    return QString::fromLatin1(hash.result().toHex().left(16));
}

}  // namespace

ServiceItem StudioController::buildScripture(const BibleTranslation &translation, const BiblePassage &passage,
                                             const QList<BibleVerse> &verses, const SlideBuilder::Options &options) const
{
    ServiceItem probe;
    probe.kind = QStringLiteral("bible");
    probe.themeId = options.themeId;
    SlideBuilder::Options measured = options;
    measured.fits = TextFit::scriptureFitter(m_live->themeStyleFor(probe), options);
    ServiceItem item = SlideBuilder::scriptureItem(translation, passage, verses, measured);
    item.themeId = options.themeId;
    item.payload.insert(QStringLiteral("translationName"), translation.name);
    item.payload.insert(QStringLiteral("source"), translation.provenance.source);
    item.payload.insert(QStringLiteral("license"), translation.provenance.license);
    item.payload.insert(QStringLiteral("slidesDigest"), slidesDigest(item.slides));
    item.payload.insert(QStringLiteral("generatedTitle"), item.title);
    return item;
}

bool StudioController::reflowScripture(ServiceItem *item, QString *error) const
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };
    if (item->kind != QLatin1String("bible"))
        return fail(tr("Cet élément n'est pas un passage biblique."));
    const QJsonObject payload = item->payload;
    if (payload.value(QStringLiteral("slidesDigest")).toString() != slidesDigest(item->slides))
        return fail(tr("Les diapositives de ce passage ont été retouchées à la main : elles ne sont pas remises en page. "
                       "Reprenez le passage dans l'espace Bible pour le refaire."));
    const BibleTranslation translation = m_library->translation(payload.value(QStringLiteral("translationId")).toString());
    if (translation.id.isEmpty())
        return fail(tr("La traduction de ce passage n'est plus installée sur ce poste."));
    const BiblePassageParse parsed = parseBiblePassage(payload.value(QStringLiteral("reference")).toString());
    const QList<BibleVerse> verses = parsed.error.isEmpty() ? BibleDesk::versesOf(m_library, translation.id, parsed.passage)
                                                            : QList<BibleVerse>();
    if (verses.isEmpty())
        return fail(tr("Le passage « %1 » est introuvable dans la traduction %2.")
                        .arg(payload.value(QStringLiteral("reference")).toString(), translation.abbreviation));
    SlideBuilder::Options options = SlideBuilder::Options::fromJson(payload.value(QStringLiteral("layout")).toObject());
    options.themeId = item->themeId;
    const ServiceItem rebuilt = buildScripture(translation, parsed.passage, verses, options);
    // Le titre, les notes et le reste de l'élément sont gardés ; seules les diapositives et leur empreinte changent.
    item->slides = rebuilt.slides;
    QJsonObject layout = payload.value(QStringLiteral("layout")).toObject();
    layout.insert(QStringLiteral("themeId"), item->themeId);
    item->payload.insert(QStringLiteral("layout"), layout);
    item->payload.insert(QStringLiteral("slidesDigest"), rebuilt.payload.value(QStringLiteral("slidesDigest")));
    return true;
}

// --- Séquences de montage ------------------------------------------------------------------------------------------

namespace {

Sequence sequenceOfItem(const ServiceItem &item)
{
    if (item.kind != QLatin1String("sequence") || item.slides.isEmpty())
        return {};
    return Sequence::fromJson(item.slides.constFirst().content.value(QStringLiteral("sequence")).toObject());
}

QVariantMap outcome(bool ok, const QString &message, const QString &id = {})
{
    return { { QStringLiteral("ok"), ok }, { QStringLiteral("message"), message }, { QStringLiteral("id"), id } };
}

}  // namespace

int StudioController::addSequence(const QString &title)
{
    return addItemAndSelect(SlideBuilder::sequenceItem(title));
}

QVariantMap StudioController::sequenceOf(int index) const
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size() || items.at(index).kind != QLatin1String("sequence"))
        return {};
    const Sequence sequence = sequenceOfItem(items.at(index));
    QVariantMap media;
    for (const SequenceTrack &track : sequence.tracks) {
        for (const SequenceClip &clip : track.clips) {
            if (!clip.isMedia() || media.contains(clip.mediaId))
                continue;
            const MediaAsset asset = m_library->mediaAsset(clip.mediaId);
            media.insert(clip.mediaId, QVariantMap {
                { QStringLiteral("name"), asset.name.isEmpty() ? tr("Média introuvable") : asset.name },
                { QStringLiteral("kind"), asset.kind },
                { QStringLiteral("durationMs"), asset.durationMs },
                { QStringLiteral("source"), asset.id.isEmpty() ? QString() : QUrl::fromLocalFile(asset.path).toString() },
                { QStringLiteral("missing"), asset.id.isEmpty() || !asset.exists() },
            });
        }
    }
    QVariantMap result = sequence.toJson().toVariantMap();
    result.insert(QStringLiteral("duration"), sequence.duration());
    result.insert(QStringLiteral("media"), media);
    QVariantList kinds;
    for (const QString &kind : SequenceOps::trackKinds())
        kinds.append(QVariantMap { { QStringLiteral("kind"), kind }, { QStringLiteral("label"), SequenceOps::trackKindLabel(kind) } });
    result.insert(QStringLiteral("trackKinds"), kinds);
    return result;
}

qint64 StudioController::snapSequenceTime(int index, qint64 t, qint64 threshold, qint64 playhead, const QString &ignoreClip) const
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size())
        return t;
    return SequenceOps::snap(sequenceOfItem(items.at(index)), t, threshold, playhead, ignoreClip);
}

QVariantMap StudioController::editSequence(int index, const QString &operation, const QVariantMap &arguments)
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size() || items.at(index).kind != QLatin1String("sequence"))
        return outcome(false, tr("Cet élément n'est pas une séquence."));
    ServiceItem item = items.at(index);
    Sequence sequence = sequenceOfItem(item);
    const auto text = [&](const char *key) { return arguments.value(QLatin1String(key)).toString(); };
    const auto number = [&](const char *key) { return arguments.value(QLatin1String(key)).toLongLong(); };
    QString error;
    QString id;
    bool ok = false;
    QString description;

    if (operation == QLatin1String("addTrack")) {
        id = SequenceOps::addTrack(sequence, text("kind"), &error);
        ok = !id.isEmpty();
        description = tr("Ajouter une piste");
    } else if (operation == QLatin1String("removeTrack")) {
        ok = SequenceOps::removeTrack(sequence, text("trackId"), &error);
        description = tr("Supprimer une piste");
    } else if (operation == QLatin1String("moveTrack")) {
        ok = SequenceOps::moveTrack(sequence, text("trackId"), int(number("delta")), &error);
        description = tr("Déplacer une piste");
    } else if (operation == QLatin1String("setTrack")) {
        ok = SequenceOps::setTrackFlag(sequence, text("trackId"), text("flag"), arguments.value(QStringLiteral("on")).toBool(), &error);
        description = tr("Régler une piste");
    } else if (operation == QLatin1String("renameTrack")) {
        ok = SequenceOps::renameTrack(sequence, text("trackId"), text("name"), &error);
        description = tr("Renommer une piste");
    } else if (operation == QLatin1String("addMedia")) {
        const MediaAsset asset = m_library->mediaAsset(text("mediaId"));
        const SequenceTrack *track = sequence.track(text("trackId"));
        if (asset.id.isEmpty()) {
            error = tr("Média introuvable dans la bibliothèque.");
        } else if (!track) {
            error = tr("Piste introuvable.");
        } else {
            SequenceClip clip;
            clip.kind = track->kind == QLatin1String("audio") ? QStringLiteral("audio") : asset.kind;
            clip.mediaId = asset.id;
            clip.start = number("start");
            clip.duration = (clip.kind == QLatin1String("image") || asset.durationMs <= 0) ? 5000 : asset.durationMs;
            id = SequenceOps::addClip(sequence, track->id, clip, &error);
            ok = !id.isEmpty();
        }
        description = tr("Ajouter « %1 » à la séquence").arg(asset.name);
    } else if (operation == QLatin1String("addText")) {
        const SequenceTrack *track = sequence.track(text("trackId"));
        SequenceClip clip;
        clip.kind = track ? track->kind : QStringLiteral("text");
        clip.text = text("text").isEmpty() ? tr("Nouveau texte") : text("text");
        clip.start = number("start");
        clip.duration = arguments.contains(QStringLiteral("duration")) ? number("duration") : 4000;
        id = SequenceOps::addClip(sequence, text("trackId"), clip, &error);
        ok = !id.isEmpty();
        description = tr("Ajouter un texte à la séquence");
    } else if (operation == QLatin1String("addTextsFromItem")) {
        // Les diapositives d'un chant, d'un passage… deviennent des textes à la suite (sous-titres).
        const int source = int(number("sourceItem"));
        const qint64 each = arguments.contains(QStringLiteral("duration")) ? number("duration") : 5000;
        if (source < 0 || source >= items.size() || source == index) {
            error = tr("Choisissez un autre élément du déroulé.");
        } else {
            qint64 at = number("start");
            int added = 0;
            for (int slide = 0; slide < items.at(source).slides.size(); ++slide) {
                const QString words = m_live->resolvedSlide(source, slide).value(QStringLiteral("plainText")).toString().trimmed();
                if (words.isEmpty())
                    continue;
                const SequenceTrack *track = sequence.track(text("trackId"));
                SequenceClip clip;
                clip.kind = track ? track->kind : QStringLiteral("text");
                clip.text = words;
                clip.start = at;
                clip.duration = each;
                const QString clipId = SequenceOps::addClip(sequence, text("trackId"), clip, &error);
                if (clipId.isEmpty())
                    break;
                at = sequence.clip(clipId)->end();
                ++added;
                if (id.isEmpty())
                    id = clipId;
            }
            ok = added > 0 && error.isEmpty();
            if (added == 0 && error.isEmpty())
                error = tr("Cet élément n'a pas de texte à reprendre.");
        }
        description = tr("Reprendre les textes de « %1 »").arg(source >= 0 && source < items.size() ? items.at(source).title : QString());
    } else if (operation == QLatin1String("moveClip")) {
        ok = SequenceOps::moveClip(sequence, text("clipId"), number("start"), text("trackId"), &error);
        description = tr("Déplacer un clip");
    } else if (operation == QLatin1String("trimClip")) {
        const SequenceClip *clip = sequence.clip(text("clipId"));
        const qint64 mediaDuration = clip && clip->isTimed() ? m_library->mediaAsset(clip->mediaId).durationMs : 0;
        ok = SequenceOps::trimClip(sequence, text("clipId"), text("edge"), number("time"), mediaDuration, &error);
        description = tr("Raccourcir ou prolonger un clip");
    } else if (operation == QLatin1String("splitClip")) {
        id = SequenceOps::splitClip(sequence, text("clipId"), number("at"), &error);
        ok = !id.isEmpty();
        description = tr("Couper un clip");
    } else if (operation == QLatin1String("duplicateClip")) {
        id = SequenceOps::duplicateClip(sequence, text("clipId"), &error);
        ok = !id.isEmpty();
        description = tr("Dupliquer un clip");
    } else if (operation == QLatin1String("removeClip")) {
        ok = SequenceOps::removeClip(sequence, text("clipId"), &error);
        description = tr("Supprimer un clip");
    } else if (operation == QLatin1String("setClip")) {
        ok = SequenceOps::setClipValue(sequence, text("clipId"), text("field"), arguments.value(QStringLiteral("value")), &error);
        description = tr("Régler un clip");
    } else if (operation == QLatin1String("setKeyframe")) {
        ok = SequenceOps::setKeyframe(sequence, text("clipId"), text("property"), number("t"),
                                      arguments.value(QStringLiteral("value")).toDouble(), &error);
        description = tr("Poser une image clé");
    } else if (operation == QLatin1String("removeKeyframe")) {
        ok = SequenceOps::removeKeyframe(sequence, text("clipId"), text("property"), number("t"), &error);
        description = tr("Retirer une image clé");
    } else if (operation == QLatin1String("addMarker")) {
        id = SequenceOps::addMarker(sequence, number("t"), text("label"));
        ok = true;
        description = tr("Poser un repère");
    } else if (operation == QLatin1String("removeMarker")) {
        ok = SequenceOps::removeMarker(sequence, text("markerId"), &error);
        description = tr("Retirer un repère");
    } else if (operation == QLatin1String("setSequence")) {
        const QString field = text("field");
        if (field == QLatin1String("loop")) {
            sequence.loop = arguments.value(QStringLiteral("value")).toBool();
            ok = true;
        } else if (field == QLatin1String("endAction")) {
            const QString value = arguments.value(QStringLiteral("value")).toString();
            ok = value == QLatin1String("hold") || value == QLatin1String("black") || value == QLatin1String("next");
            if (ok)
                sequence.endAction = value;
            else
                error = tr("Règle de fin inconnue : %1.").arg(value);
        } else {
            error = tr("Réglage de séquence inconnu : %1.").arg(field);
        }
        description = tr("Régler la séquence");
    } else {
        error = tr("Opération de montage inconnue : %1.").arg(operation);
    }

    if (!ok)
        return outcome(false, error);
    item.slides[0].content.insert(QStringLiteral("sequence"), sequence.toJson());
    if (!m_document->updateItem(index, item, description))
        return outcome(false, m_document->lastError());
    return outcome(true, description, id);
}

bool StudioController::replaceItem(int index, const ServiceItem &item, const QString &description)
{
    return m_document->updateItem(index, item, description);
}

QString StudioController::lastDocumentError() const
{
    return m_document->lastError();
}

bool StudioController::reflowItem(int index)
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size())
        return report(false, tr("Élément introuvable dans le déroulé."));
    ServiceItem item = items.at(index);
    QString error;
    if (!reflowScripture(&item, &error))
        return report(false, error);
    if (!m_document->updateItem(index, item, tr("Remettre en page « %1 »").arg(item.title)))
        return report(false, m_document->lastError());
    emit notice(QStringLiteral("info"), tr("« %1 » remis en page pour son thème : %n diapositive(s).", "", int(item.slides.size())).arg(item.title));
    return true;
}

// --- Titres animés ------------------------------------------------------------------------------------

QVariantList StudioController::titleTemplates() const
{
    QVariantList list;
    for (const TitleTemplate &model : lyne::titleTemplates()) {
        QVariantList fields;
        for (const TitleField &field : model.fields) {
            fields.append(QVariantMap { { QStringLiteral("key"), field.key }, { QStringLiteral("label"), field.label },
                                        { QStringLiteral("sample"), field.sample }, { QStringLiteral("multiline"), field.multiline } });
        }
        list.append(QVariantMap {
            { QStringLiteral("templateId"), model.id },
            { QStringLiteral("name"), model.name },
            { QStringLiteral("category"), model.category },
            { QStringLiteral("categoryLabel"), titleCategoryLabel(model.category) },
            { QStringLiteral("description"), model.description },
            { QStringLiteral("fields"), fields },
        });
    }
    return list;
}

QVariantMap StudioController::titlePreview(const QString &templateId, const QVariantMap &values) const
{
    const ServiceItem item = buildTitleItem(templateId, values, true);
    const QVariantList slides = item.slides.isEmpty() ? QVariantList() : m_live->previewSlides(item);
    return slides.isEmpty() ? QVariantMap() : slides.constFirst().toMap().value(QStringLiteral("slide")).toMap();
}

int StudioController::addTitle(const QString &templateId, const QVariantMap &values)
{
    if (!titleTemplate(templateId)) {
        report(false, tr("Modèle de titre inconnu."));
        return -1;
    }
    const ServiceItem item = buildTitleItem(templateId, values, false);
    if (item.slides.isEmpty()) {
        report(false, tr("Ce titre est vide : remplissez au moins un champ."));
        return -1;
    }
    return addItemAndSelect(item);
}

QVariantList StudioController::motionChoices(bool out) const
{
    static const QHash<QString, QString> labels {
        { QStringLiteral("none"), tr("Aucune") },           { QStringLiteral("fade"), tr("Fondu") },
        { QStringLiteral("rise"), tr("Montée") },           { QStringLiteral("sink"), tr("Descente") },
        { QStringLiteral("slide-left"), tr("Glissement depuis la droite") }, { QStringLiteral("slide-right"), tr("Glissement depuis la gauche") },
        { QStringLiteral("zoom"), tr("Zoom") },             { QStringLiteral("mask"), tr("Apparition masquée") },
        { QStringLiteral("words"), tr("Mot à mot") },       { QStringLiteral("lines"), tr("Ligne à ligne") },
    };
    QVariantList list;
    for (const QString &key : out ? SlideResolver::motionOutTypes() : SlideResolver::motionInTypes())
        list.append(QVariantMap { { QStringLiteral("key"), key }, { QStringLiteral("label"), labels.value(key, key) } });
    return list;
}

int StudioController::addAnnouncement(const QString &title, const QString &body)
{
    if (title.trimmed().isEmpty() && body.trimmed().isEmpty()) {
        report(false, tr("Une annonce a besoin d'un titre ou d'un texte."));
        return -1;
    }
    return addItemAndSelect(SlideBuilder::announcementItem(title.trimmed(), body.trimmed()));
}

int StudioController::addMedia(const QString &mediaId)
{
    const MediaAsset asset = m_library->mediaAsset(mediaId);
    if (asset.id.isEmpty()) {
        report(false, tr("Média introuvable dans la bibliothèque."));
        return -1;
    }
    if (!asset.exists())
        warn(tr("Le fichier de « %1 » est introuvable : l'élément est ajouté, mais il faudra relier le média avant le direct.").arg(asset.name));
    return addItemAndSelect(SlideBuilder::mediaItem(asset));
}

int StudioController::addCountdown(int seconds, const QString &caption)
{
    if (seconds <= 0) {
        report(false, tr("La durée du compte à rebours doit être supérieure à zéro."));
        return -1;
    }
    return addItemAndSelect(SlideBuilder::countdownItem(seconds, caption.trimmed()));
}

int StudioController::addSection(const QString &title)
{
    return addItemAndSelect(SlideBuilder::sectionItem(title.trimmed()));
}

int StudioController::addFreeItem(const QString &title)
{
    return addItemAndSelect(SlideBuilder::freeItem(title.trimmed()));
}

bool StudioController::removeItem(int index)
{
    return report(m_document->removeItem(index), m_document->lastError());
}

int StudioController::duplicateItem(int index)
{
    const int copy = m_document->duplicateItem(index);
    if (copy >= 0)
        m_live->selectItem(copy);
    else
        report(false, m_document->lastError());
    return copy;
}

bool StudioController::moveItem(int from, int to)
{
    return report(m_document->moveItem(from, to), m_document->lastError());
}

bool StudioController::setItemHidden(int index, bool hidden)
{
    return report(m_document->setItemHidden(index, hidden), m_document->lastError());
}

bool StudioController::setItemField(int index, const QString &field, const QVariant &value)
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size())
        return report(false, tr("Élément introuvable dans le déroulé."));

    ServiceItem item = items.at(index);
    if (field == QLatin1String("title")) {
        if (value.toString().trimmed().isEmpty())
            return report(false, tr("Le titre d'un élément ne peut pas être vide."));
        item.title = value.toString().trimmed();
    } else if (field == QLatin1String("notes")) {
        item.notes = value.toString();
    } else if (field == QLatin1String("themeId")) {
        item.themeId = value.toString();
        // Un passage biblique se redécoupe pour la taille de texte de son nouveau thème, dans la même étape ;
        // s'il a été retouché à la main, il garde ses diapositives et l'inspecteur dit s'il déborde.
        if (item.kind == QLatin1String("bible"))
            reflowScripture(&item);
    } else if (field == QLatin1String("durationSec")) {
        item.durationSec = qMax(0, value.toInt());
    } else if (field == QLatin1String("autoplay") || field == QLatin1String("loop")) {
        item.payload.insert(field, value.toBool());
    } else if (field == QLatin1String("seconds") && item.kind == QLatin1String("countdown")) {
        // La durée d'un compte à rebours vit dans son objet d'horloge.
        const int seconds = qMax(1, value.toInt());
        item.payload.insert(QStringLiteral("seconds"), seconds);
        item.durationSec = seconds;
        for (Slide &slide : item.slides) {
            QJsonArray objects = slide.content.value(QStringLiteral("objects")).toArray();
            for (int i = 0; i < objects.size(); ++i) {
                QJsonObject object = objects.at(i).toObject();
                if (object.value(QStringLiteral("type")).toString() == QLatin1String("countdown")) {
                    object.insert(QStringLiteral("seconds"), seconds);
                    objects.replace(i, object);
                }
            }
            slide.content.insert(QStringLiteral("objects"), objects);
        }
    } else {
        return report(false, tr("Propriété inconnue : %1").arg(field));
    }
    return report(m_document->updateItem(index, item), m_document->lastError());
}

QVariantMap StudioController::itemInfo(int index) const
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size())
        return {};
    const ServiceItem &item = items.at(index);

    QVariantMap info;
    info.insert(QStringLiteral("itemId"), item.id);
    info.insert(QStringLiteral("kind"), item.kind);
    info.insert(QStringLiteral("kindLabel"), itemKindLabel(item.kind));
    info.insert(QStringLiteral("title"), item.title);
    info.insert(QStringLiteral("notes"), item.notes);
    info.insert(QStringLiteral("themeId"), item.themeId);
    info.insert(QStringLiteral("hidden"), item.hidden);
    info.insert(QStringLiteral("durationSec"), item.durationSec);
    info.insert(QStringLiteral("slideCount"), int(item.slides.size()));
    info.insert(QStringLiteral("autoplay"), item.payload.value(QStringLiteral("autoplay")).toBool(true));
    info.insert(QStringLiteral("loop"), item.payload.value(QStringLiteral("loop")).toBool(false));
    info.insert(QStringLiteral("seconds"), item.payload.value(QStringLiteral("seconds")).toInt());
    info.insert(QStringLiteral("mediaKind"), item.payload.value(QStringLiteral("mediaKind")).toString());
    const QString rights = item.payload.value(QStringLiteral("rightsStatus")).toString();
    info.insert(QStringLiteral("rightsLabel"), rights.isEmpty() ? QString() : rightsStatusLabel(rights));
    if (item.kind == QLatin1String("bible")) {
        // Ce que le passage garde : traduction, référence, provenance ; et s'il tient dans son thème actuel.
        const QJsonObject &payload = item.payload;
        for (const char *key : { "translationId", "translationName", "abbreviation", "reference", "source", "license" })
            info.insert(QLatin1String(key), payload.value(QLatin1String(key)).toString());
        info.insert(QStringLiteral("rights"), rights);
        info.insert(QStringLiteral("translationInstalled"), !m_library->translation(payload.value(QStringLiteral("translationId")).toString()).id.isEmpty());
        info.insert(QStringLiteral("intact"), payload.value(QStringLiteral("slidesDigest")).toString() == slidesDigest(item.slides));
        info.insert(QStringLiteral("overflowing"), TextFit::overflowingSlides(item.slides, m_live->themeStyleFor(item)));
    }
    return info;
}

// --- Diapositives ----------------------------------------------------------------------------

bool StudioController::validSlide(int item, int slide) const
{
    const auto &items = m_document->service().items;
    return item >= 0 && item < items.size() && slide >= 0 && slide < items.at(item).slides.size();
}

int StudioController::addSlide(int item)
{
    const int selected = m_live->selectedItem() == item ? m_live->selectedSlide() : -1;
    const int index = m_document->addSlide(item, SlideBuilder::textSlide(tr("Nouveau texte")), selected < 0 ? -1 : selected + 1);
    if (index < 0)
        report(false, m_document->lastError());
    else
        m_live->selectSlide(item, index);
    return index;
}

bool StudioController::removeSlide(int item, int slide)
{
    return report(m_document->removeSlide(item, slide), m_document->lastError());
}

int StudioController::duplicateSlide(int item, int slide)
{
    const int copy = m_document->duplicateSlide(item, slide);
    if (copy < 0)
        report(false, m_document->lastError());
    else
        m_live->selectSlide(item, copy);
    return copy;
}

bool StudioController::moveSlide(int item, int from, int to)
{
    return report(m_document->moveSlide(item, from, to), m_document->lastError());
}

bool StudioController::setSlideField(int item, int slide, const QString &field, const QVariant &value)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    Slide updated = m_document->service().items.at(item).slides.at(slide);
    if (field == QLatin1String("label"))
        updated.label = value.toString().trimmed();
    else if (field == QLatin1String("notes"))
        updated.notes = value.toString();
    else if (field == QLatin1String("transition"))
        updated.content.insert(QStringLiteral("transition"), QJsonObject::fromVariantMap(value.toMap()));
    else
        return report(false, tr("Propriété inconnue : %1").arg(field));
    return report(m_document->updateSlide(item, slide, updated), m_document->lastError());
}

QVariantMap StudioController::slideInfo(int item, int slide) const
{
    if (!validSlide(item, slide))
        return {};
    const Slide &stored = m_document->service().items.at(item).slides.at(slide);
    const QVariantMap resolved = m_live->resolvedSlide(item, slide);
    const QJsonArray rawObjects = stored.content.value(QStringLiteral("objects")).toArray();
    const QVariantList resolvedObjects = resolved.value(QStringLiteral("objects")).toList();

    // Chaque objet : ses valeurs effectives, plus la liste de ce qui a été
    // réglé à la main (le reste vient du thème).
    QVariantList objects;
    for (int i = 0; i < resolvedObjects.size() && i < rawObjects.size(); ++i) {
        QVariantMap object = resolvedObjects.at(i).toMap();
        const QJsonObject raw = rawObjects.at(i).toObject();
        QStringList explicitKeys = raw.keys();
        object.insert(QStringLiteral("explicit"), explicitKeys);
        // Les morceaux d'un texte mis en forme en partie : l'éditeur de l'inspecteur les montre.
        if (raw.contains(QStringLiteral("runs")))
            object.insert(QStringLiteral("runs"), raw.value(QStringLiteral("runs")).toArray().toVariantList());
        objects.append(object);
    }

    QVariantMap info;
    info.insert(QStringLiteral("slideId"), stored.id);
    info.insert(QStringLiteral("label"), stored.label);
    info.insert(QStringLiteral("notes"), stored.notes);
    info.insert(QStringLiteral("layout"), resolved.value(QStringLiteral("layout")));
    info.insert(QStringLiteral("objects"), objects);
    info.insert(QStringLiteral("backgroundType"),
                stored.content.value(QStringLiteral("background")).toObject().value(QStringLiteral("type")).toString(QStringLiteral("theme")));
    info.insert(QStringLiteral("background"), resolved.value(QStringLiteral("background")));
    info.insert(QStringLiteral("missingMedia"), resolved.value(QStringLiteral("missingMedia")));
    info.insert(QStringLiteral("transition"), resolved.value(QStringLiteral("transition")));
    info.insert(QStringLiteral("motionMs"), resolved.value(QStringLiteral("motionMs")));
    return info;
}

QJsonArray StudioController::objectsOf(int item, int slide) const
{
    return m_document->service().items.at(item).slides.at(slide).content.value(QStringLiteral("objects")).toArray();
}

bool StudioController::storeObjects(int item, int slide, const QJsonArray &objects, const QString &description)
{
    Slide updated = m_document->service().items.at(item).slides.at(slide);
    updated.content.insert(QStringLiteral("objects"), objects);
    return report(m_document->updateSlide(item, slide, updated, description), m_document->lastError());
}

QString StudioController::addObject(int item, int slide, const QString &type, const QString &mediaId)
{
    if (!validSlide(item, slide)) {
        report(false, tr("Diapositive introuvable."));
        return {};
    }

    QJsonObject object;
    if (type == QLatin1String("text")) {
        object = SlideBuilder::textObject(QStringLiteral("body"), tr("Nouveau texte"));
    } else if (type == QLatin1String("shape")) {
        object = { { QStringLiteral("id"), newId() }, { QStringLiteral("type"), QStringLiteral("shape") },
                   { QStringLiteral("color"), QStringLiteral("#000000") }, { QStringLiteral("opacity"), 0.6 } };
    } else if (type == QLatin1String("image")) {
        if (m_library->mediaAsset(mediaId).kind != QLatin1String("image")) {
            report(false, tr("Choisissez une image de la bibliothèque."));
            return {};
        }
        object = { { QStringLiteral("id"), newId() }, { QStringLiteral("type"), QStringLiteral("image") },
                   { QStringLiteral("mediaId"), mediaId }, { QStringLiteral("fit"), QStringLiteral("contain") } };
    } else if (type == QLatin1String("video")) {
        if (m_library->mediaAsset(mediaId).kind != QLatin1String("video")) {
            report(false, tr("Choisissez une vidéo de la bibliothèque."));
            return {};
        }
        if (slideHasPlayableMedia(item, slide)) {
            report(false, tr("Cette diapositive lit déjà un média (fond vidéo ou son, ou autre vidéo) : le direct n'a qu'un lecteur. "
                             "Retirez-le d'abord, ou posez la vidéo sur une autre diapositive."));
            return {};
        }
        object = { { QStringLiteral("id"), newId() }, { QStringLiteral("type"), QStringLiteral("video") },
                   { QStringLiteral("mediaId"), mediaId }, { QStringLiteral("fit"), QStringLiteral("contain") },
                   { QStringLiteral("loop"), true } };
    } else {
        report(false, tr("Type d'objet inconnu : %1").arg(type));
        return {};
    }
    // Un objet ajouté à la main a sa propre géométrie, modifiable dans l'inspecteur.
    object.insert(QStringLiteral("x"), 0.25);
    object.insert(QStringLiteral("y"), 0.35);
    object.insert(QStringLiteral("w"), 0.5);
    object.insert(QStringLiteral("h"), 0.3);

    QJsonArray objects = objectsOf(item, slide);
    objects.append(object);
    return storeObjects(item, slide, objects, tr("ajouter un objet")) ? object.value(QStringLiteral("id")).toString() : QString();
}

bool StudioController::removeObject(int item, int slide, const QString &objectId)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    QJsonArray objects = objectsOf(item, slide);
    for (int i = 0; i < objects.size(); ++i) {
        if (objects.at(i).toObject().value(QStringLiteral("id")).toString() == objectId) {
            objects.removeAt(i);
            return storeObjects(item, slide, objects, tr("supprimer un objet"));
        }
    }
    return report(false, tr("Objet introuvable sur cette diapositive."));
}

bool StudioController::slideHasPlayableMedia(int item, int slide) const
{
    if (item < 0 || item >= m_document->service().items.size() || slide < 0
        || slide >= m_document->service().items.at(item).slides.size())
        return false;
    const QJsonObject content = m_document->service().items.at(item).slides.at(slide).content;
    const QJsonObject background = content.value(QStringLiteral("background")).toObject();
    if (background.value(QStringLiteral("type")).toString() == QLatin1String("media")) {
        const QString kind = m_library->mediaAsset(background.value(QStringLiteral("mediaId")).toString()).kind;
        if (kind == QLatin1String("video") || kind == QLatin1String("audio"))
            return true;
    }
    const QJsonArray objects = content.value(QStringLiteral("objects")).toArray();
    for (const QJsonValue &object : objects) {
        if (object.toObject().value(QStringLiteral("type")).toString() == QLatin1String("video"))
            return true;
    }
    return false;
}

QString StudioController::duplicateObject(int item, int slide, const QString &objectId)
{
    if (!validSlide(item, slide)) {
        report(false, tr("Diapositive introuvable."));
        return {};
    }
    QJsonArray objects = objectsOf(item, slide);
    for (int i = 0; i < objects.size(); ++i) {
        QJsonObject copy = objects.at(i).toObject();
        if (copy.value(QStringLiteral("id")).toString() != objectId)
            continue;
        if (copy.value(QStringLiteral("type")).toString() == QLatin1String("video")) {
            report(false, tr("Une vidéo ne se duplique pas sur la même diapositive : le direct n'a qu'un lecteur."));
            return {};
        }
        copy.insert(QStringLiteral("id"), newId());
        // Décalée pour se voir, sans sortir de l'écran.
        if (copy.contains(QStringLiteral("x")) && copy.contains(QStringLiteral("w"))) {
            const double w = copy.value(QStringLiteral("w")).toDouble();
            const double h = copy.value(QStringLiteral("h")).toDouble();
            copy.insert(QStringLiteral("x"), qBound(0.0, copy.value(QStringLiteral("x")).toDouble() + 0.03, 1.0 - w));
            copy.insert(QStringLiteral("y"), qBound(0.0, copy.value(QStringLiteral("y")).toDouble() + 0.03, 1.0 - h));
        }
        objects.insert(i + 1, copy);
        return storeObjects(item, slide, objects, tr("dupliquer un objet")) ? copy.value(QStringLiteral("id")).toString() : QString();
    }
    report(false, tr("Objet introuvable sur cette diapositive."));
    return {};
}

bool StudioController::updateObject(int item, int slide, const QString &objectId, const QVariantMap &changes)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    QJsonArray objects = objectsOf(item, slide);
    for (int i = 0; i < objects.size(); ++i) {
        QJsonObject object = objects.at(i).toObject();
        if (object.value(QStringLiteral("id")).toString() != objectId)
            continue;
        for (auto it = changes.constBegin(); it != changes.constEnd(); ++it) {
            if (it.key() == QLatin1String("id") || it.key() == QLatin1String("type"))
                continue;  // l'identité et la nature d'un objet ne changent pas
            if (!it.value().isValid() || it.value().isNull())
                object.remove(it.key());  // retour au réglage du thème
            else
                object.insert(it.key(), QJsonValue::fromVariant(it.value()));
        }
        objects.replace(i, object);
        return storeObjects(item, slide, objects, tr("modifier un objet"));
    }
    return report(false, tr("Objet introuvable sur cette diapositive."));
}

bool StudioController::reorderObject(int item, int slide, const QString &objectId, int delta)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    QJsonArray objects = objectsOf(item, slide);
    for (int i = 0; i < objects.size(); ++i) {
        if (objects.at(i).toObject().value(QStringLiteral("id")).toString() != objectId)
            continue;
        const int target = qBound(0, i + delta, int(objects.size()) - 1);
        if (target == i)
            return true;
        const QJsonValue moved = objects.takeAt(i);
        objects.insert(target, moved);
        return storeObjects(item, slide, objects, tr("changer l'ordre des calques"));
    }
    return report(false, tr("Objet introuvable sur cette diapositive."));
}

bool StudioController::setSlideBackground(int item, int slide, const QVariantMap &background)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    const QString type = background.value(QStringLiteral("type")).toString();
    QJsonObject stored { { QStringLiteral("type"), type } };
    const auto colour = [&](const char *key, const QString &fallback) {
        const QString value = background.value(QLatin1String(key)).toString();
        return value.isEmpty() ? fallback : value;
    };
    if (type == QLatin1String("color")) {
        stored.insert(QStringLiteral("color"), colour("color", QStringLiteral("#000000")));
    } else if (type == QLatin1String("gradient")) {
        stored.insert(QStringLiteral("from"), colour("from", QStringLiteral("#0b1c33")));
        stored.insert(QStringLiteral("to"), colour("to", QStringLiteral("#050a14")));
        stored.insert(QStringLiteral("direction"), background.value(QStringLiteral("direction")).toString() == QLatin1String("horizontal")
                                                      ? QStringLiteral("horizontal") : QStringLiteral("vertical"));
    } else if (type == QLatin1String("media")) {
        const QString mediaId = background.value(QStringLiteral("mediaId")).toString();
        const MediaAsset asset = m_library->mediaAsset(mediaId);
        if (asset.id.isEmpty())
            return report(false, tr("Média introuvable dans la bibliothèque."));
        // Un fond qui se lit (vidéo, son) n'a pas sa place à côté d'un objet vidéo : le direct n'a qu'un lecteur.
        if (asset.kind == QLatin1String("video") || asset.kind == QLatin1String("audio")) {
            const QJsonArray objects = objectsOf(item, slide);
            for (const QJsonValue &object : objects) {
                if (object.toObject().value(QStringLiteral("type")).toString() == QLatin1String("video"))
                    return report(false, tr("Cette diapositive porte déjà une vidéo : le direct n'a qu'un lecteur. Retirez-la d'abord."));
            }
        }
        stored.insert(QStringLiteral("mediaId"), mediaId);
        // Cadrage, opacité, boucle : gardés seulement s'ils sont demandés ; sinon le rendu applique ses habitudes.
        const QString fit = background.value(QStringLiteral("fit")).toString();
        if (SlideResolver::isFitMode(fit))
            stored.insert(QStringLiteral("fit"), fit);
        if (background.contains(QStringLiteral("opacity")))
            stored.insert(QStringLiteral("opacity"), qBound(0.05, background.value(QStringLiteral("opacity")).toDouble(), 1.0));
        if (background.contains(QStringLiteral("loop")))
            stored.insert(QStringLiteral("loop"), background.value(QStringLiteral("loop")).toBool());
        // Cadrage : partie gardée et agrandissement ; lecture : point d'entrée et fin du clip.
        for (const char *key : { "focusX", "focusY" }) {
            if (background.contains(QLatin1String(key)))
                stored.insert(QLatin1String(key), qBound(0.0, background.value(QLatin1String(key)).toDouble(), 1.0));
        }
        if (background.contains(QStringLiteral("zoom")))
            stored.insert(QStringLiteral("zoom"), qBound(1.0, background.value(QStringLiteral("zoom")).toDouble(), 4.0));
        if (background.contains(QStringLiteral("startMs")))
            stored.insert(QStringLiteral("startMs"), qMax<qint64>(0, background.value(QStringLiteral("startMs")).toLongLong()));
        if (SlideResolver::isEndAction(background.value(QStringLiteral("endAction")).toString()))
            stored.insert(QStringLiteral("endAction"), background.value(QStringLiteral("endAction")).toString());
    } else if (type != QLatin1String("theme")) {
        return report(false, tr("Type de fond inconnu : %1").arg(type));
    }
    if (type != QLatin1String("theme") && background.value(QStringLiteral("dim")).toDouble() > 0.0)
        stored.insert(QStringLiteral("dim"), qBound(0.0, background.value(QStringLiteral("dim")).toDouble(), 0.95));
    Slide updated = m_document->service().items.at(item).slides.at(slide);
    updated.content.insert(QStringLiteral("background"), stored);
    return report(m_document->updateSlide(item, slide, updated, tr("changer le fond")), m_document->lastError());
}

bool StudioController::setBackgroundOption(int item, int slide, const QString &key, const QVariant &value)
{
    if (!validSlide(item, slide))
        return report(false, tr("Diapositive introuvable."));
    // Une retouche du fond en place : le reste de sa description est gardé.
    QVariantMap background = m_document->service().items.at(item).slides.at(slide).content.value(QStringLiteral("background")).toObject().toVariantMap();
    const QString type = background.value(QStringLiteral("type")).toString();
    if (type.isEmpty() || type == QLatin1String("theme"))
        return report(false, tr("Le fond du thème se règle dans le thème : choisissez d'abord un fond propre à cette diapositive."));
    static const QStringList known { QStringLiteral("color"), QStringLiteral("from"), QStringLiteral("to"), QStringLiteral("direction"),
                                     QStringLiteral("fit"), QStringLiteral("opacity"), QStringLiteral("dim"), QStringLiteral("loop"),
                                     QStringLiteral("focusX"), QStringLiteral("focusY"), QStringLiteral("zoom"),
                                     QStringLiteral("startMs"), QStringLiteral("endAction") };
    if (!known.contains(key))
        return report(false, tr("Réglage de fond inconnu : %1").arg(key));
    background.insert(key, value);
    return setSlideBackground(item, slide, background);
}

// --- Chants -----------------------------------------------------------------------------------

QVariantMap StudioController::songDetails(const QString &songId) const
{
    const Song song = m_library->song(songId);
    if (song.id.isEmpty())
        return {};
    return {
        { QStringLiteral("songId"), song.id },
        { QStringLiteral("title"), song.title },
        { QStringLiteral("author"), song.author },
        { QStringLiteral("text"), songToText(song) },
        { QStringLiteral("rights"), song.provenance.rightsStatus },
        { QStringLiteral("sectionCount"), int(song.sections.size()) },
    };
}

QVariantMap StudioController::saveSong(const QString &songId, const QString &text, const QString &rightsStatus)
{
    QVariantMap result;
    SongParseResult parsed = parseSongText(text);
    Song &song = parsed.song;

    result.insert(QStringLiteral("ok"), false);
    result.insert(QStringLiteral("warnings"), parsed.warnings);
    if (song.title.isEmpty()) {
        result.insert(QStringLiteral("error"), tr("Indiquez le titre sur une première ligne « Titre: … »."));
        return result;
    }
    if (song.sections.isEmpty()) {
        result.insert(QStringLiteral("error"), tr("Aucune parole : séparez les couplets par une ligne vide."));
        return result;
    }

    song.id = songId;
    song.provenance.rightsStatus = Provenance::fromJson({ { QStringLiteral("rightsStatus"), rightsStatus } }).rightsStatus;
    if (song.provenance.source.isEmpty())
        song.provenance.source = tr("saisie dans Lyne Studio");
    if (!m_library->saveSong(song)) {
        result.insert(QStringLiteral("error"), m_library->lastError());
        return result;
    }

    logInfo(kCategory, tr("Chant enregistré : %1 (%n section(s))", nullptr, int(song.sections.size())).arg(song.title));
    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("songId"), song.id);
    return result;
}

bool StudioController::deleteSong(const QString &songId)
{
    return report(m_library->deleteSong(songId), m_library->lastError());
}

// --- Bible ---------------------------------------------------------------------------------------

QVariantMap StudioController::importBible(const QUrl &file)
{
    QVariantMap result;
    BibleImportResult parsed = loadBibleFile(file.isLocalFile() ? file.toLocalFile() : file.toString());
    result.insert(QStringLiteral("ok"), false);
    result.insert(QStringLiteral("warnings"), parsed.warnings);

    if (!parsed.ok) {
        result.insert(QStringLiteral("error"), parsed.error);
        logError(kCategory, tr("Import de traduction biblique refusé : %1").arg(parsed.error));
        return result;
    }
    if (!m_library->importTranslation(parsed.translation, parsed.verses)) {
        result.insert(QStringLiteral("error"), m_library->lastError());
        logError(kCategory, m_library->lastError());
        return result;
    }

    logInfo(kCategory, tr("Traduction importée : %1 (%2 versets, %3)")
                           .arg(parsed.translation.name)
                           .arg(parsed.translation.verseCount)
                           .arg(rightsStatusLabel(parsed.translation.provenance.rightsStatus)));
    for (const QString &warning : std::as_const(parsed.warnings))
        logWarning(kCategory, warning);

    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("translationId"), parsed.translation.id);
    result.insert(QStringLiteral("name"), parsed.translation.name);
    result.insert(QStringLiteral("verseCount"), parsed.translation.verseCount);
    return result;
}

QVariantList StudioController::searchScripture(const QString &translationId, const QString &text) const
{
    QVariantList results;
    const BibleTranslation translation = m_library->translation(translationId);
    const QList<BibleVerse> verses = m_library->searchVerses(translationId, text, 40);
    for (const BibleVerse &verse : verses) {
        const QString reference = formatBibleReference({ verse.book, verse.chapter, verse.verse, verse.verse }, &translation);
        results.append(QVariantMap { { QStringLiteral("reference"), reference }, { QStringLiteral("text"), verse.text } });
    }
    return results;
}

bool StudioController::deleteTranslation(const QString &translationId)
{
    return report(m_library->deleteTranslation(translationId), m_library->lastError());
}

// --- Médias ---------------------------------------------------------------------------------------

QVariantMap StudioController::mediaDetails(const QString &mediaId) const
{
    const MediaAsset asset = m_library->mediaAsset(mediaId);
    if (asset.id.isEmpty())
        return {};
    return {
        { QStringLiteral("mediaId"), asset.id },
        { QStringLiteral("name"), asset.name },
        { QStringLiteral("kind"), asset.kind },
        { QStringLiteral("path"), asset.path },
        { QStringLiteral("missing"), !asset.exists() },
        { QStringLiteral("managed"), asset.managed },
        { QStringLiteral("videoCodec"), asset.videoCodec },
        { QStringLiteral("audioCodec"), asset.audioCodec },
        { QStringLiteral("rightsLabel"), rightsStatusLabel(asset.provenance.rightsStatus) },
        { QStringLiteral("origin"), asset.provenance.source },
        { QStringLiteral("folder"), asset.folder },
        { QStringLiteral("durationMs"), asset.durationMs },
        { QStringLiteral("durationText"), asset.durationMs > 0 ? formatDuration(asset.durationMs) : QString() },
        { QStringLiteral("dimensions"), asset.width > 0 && asset.height > 0 ? QStringLiteral("%1 × %2").arg(asset.width).arg(asset.height) : QString() },
        { QStringLiteral("sizeText"), asset.size > 0 ? QLocale(QLocale::French).formattedDataSize(asset.size) : QString() },
        { QStringLiteral("importedText"), QLocale(QLocale::French).toString(asset.importedAt.toLocalTime(), QStringLiteral("d MMMM yyyy, HH:mm")) },
        { QStringLiteral("source"), asset.exists() ? QUrl::fromLocalFile(asset.path).toString() : QString() },
    };
}

bool StudioController::deleteMedia(const QString &mediaId)
{
    return report(m_library->deleteMedia(mediaId), m_library->lastError());
}

bool StudioController::setMediaFolderOf(const QString &mediaId, const QString &folder)
{
    return report(m_library->setMediaFolder(mediaId, folder), m_library->lastError());
}

QString StudioController::createPlaylist(const QString &name)
{
    Playlist list;
    list.name = name.trimmed().isEmpty() ? tr("Nouvelle liste") : name.trimmed();
    if (!m_library->savePlaylist(list)) {
        report(false, m_library->lastError());
        return {};
    }
    return list.id;
}

bool StudioController::renamePlaylist(const QString &playlistId, const QString &name)
{
    Playlist list = m_library->playlist(playlistId);
    if (list.id.isEmpty())
        return report(false, tr("Liste de lecture introuvable."));
    if (name.trimmed().isEmpty())
        return report(false, tr("Donnez un nom à la liste."));
    list.name = name.trimmed();
    return report(m_library->savePlaylist(list), m_library->lastError());
}

bool StudioController::deletePlaylist(const QString &playlistId)
{
    // Retirer une liste ne touche à aucun média ni au déroulé.
    return report(m_library->deletePlaylist(playlistId), m_library->lastError());
}

bool StudioController::addToPlaylist(const QString &playlistId, const QString &mediaId)
{
    Playlist list = m_library->playlist(playlistId);
    if (list.id.isEmpty())
        return report(false, tr("Liste de lecture introuvable."));
    const MediaAsset asset = m_library->mediaAsset(mediaId);
    if (asset.id.isEmpty())
        return report(false, tr("Média introuvable dans la bibliothèque."));
    list.mediaIds.append(mediaId);
    return report(m_library->savePlaylist(list), m_library->lastError());
}

bool StudioController::removeFromPlaylist(const QString &playlistId, int index)
{
    Playlist list = m_library->playlist(playlistId);
    if (list.id.isEmpty() || index < 0 || index >= list.mediaIds.size())
        return report(false, tr("Entrée de liste introuvable."));
    list.mediaIds.removeAt(index);
    return report(m_library->savePlaylist(list), m_library->lastError());
}

bool StudioController::movePlaylistEntry(const QString &playlistId, int index, int delta)
{
    Playlist list = m_library->playlist(playlistId);
    if (list.id.isEmpty() || index < 0 || index >= list.mediaIds.size())
        return report(false, tr("Entrée de liste introuvable."));
    const int target = qBound(0, index + delta, int(list.mediaIds.size()) - 1);
    if (target == index)
        return true;
    list.mediaIds.move(index, target);
    return report(m_library->savePlaylist(list), m_library->lastError());
}

int StudioController::addPlaylistToRundown(const QString &playlistId)
{
    if (!m_document->isOpen()) {
        report(false, tr("Ouvrez ou créez d'abord un service."));
        return -1;
    }
    const Playlist list = m_library->playlist(playlistId);
    if (list.id.isEmpty()) {
        report(false, tr("Liste de lecture introuvable."));
        return -1;
    }
    QList<ServiceItem> items { SlideBuilder::sectionItem(list.name) };
    QStringList missing;
    for (int i = 0; i < list.mediaIds.size(); ++i) {
        const MediaAsset asset = m_library->mediaAsset(list.mediaIds.at(i));
        if (asset.id.isEmpty())
            continue;
        if (!asset.exists())
            missing << asset.name;
        ServiceItem item = SlideBuilder::mediaItem(asset);
        // Chaque média passe au suivant à sa fin ; le dernier finit au noir. Une image reste à l'écran.
        if (asset.kind != QLatin1String("image") && !item.slides.isEmpty()) {
            QJsonObject background = item.slides.first().content.value(QStringLiteral("background")).toObject();
            background.insert(QStringLiteral("endAction"), i + 1 < list.mediaIds.size() ? QStringLiteral("next") : QStringLiteral("black"));
            item.slides.first().content.insert(QStringLiteral("background"), background);
        }
        items.append(item);
    }
    if (items.size() == 1) {
        report(false, tr("La liste « %1 » est vide.").arg(list.name));
        return -1;
    }
    const int index = m_document->addItems(items, insertPosition(), tr("ajouter la liste « %1 »").arg(list.name));
    if (index < 0) {
        report(false, tr("Ajout au déroulé impossible : %1").arg(m_document->lastError()));
        return -1;
    }
    if (!missing.isEmpty())
        warn(tr("Fichiers introuvables dans la liste : %1. Reliez-les avant le direct.").arg(missing.join(QStringLiteral(", "))));
    m_live->selectItem(index);
    return index;
}

// --- Thèmes -----------------------------------------------------------------------------------------

QString StudioController::duplicateTheme(const QString &themeId, const QString &name)
{
    const Theme source = m_library->theme(themeId);
    if (source.id.isEmpty()) {
        report(false, tr("Thème introuvable."));
        return {};
    }
    Theme copy;
    copy.name = name.trimmed().isEmpty() ? tr("%1 (copie)").arg(source.name) : name.trimmed();
    copy.style = source.style;
    if (!report(m_library->saveTheme(copy), m_library->lastError()))
        return {};
    logInfo(kCategory, tr("Thème créé : %1").arg(copy.name));
    return copy.id;
}

bool StudioController::deleteTheme(const QString &themeId)
{
    return report(m_library->deleteTheme(themeId), m_library->lastError());
}

bool StudioController::setThemeValue(const QString &themeId, const QString &path, const QVariant &value)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        return report(false, tr("Thème introuvable."));
    if (path == QLatin1String("name")) {
        theme.name = value.toString();
    } else {
        theme.style = withValue(theme.style, path.split(QLatin1Char('.'), Qt::SkipEmptyParts), QJsonValue::fromVariant(value));
    }
    return report(m_library->saveTheme(theme), m_library->lastError());
}

namespace {
const QString kThemeBackgroundLayer = QStringLiteral("fond");

// Le calque « fond » d'un style de thème, s'il existe (index dans « layers », sinon −1).
qsizetype backgroundLayerIndex(const QJsonObject &style)
{
    const QJsonArray layers = style.value(QStringLiteral("layers")).toArray();
    for (qsizetype i = 0; i < layers.size(); ++i) {
        if (layers.at(i).toObject().value(QStringLiteral("id")).toString() == kThemeBackgroundLayer)
            return i;
    }
    return -1;
}
} // namespace

QVariantMap StudioController::themeDetails(const QString &themeId) const
{
    const Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        return {};
    QVariantMap details {
        { QStringLiteral("themeId"), theme.id },
        { QStringLiteral("name"), theme.name },
        { QStringLiteral("builtin"), theme.builtin },
        { QStringLiteral("style"), theme.style.toVariantMap() },
    };
    const qsizetype index = backgroundLayerIndex(theme.style);
    if (index >= 0) {
        const QJsonObject layer = theme.style.value(QStringLiteral("layers")).toArray().at(index).toObject();
        const MediaAsset asset = m_library->mediaAsset(layer.value(QStringLiteral("mediaId")).toString());
        details.insert(QStringLiteral("backgroundImage"), QVariantMap {
            { QStringLiteral("mediaId"), layer.value(QStringLiteral("mediaId")).toString() },
            { QStringLiteral("name"), asset.name },
            { QStringLiteral("fit"), layer.value(QStringLiteral("fit")).toString(QStringLiteral("cover")) },
            { QStringLiteral("opacity"), layer.value(QStringLiteral("opacity")).toDouble(1.0) },
            { QStringLiteral("missing"), asset.id.isEmpty() || !asset.exists() },
        });
    }
    // Les cadres, du plus bas au plus haut, numérotés pour la liste de l'onglet Thèmes.
    QVariantList shapes;
    for (const QJsonValue &value : theme.style.value(QStringLiteral("layers")).toArray()) {
        const QJsonObject layer = value.toObject();
        if (layer.value(QStringLiteral("type")).toString() != QLatin1String("shape"))
            continue;
        QVariantMap shape = layer.toVariantMap();
        shape.insert(QStringLiteral("number"), shapes.size() + 1);
        shape.insert(QStringLiteral("layout"), layer.value(QStringLiteral("layouts")).toArray().at(0).toString());
        shapes.append(shape);
    }
    details.insert(QStringLiteral("shapes"), shapes);
    return details;
}

bool StudioController::setThemeBackgroundImage(const QString &themeId, const QString &mediaId)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        return report(false, tr("Thème introuvable."));
    if (theme.builtin)
        return report(false, tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    const qsizetype index = backgroundLayerIndex(theme.style);
    if (mediaId.isEmpty()) {
        if (index >= 0)
            layers.removeAt(index);
    } else {
        const MediaAsset asset = m_library->mediaAsset(mediaId);
        if (asset.id.isEmpty())
            return report(false, tr("Image introuvable dans la bibliothèque."));
        if (asset.kind != QLatin1String("image"))
            return report(false, tr("« %1 » n'est pas une image : seule une image peut servir de fond de thème.").arg(asset.name));
        QJsonObject layer = index >= 0 ? layers.at(index).toObject() : QJsonObject {
            { QStringLiteral("id"), kThemeBackgroundLayer }, { QStringLiteral("type"), QStringLiteral("image") },
            { QStringLiteral("fit"), QStringLiteral("cover") }, { QStringLiteral("opacity"), 1.0 },
            { QStringLiteral("x"), 0.0 }, { QStringLiteral("y"), 0.0 }, { QStringLiteral("w"), 1.0 }, { QStringLiteral("h"), 1.0 } };
        layer.insert(QStringLiteral("mediaId"), mediaId);
        if (index >= 0)
            layers.replace(index, layer);
        else
            layers.prepend(layer);   // le fond passe sous tous les autres calques
    }
    if (layers.isEmpty())
        theme.style.remove(QStringLiteral("layers"));
    else
        theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError());
}

bool StudioController::setThemeBackgroundImageOption(const QString &themeId, const QString &key, const QVariant &value)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        return report(false, tr("Thème introuvable."));
    if (theme.builtin)
        return report(false, tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
    const qsizetype index = backgroundLayerIndex(theme.style);
    if (index < 0)
        return report(false, tr("Ce thème n'a pas d'image de fond."));
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    QJsonObject layer = layers.at(index).toObject();
    if (key == QLatin1String("fit")) {
        const QString fit = value.toString();
        if (fit != QLatin1String("cover") && fit != QLatin1String("contain") && fit != QLatin1String("stretch"))
            return report(false, tr("Ajustement inconnu : %1.").arg(fit));
        layer.insert(QStringLiteral("fit"), fit);
    } else if (key == QLatin1String("opacity")) {
        layer.insert(QStringLiteral("opacity"), qBound(0.05, value.toDouble(), 1.0));
    } else {
        return report(false, tr("Réglage inconnu : %1.").arg(key));
    }
    layers.replace(index, layer);
    theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError());
}

namespace {
qsizetype layerIndexById(const QJsonArray &layers, const QString &id)
{
    for (qsizetype i = 0; i < layers.size(); ++i) {
        if (layers.at(i).toObject().value(QStringLiteral("id")).toString() == id)
            return i;
    }
    return -1;
}
} // namespace

QString StudioController::addThemeShape(const QString &themeId)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty() || theme.builtin) {
        report(false, theme.id.isEmpty() ? tr("Thème introuvable.") : tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
        return {};
    }
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    int shapes = 0;
    for (const QJsonValue &layer : std::as_const(layers))
        shapes += layer.toObject().value(QStringLiteral("type")).toString() == QLatin1String("shape") ? 1 : 0;
    if (shapes >= 12) {
        report(false, tr("Douze cadres au plus par thème."));
        return {};
    }
    const QString id = QStringLiteral("cadre-") + newId().left(8);
    layers.append(QJsonObject {
        { QStringLiteral("id"), id }, { QStringLiteral("type"), QStringLiteral("shape") },
        { QStringLiteral("x"), 0.05 }, { QStringLiteral("y"), 0.72 }, { QStringLiteral("w"), 0.9 }, { QStringLiteral("h"), 0.2 },
        { QStringLiteral("color"), QStringLiteral("#000000") }, { QStringLiteral("opacity"), 0.6 },
        { QStringLiteral("radius"), 24.0 }, { QStringLiteral("borderColor"), QStringLiteral("#ffffff") },
        { QStringLiteral("borderWidth"), 0.0 }, { QStringLiteral("overText"), false } });
    theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError()) ? id : QString();
}

bool StudioController::setThemeShapeValue(const QString &themeId, const QString &shapeId, const QString &key, const QVariant &value)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        return report(false, tr("Thème introuvable."));
    if (theme.builtin)
        return report(false, tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    const qsizetype index = layerIndexById(layers, shapeId);
    if (index < 0 || layers.at(index).toObject().value(QStringLiteral("type")).toString() != QLatin1String("shape"))
        return report(false, tr("Cadre introuvable."));
    QJsonObject shape = layers.at(index).toObject();
    static const QStringList colors { QStringLiteral("color"), QStringLiteral("borderColor") };
    static const QRegularExpression hex(QStringLiteral("^#([0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    if (key == QLatin1String("x") || key == QLatin1String("y")) {
        shape.insert(key, qBound(0.0, value.toDouble(), 0.99));
    } else if (key == QLatin1String("w") || key == QLatin1String("h")) {
        shape.insert(key, qBound(0.01, value.toDouble(), 1.0));
    } else if (colors.contains(key)) {
        if (!hex.match(value.toString()).hasMatch())
            return report(false, tr("Couleur invalide : %1.").arg(value.toString()));
        shape.insert(key, value.toString().toLower());
    } else if (key == QLatin1String("opacity")) {
        shape.insert(key, qBound(0.0, value.toDouble(), 1.0));
    } else if (key == QLatin1String("radius")) {
        shape.insert(key, qBound(0.0, value.toDouble(), 540.0));
    } else if (key == QLatin1String("borderWidth")) {
        shape.insert(key, qBound(0.0, value.toDouble(), 40.0));
    } else if (key == QLatin1String("overText")) {
        shape.insert(key, value.toBool());
    } else if (key == QLatin1String("layout")) {
        static const QStringList layouts { QStringLiteral("lyrics"), QStringLiteral("scripture"), QStringLiteral("announcement"),
                                           QStringLiteral("countdown"), QStringLiteral("title"), QStringLiteral("media") };
        const QString layout = value.toString();
        if (layout.isEmpty())
            shape.remove(QStringLiteral("layouts"));
        else if (layouts.contains(layout))
            shape.insert(QStringLiteral("layouts"), QJsonArray { layout });
        else
            return report(false, tr("Mise en page inconnue : %1.").arg(layout));
    } else {
        return report(false, tr("Réglage de cadre inconnu : %1.").arg(key));
    }
    layers.replace(index, shape);
    theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError());
}

bool StudioController::moveThemeShape(const QString &themeId, const QString &shapeId, int direction)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty() || theme.builtin)
        return report(false, theme.id.isEmpty() ? tr("Thème introuvable.") : tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    const qsizetype index = layerIndexById(layers, shapeId);
    if (index < 0)
        return report(false, tr("Cadre introuvable."));
    const qsizetype target = index + (direction > 0 ? 1 : -1);
    const bool aboveBackground = target >= 0 && layers.at(target).toObject().value(QStringLiteral("id")).toString() != QLatin1String("fond");
    if (direction == 0 || target < 0 || target >= layers.size() || !aboveBackground)
        return report(false, direction > 0 ? tr("Ce cadre est déjà tout en haut.") : tr("Ce cadre est déjà tout en bas (au-dessus de l'image de fond)."));
    const QJsonValue moving = layers.at(index);
    layers.replace(index, layers.at(target));
    layers.replace(target, moving);
    theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError());
}

bool StudioController::removeThemeShape(const QString &themeId, const QString &shapeId)
{
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty() || theme.builtin)
        return report(false, theme.id.isEmpty() ? tr("Thème introuvable.") : tr("Un thème fourni ne se modifie pas : dupliquez-le d'abord."));
    QJsonArray layers = theme.style.value(QStringLiteral("layers")).toArray();
    const qsizetype index = layerIndexById(layers, shapeId);
    if (index < 0)
        return report(false, tr("Cadre introuvable."));
    layers.removeAt(index);
    if (layers.isEmpty())
        theme.style.remove(QStringLiteral("layers"));
    else
        theme.style.insert(QStringLiteral("layers"), layers);
    return report(m_library->saveTheme(theme), m_library->lastError());
}

QVariantList StudioController::imageChoices() const
{
    QVariantList choices;
    for (const MediaAsset &asset : m_library->media()) {
        if (asset.kind == QLatin1String("image"))
            choices.append(QVariantMap { { QStringLiteral("mediaId"), asset.id }, { QStringLiteral("name"), asset.name },
                                         { QStringLiteral("missing"), !asset.exists() } });
    }
    return choices;
}

QVariantList StudioController::themeColorsFor(int index) const
{
    const auto &items = m_document->service().items;
    if (index < 0 || index >= items.size())
        return {};
    QStringList colors;
    const std::function<void(const QJsonValue &)> collect = [&](const QJsonValue &value) {
        if (value.isObject()) {
            const QJsonObject object = value.toObject();
            for (auto it = object.constBegin(); it != object.constEnd(); ++it)
                collect(it.value());
        } else if (value.isArray()) {
            for (const QJsonValue &entry : value.toArray())
                collect(entry);
        } else if (value.isString()) {
            const QString text = value.toString().toLower();
            static const QRegularExpression hex(QStringLiteral("^#([0-9a-f]{6}|[0-9a-f]{8})$"));
            if (hex.match(text).hasMatch() && !colors.contains(text))
                colors << text;
        }
    };
    collect(m_live->themeStyleFor(items.at(index)));
    QVariantList list;
    for (const QString &color : std::as_const(colors).mid(0, 12))
        list << color;
    return list;
}

QVariantMap StudioController::themePreview(const QString &themeId) const
{
    const Theme theme = m_library->theme(themeId);
    const Slide sample = SlideBuilder::announcementSlide(tr("Titre"), tr("Texte d'exemple\nsur deux lignes"));
    return SlideResolver::resolve(sample, theme.style, [this](const QString &id) { return m_library->mediaAsset(id); });
}

// --- Divers -------------------------------------------------------------------------------------------

namespace {
QString backgroundMediaName(const BackgroundTemplate &entry)
{
    return QCoreApplication::translate("lyne::StudioController", "Fond Lyne — %1").arg(entry.name);
}
} // namespace

QVariantList StudioController::backgroundTemplateList() const
{
    QSet<QString> present;
    for (const MediaAsset &asset : m_library->media())
        present.insert(asset.name);
    QVariantList list;
    for (const BackgroundTemplate &entry : backgroundTemplates()) {
        list.append(QVariantMap { { QStringLiteral("id"), entry.id }, { QStringLiteral("name"), entry.name },
                                  { QStringLiteral("category"), entry.category }, { QStringLiteral("light"), entry.light },
                                  { QStringLiteral("installed"), present.contains(backgroundMediaName(entry)) } });
    }
    return list;
}

QVariantMap StudioController::installBackground(const QString &id)
{
    const auto answer = [](bool ok, const QString &message) {
        return QVariantMap { { QStringLiteral("ok"), ok }, { QStringLiteral("message"), message } };
    };
    const BackgroundTemplate *entry = backgroundTemplate(id);
    if (!entry)
        return answer(false, tr("Fond inconnu."));
    if (m_importer.isBusy())
        return answer(false, tr("Un import est déjà en cours."));
    const QString name = backgroundMediaName(*entry);
    for (const MediaAsset &asset : m_library->media()) {
        if (asset.name == name)
            return answer(false, tr("« %1 » est déjà dans la bibliothèque.").arg(name));
    }
    const QString folder = QDir::temp().filePath(QStringLiteral("lyne-fonds"));
    QDir().mkpath(folder);
    const QString path = QDir(folder).filePath(name + QStringLiteral(".png"));
    const QImage image = renderBackground(id, QSize(1920, 1080));
    if (image.isNull() || !image.save(path, "PNG"))
        return answer(false, tr("Impossible d'écrire le fond « %1 ».").arg(name));
    m_importer.importFile(QUrl::fromLocalFile(path), QStringLiteral("owned"), true);
    return answer(true, tr("« %1 » : ajout à la bibliothèque…").arg(name));
}

QVariantList StudioController::rightsChoices()
{
    QVariantList choices;
    for (const QString &status : { QStringLiteral("owned"), QStringLiteral("licensed"), QStringLiteral("public-domain"),
                                   QStringLiteral("unknown") }) {
        choices.append(QVariantMap { { QStringLiteral("key"), status }, { QStringLiteral("label"), rightsStatusLabel(status) } });
    }
    return choices;
}

QString StudioController::pathFromUrl(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QVariantMap StudioController::readTextFile(const QUrl &file) const
{
    QVariantMap result;
    result.insert(QStringLiteral("ok"), false);

    QFile source(pathFromUrl(file));
    if (!source.open(QIODevice::ReadOnly)) {
        result.insert(QStringLiteral("error"), tr("Impossible d'ouvrir %1 : %2").arg(source.fileName(), source.errorString()));
        return result;
    }
    constexpr qint64 kMaxBytes = 1024 * 1024;
    if (source.size() > kMaxBytes) {
        result.insert(QStringLiteral("error"), tr("Fichier trop volumineux pour des paroles de chant (limite : 1 Mo)."));
        return result;
    }
    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("text"), QString::fromUtf8(source.readAll()));
    result.insert(QStringLiteral("name"), QFileInfo(source.fileName()).completeBaseName());
    return result;
}

} // namespace lyne
