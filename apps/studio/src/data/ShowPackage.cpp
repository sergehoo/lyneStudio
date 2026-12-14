#include "data/ShowPackage.h"

#include "core/ZipStore.h"
#include "data/Library.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>

namespace lyne::ShowPackage {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::ShowPackage", text);
}

const QString kFormat = QStringLiteral("lyne-show");
const QString kManifest = QStringLiteral("manifest.json");
const QString kService = QStringLiteral("service.json");
const QString kThemes = QStringLiteral("themes.json");

QByteArray sha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result().toHex();
}

void collectMedia(const QJsonObject &content, QStringList *ids)
{
    const auto add = [ids](const QString &id) {
        if (!id.isEmpty() && !ids->contains(id))
            ids->append(id);
    };
    add(content.value(QStringLiteral("background")).toObject().value(QStringLiteral("mediaId")).toString());
    const QJsonArray objects = content.value(QStringLiteral("objects")).toArray();
    for (const QJsonValue &object : objects)
        add(object.toObject().value(QStringLiteral("mediaId")).toString());
}

// Thèmes utilisés par le service : celui du service et ceux de ses éléments.
QStringList usedThemeIds(const Service &service)
{
    QStringList ids;
    if (!service.themeId.isEmpty())
        ids << service.themeId;
    for (const ServiceItem &item : service.items) {
        if (!item.themeId.isEmpty() && !ids.contains(item.themeId))
            ids << item.themeId;
    }
    return ids;
}

QString uniqueManagedPath(const QString &directory, const QString &fileName)
{
    const QFileInfo info(fileName);
    const QDir dir(directory);
    QString candidate = dir.filePath(info.fileName());
    int counter = 2;
    while (QFile::exists(candidate)) {
        candidate = dir.filePath(QStringLiteral("%1-%2.%3").arg(info.completeBaseName()).arg(counter++).arg(info.suffix()));
    }
    return candidate;
}

} // namespace

QStringList referencedMedia(const Service &service, const QList<Theme> &themes)
{
    QStringList ids;
    for (const ServiceItem &item : service.items) {
        const QString payloadMedia = item.payload.value(QStringLiteral("mediaId")).toString();
        if (!payloadMedia.isEmpty() && !ids.contains(payloadMedia))
            ids.append(payloadMedia);
        for (const Slide &slide : item.slides)
            collectMedia(slide.content, &ids);
    }
    for (const Theme &theme : themes) {
        // Les images des calques du thème (image de fond comprise) voyagent avec lui.
        for (const QJsonValue &layer : theme.style.value(QStringLiteral("layers")).toArray()) {
            const QString layerMedia = layer.toObject().value(QStringLiteral("mediaId")).toString();
            if (!layerMedia.isEmpty() && !ids.contains(layerMedia))
                ids << layerMedia;
        }
        const QString id = theme.style.value(QStringLiteral("background")).toObject().value(QStringLiteral("mediaId")).toString();
        if (!id.isEmpty() && !ids.contains(id))
            ids.append(id);
    }
    return ids;
}

