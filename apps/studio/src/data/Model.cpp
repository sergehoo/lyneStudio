#include "data/Model.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QUuid>

namespace lyne {

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Model", text);
}
} // namespace

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// --- Provenance ---------------------------------------------------------------

QJsonObject Provenance::toJson() const
{
    return {
        { QStringLiteral("source"), source },
        { QStringLiteral("license"), license },
        { QStringLiteral("rightsStatus"), rightsStatus },
    };
}

Provenance Provenance::fromJson(const QJsonObject &object)
{
    Provenance provenance;
    provenance.source = object.value(QStringLiteral("source")).toString();
    provenance.license = object.value(QStringLiteral("license")).toString();
    const QString status = object.value(QStringLiteral("rightsStatus")).toString();
    static const QStringList known { QStringLiteral("unknown"), QStringLiteral("owned"), QStringLiteral("licensed"),
                                     QStringLiteral("public-domain") };
    provenance.rightsStatus = known.contains(status) ? status : QStringLiteral("unknown");
    return provenance;
}

QString rightsStatusLabel(const QString &status)
{
    if (status == QLatin1String("owned"))
        return tr("Contenu de l'organisation");
    if (status == QLatin1String("licensed"))
        return tr("Sous licence ou autorisation");
    if (status == QLatin1String("public-domain"))
        return tr("Domaine public");
    return tr("Droits non renseignés");
}

// --- Médias -------------------------------------------------------------------

bool MediaAsset::exists() const
{
    return !path.isEmpty() && QFileInfo::exists(path);
}

// --- Chants -------------------------------------------------------------------

QJsonObject SongSection::toJson() const
{
    return {
        { QStringLiteral("id"), id },
        { QStringLiteral("kind"), kind },
        { QStringLiteral("label"), label },
        { QStringLiteral("text"), text },
    };
}

SongSection SongSection::fromJson(const QJsonObject &object)
{
    SongSection section;
    section.id = object.value(QStringLiteral("id")).toString();
    section.kind = object.value(QStringLiteral("kind")).toString(QStringLiteral("other"));
    section.label = object.value(QStringLiteral("label")).toString();
    section.text = object.value(QStringLiteral("text")).toString();
    return section;
}

const SongSection *Song::section(const QString &sectionId) const
{
    for (const SongSection &candidate : sections) {
        if (candidate.id == sectionId)
            return &candidate;
    }
    return nullptr;
}

QList<SongSection> Song::orderedSections() const
{
    if (sequence.isEmpty())
        return sections;

    QList<SongSection> ordered;
    for (const QString &sectionId : sequence) {
        if (const SongSection *found = section(sectionId))
            ordered.append(*found);
    }
    return ordered;
}

// --- Bible --------------------------------------------------------------------

const BibleBook *BibleTranslation::book(int number) const
{
    for (const BibleBook &candidate : books) {
        if (candidate.number == number)
            return &candidate;
    }
    return nullptr;
}

// --- Services -----------------------------------------------------------------

QJsonObject Slide::toJson() const
{
    return {
        { QStringLiteral("id"), id },
        { QStringLiteral("label"), label },
        { QStringLiteral("content"), content },
        { QStringLiteral("notes"), notes },
    };
}

Slide Slide::fromJson(const QJsonObject &object)
{
    Slide slide;
    slide.id = object.value(QStringLiteral("id")).toString();
    if (slide.id.isEmpty())
        slide.id = newId();
    slide.label = object.value(QStringLiteral("label")).toString();
    slide.content = object.value(QStringLiteral("content")).toObject();
    slide.notes = object.value(QStringLiteral("notes")).toString();
    return slide;
}

QJsonObject ServiceItem::toJson() const
{
    QJsonArray slideArray;
    for (const Slide &slide : slides)
        slideArray.append(slide.toJson());

    return {
        { QStringLiteral("id"), id },
        { QStringLiteral("kind"), kind },
        { QStringLiteral("title"), title },
        { QStringLiteral("notes"), notes },
        { QStringLiteral("themeId"), themeId },
        { QStringLiteral("hidden"), hidden },
        { QStringLiteral("durationSec"), durationSec },
        { QStringLiteral("payload"), payload },
        { QStringLiteral("slides"), slideArray },
    };
}

