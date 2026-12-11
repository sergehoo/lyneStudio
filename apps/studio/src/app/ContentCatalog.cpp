#include "app/ContentCatalog.h"

#include "app/StudioController.h"
#include "content/TitleTemplates.h"
#include "core/Journal.h"
#include "core/TextUtils.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QJsonArray>

#include <algorithm>

namespace lyne {

namespace {

QString markKey(const QString &kind, const QString &id)
{
    return kind + QLatin1Char(':') + id;
}

QString mediaKindLabel(const QString &kind)
{
    if (kind == QLatin1String("video"))
        return ContentCatalog::tr("Vidéo");
    if (kind == QLatin1String("audio"))
        return ContentCatalog::tr("Audio");
    if (kind == QLatin1String("image"))
        return ContentCatalog::tr("Image");
    return ContentCatalog::tr("Média");
}

} // namespace

ContentCatalog::ContentCatalog(Library *library, StudioController *studio, ServiceDocument *document, LiveSession *live, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_studio(studio)
    , m_document(document)
    , m_live(live)
{
    connect(m_library, &Library::songsChanged, this, &ContentCatalog::refresh);
    connect(m_library, &Library::mediaChanged, this, &ContentCatalog::refresh);
    connect(m_library, &Library::contentChanged, this, &ContentCatalog::refresh);
    if (m_library->isOpen())
        refresh();
}

QString ContentCatalog::kindLabel(const QString &kind)
{
    if (kind == QLatin1String("song"))
        return tr("Chant");
    if (kind == QLatin1String("media"))
        return tr("Média");
    if (kind == QLatin1String("item"))
        return tr("Élément gardé");
    if (kind == QLatin1String("template"))
        return tr("Modèle de titre");
    return tr("Contenu");
}

void ContentCatalog::setQuery(const QString &query)
{
    if (query == m_query)
        return;
    m_query = query;
    emit filterChanged();
    refresh();
}

void ContentCatalog::setKind(const QString &kind)
{
    static const QStringList known { QStringLiteral("all"), QStringLiteral("song"), QStringLiteral("media"), QStringLiteral("item"),
                                     QStringLiteral("template") };
    const QString wanted = known.contains(kind) ? kind : QStringLiteral("all");
    if (wanted == m_kind)
        return;
    m_kind = wanted;
    emit filterChanged();
    refresh();
}

void ContentCatalog::setFavoritesOnly(bool only)
{
    if (only == m_favoritesOnly)
        return;
    m_favoritesOnly = only;
    emit filterChanged();
    refresh();
}

void ContentCatalog::setTag(const QString &tag)
{
    const QString wanted = tag.simplified();
    if (wanted == m_tag)
        return;
    m_tag = wanted;
    emit filterChanged();
    refresh();
}

// Tout ce que la bibliothèque contient, avec le texte qui permet de le retrouver.
QList<ContentCatalog::Entry> ContentCatalog::collect() const
{
    QList<Entry> entries;
    for (const Song &song : m_library->songs()) {
        QStringList words { song.title, song.author, song.copyright };
        for (const SongSection &section : song.sections)
            words << section.label << section.text;
        entries.append({ QStringLiteral("song"), song.id, song.title,
                         song.author.isEmpty() ? tr("%n section(s)", nullptr, int(song.sections.size()))
                                               : tr("%1 · %n section(s)", nullptr, int(song.sections.size())).arg(song.author),
                         normalizeForSearch(words.join(QLatin1Char(' '))), song.provenance.rightsStatus, {}, true });
    }
    for (const MediaAsset &asset : m_library->media()) {
        entries.append({ QStringLiteral("media"), asset.id, asset.name, mediaKindLabel(asset.kind) + (asset.exists() ? QString() : tr(" · fichier manquant")),
                         normalizeForSearch(asset.name + QLatin1Char(' ') + mediaKindLabel(asset.kind) + QLatin1Char(' ') + asset.provenance.source),
                         asset.provenance.rightsStatus, {}, true });
    }
    for (const SavedItem &saved : m_library->savedItems()) {
        QStringList words { saved.item.title, itemKindLabel(saved.item.kind) };
        for (const Slide &slide : saved.item.slides) {
            words << slide.label;
            for (const QJsonValue &object : slide.content.value(QStringLiteral("objects")).toArray())
                words << object.toObject().value(QStringLiteral("text")).toString();
        }
        entries.append({ QStringLiteral("item"), saved.id, saved.item.title,
                         tr("%1 · %n diapositive(s)", nullptr, int(saved.item.slides.size())).arg(itemKindLabel(saved.item.kind)),
                         normalizeForSearch(words.join(QLatin1Char(' '))), saved.provenance.rightsStatus, saved.item.kind, true });
    }
    for (const TitleTemplate &model : titleTemplates()) {
        entries.append({ QStringLiteral("template"), model.id, model.name, titleCategoryLabel(model.category) + QStringLiteral(" · ") + model.description,
                         normalizeForSearch(model.name + QLatin1Char(' ') + model.description + QLatin1Char(' ') + titleCategoryLabel(model.category)),
                         QStringLiteral("owned"), {}, false });
    }
    return entries;
}

QVariantMap ContentCatalog::toMap(const Entry &entry, const ContentMark &mark) const
{
    return {
        { QStringLiteral("key"), markKey(entry.kind, entry.id) },
        { QStringLiteral("kind"), entry.kind },
        { QStringLiteral("kindLabel"), entry.kind == QLatin1String("item") ? itemKindLabel(entry.itemKind) : kindLabel(entry.kind) },
        { QStringLiteral("id"), entry.id },
        { QStringLiteral("title"), entry.title },
        { QStringLiteral("subtitle"), entry.subtitle },
        { QStringLiteral("favorite"), mark.favorite },
        { QStringLiteral("tags"), mark.tags },
        { QStringLiteral("tagText"), mark.tags.join(QStringLiteral(", ")) },
        { QStringLiteral("language"), mark.language },
        { QStringLiteral("category"), mark.category },
        { QStringLiteral("rights"), entry.rights },
        { QStringLiteral("rightsLabel"), rightsStatusLabel(entry.rights) },
        { QStringLiteral("addable"), entry.addable },
        { QStringLiteral("kept"), entry.kind == QLatin1String("item") },
    };
}

void ContentCatalog::refresh()
{
    QHash<QString, ContentMark> marks;
    QHash<QString, int> tagCounts;
    QHash<QString, QString> tagSpelling;
    for (const ContentMark &mark : m_library->marks())
        marks.insert(markKey(mark.kind, mark.id), mark);

    const QStringList words = normalizeForSearch(m_query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QString wantedTag = normalizeForSearch(m_tag);
    QHash<QString, int> kindCounts;
    QVariantList results;
    for (const Entry &entry : collect()) {
        const ContentMark mark = marks.value(markKey(entry.kind, entry.id));
        for (const QString &tag : mark.tags) {
            const QString folded = normalizeForSearch(tag);
            ++tagCounts[folded];
            tagSpelling.insert(folded, tag);
        }

        // Les mots-clés, la langue et la catégorie se cherchent comme le reste.
        const QString searchable = entry.search + QLatin1Char(' ')
            + normalizeForSearch(mark.tags.join(QLatin1Char(' ')) + QLatin1Char(' ') + mark.language + QLatin1Char(' ') + mark.category);
        bool matches = true;
        for (const QString &word : words)
            matches = matches && searchable.contains(word);
        if (matches && m_favoritesOnly)
            matches = mark.favorite;
        if (matches && !wantedTag.isEmpty()) {
            bool tagged = false;
            for (const QString &tag : mark.tags)
                tagged = tagged || normalizeForSearch(tag) == wantedTag;
            matches = tagged;
        }
        if (!matches)
            continue;
        ++kindCounts[entry.kind];   // compté avant le filtre par type : les onglets disent ce qu'ils contiennent
        if (m_kind != QLatin1String("all") && entry.kind != m_kind)
            continue;
        results.append(toMap(entry, mark));
    }

    // Les favoris d'abord, puis par titre.
    std::stable_sort(results.begin(), results.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap left = a.toMap();
        const QVariantMap right = b.toMap();
        if (left.value(QStringLiteral("favorite")).toBool() != right.value(QStringLiteral("favorite")).toBool())
            return left.value(QStringLiteral("favorite")).toBool();
        return normalizeForSearch(left.value(QStringLiteral("title")).toString())
            < normalizeForSearch(right.value(QStringLiteral("title")).toString());
    });
    m_results = results;

    QList<QPair<QString, int>> ordered;
    for (auto it = tagCounts.constBegin(); it != tagCounts.constEnd(); ++it)
        ordered.append({ tagSpelling.value(it.key()), it.value() });
    std::sort(ordered.begin(), ordered.end(), [](const QPair<QString, int> &a, const QPair<QString, int> &b) {
        return a.second != b.second ? a.second > b.second : normalizeForSearch(a.first) < normalizeForSearch(b.first);
    });
    m_tags.clear();
    for (const auto &tag : std::as_const(ordered))
        m_tags.append(QVariantMap { { QStringLiteral("tag"), tag.first }, { QStringLiteral("count"), tag.second } });

    int everything = 0;
    for (const int count : std::as_const(kindCounts))
        everything += count;
    m_kinds = {
        QVariantMap { { QStringLiteral("kind"), QStringLiteral("all") }, { QStringLiteral("label"), tr("Tout") }, { QStringLiteral("count"), everything } },
        QVariantMap { { QStringLiteral("kind"), QStringLiteral("song") }, { QStringLiteral("label"), tr("Chants") },
                      { QStringLiteral("count"), kindCounts.value(QStringLiteral("song")) } },
        QVariantMap { { QStringLiteral("kind"), QStringLiteral("media") }, { QStringLiteral("label"), tr("Médias") },
                      { QStringLiteral("count"), kindCounts.value(QStringLiteral("media")) } },
        QVariantMap { { QStringLiteral("kind"), QStringLiteral("item") }, { QStringLiteral("label"), tr("Gardés") },
                      { QStringLiteral("count"), kindCounts.value(QStringLiteral("item")) } },
        QVariantMap { { QStringLiteral("kind"), QStringLiteral("template") }, { QStringLiteral("label"), tr("Modèles") },
                      { QStringLiteral("count"), kindCounts.value(QStringLiteral("template")) } },
    };
    emit resultsChanged();
}

QVariantMap ContentCatalog::entry(const QString &kind, const QString &id) const
{
    for (const Entry &candidate : collect()) {
        if (candidate.kind == kind && candidate.id == id)
            return toMap(candidate, m_library->mark(kind, id));
    }
    return {};
}

void ContentCatalog::toggleFavorite(const QString &kind, const QString &id)
{
    ContentMark mark = m_library->mark(kind, id);
    mark.favorite = !mark.favorite;
    m_library->saveMark(mark);
}

void ContentCatalog::setTags(const QString &kind, const QString &id, const QString &tags)
{
    ContentMark mark = m_library->mark(kind, id);
    mark.tags = normalizeTags(tags.split(QLatin1Char(','), Qt::SkipEmptyParts));
    m_library->saveMark(mark);
}

void ContentCatalog::setLanguage(const QString &kind, const QString &id, const QString &language)
{
    ContentMark mark = m_library->mark(kind, id);
    mark.language = language.simplified();
    m_library->saveMark(mark);
}

void ContentCatalog::setCategory(const QString &kind, const QString &id, const QString &category)
{
    ContentMark mark = m_library->mark(kind, id);
    mark.category = category.simplified();
    m_library->saveMark(mark);
}

QVariantMap ContentCatalog::addToRundown(const QString &kind, const QString &id)
{
    const auto answer = [](int index, const QString &message) {
        return QVariantMap { { QStringLiteral("ok"), index >= 0 }, { QStringLiteral("index"), index }, { QStringLiteral("message"), message } };
    };
    if (!m_document->isOpen())
        return answer(-1, tr("Ouvrez ou créez d'abord un service."));
    if (kind == QLatin1String("song"))
        return answer(m_studio->addSong(id), {});
    if (kind == QLatin1String("media"))
        return answer(m_studio->addMedia(id), {});
    if (kind == QLatin1String("item")) {
        const SavedItem saved = m_library->savedItem(id);
        if (saved.id.isEmpty())
            return answer(-1, tr("Cet élément n'est plus dans la bibliothèque."));
        // Une copie, avec ses propres identifiants : la retoucher dans un service ne change pas l'original gardé.
        ServiceItem copy = saved.item;
        copy.id = newId();
        for (Slide &slide : copy.slides)
            slide.id = newId();
        const int index = m_studio->addBuiltItem(copy);
        return answer(index, index >= 0 ? tr("« %1 » ajouté au déroulé.").arg(copy.title) : QString());
    }
    return answer(-1, tr("Un modèle se remplit dans l'onglet Titres avant d'être ajouté."));
}

QVariantMap ContentCatalog::keepRundownItem(int index)
{
    // La réponse est aussi dite à l'opérateur : le bouton « Garder » du déroulé n'a pas d'autre écho.
    const auto answer = [this](bool ok, const QString &id, const QString &message) {
        emit notice(ok ? QStringLiteral("info") : QStringLiteral("warning"), message);
        return QVariantMap { { QStringLiteral("ok"), ok }, { QStringLiteral("id"), id }, { QStringLiteral("message"), message } };
    };
    if (!m_document->isOpen() || index < 0 || index >= m_document->service().items.size())
        return answer(false, {}, tr("Sélectionnez d'abord un élément du déroulé."));
    const ServiceItem &item = m_document->service().items.at(index);
    if (item.kind == QLatin1String("section"))
        return answer(false, {}, tr("Une section n'a pas de diapositive : elle ne se garde pas."));
    if (item.kind == QLatin1String("song") || item.kind == QLatin1String("media"))
        return answer(false, {}, tr("Les chants et les médias sont déjà dans la bibliothèque : marquez-les en favori ou posez-leur des mots-clés."));
    if (item.slides.isEmpty())
        return answer(false, {}, tr("Cet élément n'a pas de diapositive."));

    SavedItem saved;
    saved.item = item;
    for (Slide &slide : saved.item.slides)
        slide.id = newId();
    // La provenance suit l'élément : un passage garde les droits déclarés pour sa traduction.
    saved.provenance.source = tr("Service « %1 »").arg(m_document->service().name);
    const QString rights = item.payload.value(QStringLiteral("rightsStatus")).toString();
    saved.provenance.rightsStatus = rights.isEmpty() ? QStringLiteral("owned") : rights;
    if (!m_library->saveItem(saved))
        return answer(false, {}, m_library->lastError());
    logInfo(QStringLiteral("bibliothèque"), tr("Élément gardé dans la bibliothèque : %1 (%2).").arg(item.title, itemKindLabel(item.kind)));
    return answer(true, saved.id, tr("« %1 » est gardé dans la bibliothèque (onglet Contenus).").arg(item.title));
}

bool ContentCatalog::removeKept(const QString &id)
{
    return m_library->deleteSavedItem(id);
}

} // namespace lyne