ExportResult exportShow(const Library &library, const Service &service, const QString &targetPath)
{
    ExportResult result;
    if (service.id.isEmpty()) {
        result.error = tr("Aucun service à exporter.");
        return result;
    }

    // Thèmes personnels utilisés (les thèmes fournis existent déjà sur tout poste).
    QList<Theme> themes;
    QJsonArray themeArray;
    const QStringList themeIds = usedThemeIds(service);
    for (const QString &id : themeIds) {
        const Theme theme = library.theme(id);
        if (theme.id.isEmpty() || theme.builtin)
            continue;
        themes.append(theme);
        themeArray.append(QJsonObject {
            { QStringLiteral("id"), theme.id },
            { QStringLiteral("name"), theme.name },
            { QStringLiteral("style"), theme.style },
        });
    }

    ZipWriter writer;
    if (!writer.open(targetPath)) {
        result.error = writer.errorString();
        return result;
    }
    const auto abort = [&](const QString &message) {
        writer.abort();
        result.error = message;
        return result;
    };

    // Médias référencés et présents ; les absents sont signalés, pas inventés.
    QJsonArray mediaArray;
    QSet<QString> usedNames;
    const QStringList mediaIds = referencedMedia(service, themes);
    for (const QString &id : mediaIds) {
        const MediaAsset asset = library.mediaAsset(id);
        if (asset.id.isEmpty()) {
            result.warnings << tr("Un média référencé n'existe plus dans la bibliothèque : il n'est pas inclus.");
            continue;
        }
        if (!asset.exists()) {
            result.warnings << tr("Fichier manquant, non inclus : %1").arg(asset.name);
            continue;
        }

        // Nom d'entrée stable et sans caractère problématique : identifiant + extension.
        const QString suffix = QFileInfo(asset.path).suffix().toLower();
        QString entryName = QStringLiteral("media/%1").arg(asset.id);
        if (!suffix.isEmpty())
            entryName += QLatin1Char('.') + suffix;
        if (usedNames.contains(entryName))
            continue;
        usedNames.insert(entryName);

        if (!writer.addFile(entryName, asset.path))
            return abort(writer.errorString());

        mediaArray.append(QJsonObject {
            { QStringLiteral("id"), asset.id },
            { QStringLiteral("name"), asset.name },
            { QStringLiteral("kind"), asset.kind },
            { QStringLiteral("path"), entryName },
            { QStringLiteral("fileName"), QFileInfo(asset.path).fileName() },
            { QStringLiteral("size"), asset.size },
            { QStringLiteral("sha256"), QString::fromLatin1(sha256(asset.path)) },
            { QStringLiteral("durationMs"), asset.durationMs },
            { QStringLiteral("width"), asset.width },
            { QStringLiteral("height"), asset.height },
            { QStringLiteral("videoCodec"), asset.videoCodec },
            { QStringLiteral("audioCodec"), asset.audioCodec },
            { QStringLiteral("provenance"), asset.provenance.toJson() },
        });
        ++result.mediaCount;
    }

    const QJsonObject manifest {
        { QStringLiteral("format"), kFormat },
        { QStringLiteral("version"), kFormatVersion },
        { QStringLiteral("createdAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate) },
        { QStringLiteral("application"), QStringLiteral("Lyne Studio %1").arg(QCoreApplication::applicationVersion()) },
        { QStringLiteral("service"), QJsonObject {
            { QStringLiteral("id"), service.id },
            { QStringLiteral("name"), service.name },
            { QStringLiteral("date"), service.date.isValid() ? service.date.toString(Qt::ISODate) : QString() },
            { QStringLiteral("itemCount"), int(service.items.size()) },
        } },
        { QStringLiteral("media"), mediaArray },
        { QStringLiteral("themeCount"), int(themeArray.size()) },
        { QStringLiteral("missingMedia"), QJsonArray::fromStringList(result.warnings) },
    };

    if (!writer.addData(kManifest, QJsonDocument(manifest).toJson(QJsonDocument::Indented))
        || !writer.addData(kService, QJsonDocument(service.toJson()).toJson(QJsonDocument::Indented))
        || !writer.addData(kThemes, QJsonDocument(themeArray).toJson(QJsonDocument::Indented)))
        return abort(writer.errorString());

    result.bytes = writer.bytesWritten();
    if (!writer.close()) {
        result.error = writer.errorString();
        return result;
    }
    result.bytes = QFileInfo(targetPath).size();
    result.ok = true;
    return result;
}

ImportResult importShow(Library &library, const QString &sourcePath)
{
    ImportResult result;

    ZipReader reader;
    if (!reader.open(sourcePath)) {
        result.error = reader.errorString();
        return result;
    }
    if (!reader.contains(kManifest) || !reader.contains(kService)) {
        result.error = tr("Ce fichier n'est pas un paquet .lyne-show (manifeste ou service absent).");
        return result;
    }

    const QJsonObject manifest = QJsonDocument::fromJson(reader.data(kManifest)).object();
    if (manifest.value(QStringLiteral("format")).toString() != kFormat) {
        result.error = tr("Ce fichier n'est pas un paquet .lyne-show.");
        return result;
    }
    const int version = manifest.value(QStringLiteral("version")).toInt();
    if (version != kFormatVersion) {
        result.error = tr("Paquet au format version %1 ; cette version de Lyne Studio lit la version %2.")
                           .arg(version)
                           .arg(kFormatVersion);
        return result;
    }

    const QJsonObject serviceObject = QJsonDocument::fromJson(reader.data(kService)).object();
    if (serviceObject.isEmpty()) {
        result.error = reader.errorString().isEmpty() ? tr("Le service du paquet est illisible.") : reader.errorString();
        return result;
    }
    Service service = Service::fromJson(serviceObject);
    if (service.name.trimmed().isEmpty()) {
        result.error = tr("Le service du paquet n'a pas de nom.");
        return result;
    }

    // --- Médias : extraits dans le répertoire géré, jamais par-dessus un fichier existant ---
    const QJsonArray mediaArray = manifest.value(QStringLiteral("media")).toArray();
    for (const QJsonValue &value : mediaArray) {
        const QJsonObject entry = value.toObject();
        const QString id = entry.value(QStringLiteral("id")).toString();
        const QString entryPath = entry.value(QStringLiteral("path")).toString();
        const QString name = entry.value(QStringLiteral("name")).toString();
        if (id.isEmpty() || !ZipReader::isSafeName(entryPath) || !entryPath.startsWith(QLatin1String("media/"))) {
            result.error = tr("Paquet refusé : entrée de média invalide (« %1 »).").arg(entryPath);
            return result;
        }

        const MediaAsset existing = library.mediaAsset(id);
        if (!existing.id.isEmpty() && existing.exists()) {
            ++result.mediaReused;
            continue;
        }
        if (!reader.contains(entryPath)) {
            result.warnings << tr("Média annoncé mais absent du paquet : %1").arg(name);
            continue;
        }

        QString fileName = QFileInfo(entry.value(QStringLiteral("fileName")).toString()).fileName();
        if (fileName.isEmpty())
            fileName = QFileInfo(entryPath).fileName();
        const QString target = uniqueManagedPath(library.mediaDirectory(), fileName);
        if (!reader.extract(entryPath, target)) {
            result.error = reader.errorString();
            return result;
        }
        const QString expectedHash = entry.value(QStringLiteral("sha256")).toString();
        if (!expectedHash.isEmpty() && QString::fromLatin1(sha256(target)) != expectedHash) {
            QFile::remove(target);
            result.error = tr("Le média « %1 » ne correspond pas à sa somme de contrôle : paquet endommagé.").arg(name);
            return result;
        }

        MediaAsset asset;
        asset.id = id;
        asset.name = name.isEmpty() ? fileName : name;
        asset.kind = entry.value(QStringLiteral("kind")).toString();
        asset.path = target;
        asset.managed = true;
        asset.size = QFileInfo(target).size();
        asset.durationMs = qint64(entry.value(QStringLiteral("durationMs")).toDouble());
        asset.width = entry.value(QStringLiteral("width")).toInt();
        asset.height = entry.value(QStringLiteral("height")).toInt();
        asset.videoCodec = entry.value(QStringLiteral("videoCodec")).toString();
        asset.audioCodec = entry.value(QStringLiteral("audioCodec")).toString();
        asset.provenance = Provenance::fromJson(entry.value(QStringLiteral("provenance")).toObject());
        if (asset.provenance.source.isEmpty())
            asset.provenance.source = tr("paquet %1").arg(QFileInfo(sourcePath).fileName());
        if (!library.saveMedia(asset)) {
            QFile::remove(target);
            result.error = library.lastError();
            return result;
        }
        ++result.mediaAdded;
    }

    // --- Thèmes personnels : ajoutés s'ils manquent, jamais remplacés -------------------
    if (reader.contains(kThemes)) {
        const QJsonArray themeArray = QJsonDocument::fromJson(reader.data(kThemes)).array();
        for (const QJsonValue &value : themeArray) {
            const QJsonObject object = value.toObject();
            Theme theme;
            theme.id = object.value(QStringLiteral("id")).toString();
            theme.name = object.value(QStringLiteral("name")).toString();
            theme.style = object.value(QStringLiteral("style")).toObject();
            if (theme.id.isEmpty() || theme.name.isEmpty())
                continue;
            if (!library.theme(theme.id).id.isEmpty())
                continue;  // déjà présent : on garde la version locale
            if (library.saveTheme(theme))
                ++result.themesAdded;
            else
                result.warnings << tr("Thème « %1 » non importé : %2").arg(theme.name, library.lastError());
        }
    }

    // --- Service : jamais par-dessus un service existant ----------------------------------
    service.status = QStringLiteral("preparation");
    if (library.hasService(service.id)) {
        service.id = newId();
        service.name = tr("%1 (importé)").arg(service.name);
        result.warnings << tr("Un service identique existait déjà : le paquet a été importé comme copie, sans rien écraser.");
    }
    if (!library.saveService(service)) {
        result.error = library.lastError();
        return result;
    }

    result.serviceId = service.id;
    result.serviceName = service.name;
    result.ok = true;
    return result;
}

} // namespace lyne::ShowPackage