ServiceItem ServiceItem::fromJson(const QJsonObject &object)
{
    ServiceItem item;
    item.id = object.value(QStringLiteral("id")).toString();
    if (item.id.isEmpty())
        item.id = newId();
    item.kind = object.value(QStringLiteral("kind")).toString(QStringLiteral("free"));
    item.title = object.value(QStringLiteral("title")).toString();
    item.notes = object.value(QStringLiteral("notes")).toString();
    item.themeId = object.value(QStringLiteral("themeId")).toString();
    item.hidden = object.value(QStringLiteral("hidden")).toBool();
    item.durationSec = object.value(QStringLiteral("durationSec")).toInt();
    item.payload = object.value(QStringLiteral("payload")).toObject();
    const QJsonArray slideArray = object.value(QStringLiteral("slides")).toArray();
    for (const QJsonValue &value : slideArray)
        item.slides.append(Slide::fromJson(value.toObject()));
    return item;
}

QJsonObject Service::toJson() const
{
    QJsonArray itemArray;
    for (const ServiceItem &item : items)
        itemArray.append(item.toJson());

    return {
        { QStringLiteral("schema"), kSchema },
        { QStringLiteral("id"), id },
        { QStringLiteral("name"), name },
        { QStringLiteral("date"), date.isValid() ? date.toString(Qt::ISODate) : QString() },
        { QStringLiteral("status"), status },
        { QStringLiteral("themeId"), themeId },
        { QStringLiteral("notes"), notes },
        { QStringLiteral("items"), itemArray },
    };
}

Service Service::fromJson(const QJsonObject &object)
{
    Service service;
    service.id = object.value(QStringLiteral("id")).toString();
    if (service.id.isEmpty())
        service.id = newId();
    service.name = object.value(QStringLiteral("name")).toString();
    service.date = QDate::fromString(object.value(QStringLiteral("date")).toString(), Qt::ISODate);
    const QString status = object.value(QStringLiteral("status")).toString();
    static const QStringList known { QStringLiteral("preparation"), QStringLiteral("live"), QStringLiteral("done") };
    service.status = known.contains(status) ? status : QStringLiteral("preparation");
    service.themeId = object.value(QStringLiteral("themeId")).toString();
    service.notes = object.value(QStringLiteral("notes")).toString();
    const QJsonArray itemArray = object.value(QStringLiteral("items")).toArray();
    for (const QJsonValue &value : itemArray)
        service.items.append(ServiceItem::fromJson(value.toObject()));
    return service;
}

int Service::indexOfItem(const QString &itemId) const
{
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i).id == itemId)
            return i;
    }
    return -1;
}

int Service::totalSlides() const
{
    int total = 0;
    for (const ServiceItem &item : items)
        total += int(item.slides.size());
    return total;
}

QString serviceStatusLabel(const QString &status)
{
    if (status == QLatin1String("live"))
        return tr("En cours");
    if (status == QLatin1String("done"))
        return tr("Terminé");
    return tr("En préparation");
}

QStringList normalizeTags(const QStringList &tags)
{
    QStringList kept;
    for (const QString &tag : tags) {
        const QString clean = tag.simplified();
        if (clean.isEmpty())
            continue;
        bool known = false;
        for (const QString &existing : std::as_const(kept))
            known = known || existing.compare(clean, Qt::CaseInsensitive) == 0;
        if (!known)
            kept << clean;
    }
    return kept;
}

QString itemKindLabel(const QString &kind)
{
    if (kind == QLatin1String("section"))
        return tr("Section");
    if (kind == QLatin1String("song"))
        return tr("Chant");
    if (kind == QLatin1String("bible"))
        return tr("Passage biblique");
    if (kind == QLatin1String("announcement"))
        return tr("Annonce");
    if (kind == QLatin1String("media"))
        return tr("Média");
    if (kind == QLatin1String("countdown"))
        return tr("Compte à rebours");
    if (kind == QLatin1String("title"))
        return tr("Titre");
    if (kind == QLatin1String("presentation"))
        return tr("Présentation");
    if (kind == QLatin1String("sequence"))
        return tr("Séquence");
    return tr("Élément libre");
}

} // namespace lyne
