#include "app/BibleDesk.h"

#include "app/StudioController.h"
#include "core/Journal.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/TextFit.h"

#include <QJsonArray>
#include <algorithm>
#include <QJsonObject>

namespace lyne {

namespace {

const QString kCategory = QStringLiteral("bible");

QString text(const QVariantMap &map, const char *key)
{
    return map.value(QLatin1String(key)).toString();
}

} // namespace

BibleDesk::BibleDesk(Library *library, StudioController *studio, LiveSession *live, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_studio(studio)
    , m_live(live)
{
    m_search = new BibleSearch(m_library->database().filePath(), this);
    connect(m_search, &BibleSearch::finished, this, &BibleDesk::onSearchFinished);
    connect(m_library, &Library::bibleChanged, this, &BibleDesk::onLibraryChanged);
    // Le verset à l'antenne se recalcule quand l'antenne ou le passage affiché change.
    connect(m_live, &LiveSession::changed, this, &BibleDesk::liveVersesChanged);
    connect(this, &BibleDesk::resultChanged, this, &BibleDesk::liveVersesChanged);

    m_typing.setSingleShot(true);
    m_typing.setInterval(140);
    connect(&m_typing, &QTimer::timeout, this, &BibleDesk::startSearch);

    if (m_library->isOpen()) {
        m_options = SlideBuilder::Options::fromJson(m_library->settingObject(QStringLiteral("bible.layout"))).toJson().toVariantMap();
        const QJsonObject desk = m_library->settingObject(QStringLiteral("bible.desk"));
        m_translationId = desk.value(QStringLiteral("translation")).toString();
        m_searchEverywhere = desk.value(QStringLiteral("everywhere")).toBool();
        m_liveTarget = m_library->setting(QStringLiteral("bible.liveTarget")) == QLatin1String("band") ? QStringLiteral("band") : QStringLiteral("full");
        for (const QJsonValue &id : desk.value(QStringLiteral("compare")).toArray())
            m_compareIds << id.toString();
        loadShelves();
        onLibraryChanged();
    } else {
        m_options = SlideBuilder::Options().toJson().toVariantMap();
    }
}

// --- Traductions ---------------------------------------------------------------------------------------

void BibleDesk::onLibraryChanged()
{
    // Une traduction a été importée ou retirée : l'index de recherche est à relire, et la traduction
    // choisie doit encore exister.
    m_search->invalidate();
    const QList<BibleTranslation> all = m_library->translations();
    bool known = false;
    QStringList ids;
    for (const BibleTranslation &translation : all) {
        ids << translation.id;
        known = known || translation.id == m_translationId;
    }
    if (!known)
        m_translationId = all.isEmpty() ? QString() : all.constFirst().id;
    QStringList compare;
    for (const QString &id : std::as_const(m_compareIds)) {
        if (ids.contains(id) && id != m_translationId)
            compare << id;
    }
    m_compareIds = compare;
    m_translation = m_translationId.isEmpty() ? BibleTranslation() : m_library->translation(m_translationId);
    emit translationChanged();
    refresh();
}

void BibleDesk::setTranslationId(const QString &id)
{
    if (id == m_translationId || m_library->translation(id).id.isEmpty())
        return;
    m_translationId = id;
    m_compareIds.removeAll(id);
    m_translation = m_library->translation(id);
    QJsonObject desk = m_library->settingObject(QStringLiteral("bible.desk"));
    desk.insert(QStringLiteral("translation"), id);
    desk.insert(QStringLiteral("compare"), QJsonArray::fromStringList(m_compareIds));
    m_library->setSettingObject(QStringLiteral("bible.desk"), desk);
    emit translationChanged();
    refresh();
}

QVariantMap BibleDesk::translationInfo() const
{
    if (m_translation.id.isEmpty())
        return {};
    return {
        { QStringLiteral("translationId"), m_translation.id },
        { QStringLiteral("name"), m_translation.name },
        { QStringLiteral("abbreviation"), m_translation.abbreviation },
        { QStringLiteral("language"), m_translation.language },
        { QStringLiteral("rightsStatus"), m_translation.provenance.rightsStatus },
        { QStringLiteral("rightsLabel"), rightsStatusLabel(m_translation.provenance.rightsStatus) },
        { QStringLiteral("source"), m_translation.provenance.source },
        { QStringLiteral("license"), m_translation.provenance.license },
        { QStringLiteral("verseCount"), m_translation.verseCount },
        { QStringLiteral("bookCount"), int(m_translation.books.size()) },
    };
}

QVariantList BibleDesk::books() const
{
    QVariantList list;
    for (const BibleBook &book : m_translation.books) {
        list.append(QVariantMap {
            { QStringLiteral("number"), book.number },
            { QStringLiteral("name"), book.name.isEmpty() ? bibleBookName(book.number) : book.name },
            { QStringLiteral("chapters"), book.chapterCount },
            { QStringLiteral("testament"), book.number <= 39 ? QStringLiteral("old") : QStringLiteral("new") },
        });
    }
    return list;
}

// --- Demande -----------------------------------------------------------------------------------------------

void BibleDesk::setQuery(const QString &value)
{
    if (value == m_query)
        return;
    m_query = value;
    emit queryChanged();
    refresh();
}

QList<BibleVerse> BibleDesk::versesOf(const Library *library, const QString &translationId, const BiblePassage &passage)
{
    QList<BibleVerse> verses;
    for (const BibleSpan &span : passage.spans)
        verses += library->versesBetween(translationId, passage.book, span.chapterFrom, span.verseFrom, span.chapterTo, span.verseTo);
    return verses;
}

QVariantMap BibleDesk::verseMap(const BibleVerse &verse, const BibleTranslation &translation) const
{
    return {
        { QStringLiteral("chapter"), verse.chapter },
        { QStringLiteral("verse"), verse.verse },
        { QStringLiteral("text"), verse.text },
        { QStringLiteral("reference"), formatVerseRange(verse, verse, &translation) },
    };
}

void BibleDesk::refresh()
{
    m_typing.stop();
    m_previewReady = false;
    m_preview.clear();
    m_passage = {};
    m_verses.clear();
    m_passageMap.clear();
    m_comparison.clear();
    m_error.clear();

    const auto clearSearch = [this] {
        ++m_request;   // une recherche en cours ne rendra plus rien
        const bool had = !m_results.isEmpty() || m_searching || m_resultTotal != 0;
        m_results.clear();
        m_resultTotal = 0;
        m_searching = false;
        if (had)
            emit searchChanged();
    };

    const QString wanted = m_query.simplified();
    if (wanted.isEmpty() || m_translation.id.isEmpty()) {
        m_mode = QStringLiteral("empty");
        if (m_translation.id.isEmpty() && !wanted.isEmpty())
            m_error = tr("Importez d'abord une traduction biblique que votre organisation a le droit d'utiliser.");
        clearSearch();
        emit resultChanged();
        emit shelvesChanged();
        return;
    }

    const BiblePassageParse parsed = parseBiblePassage(wanted);
    if (parsed.error.isEmpty()) {
        clearSearch();
        if (parsed.passage.bookOnly()) {
            // Un livre seul : on l'ouvre pour le parcourir.
            const BibleBook *book = m_translation.book(parsed.passage.book);
            if (!book) {
                m_mode = QStringLiteral("error");
                m_error = tr("« %1 » ne figure pas dans la traduction %2.").arg(bibleBookName(parsed.passage.book), m_translation.abbreviation);
            } else {
                m_mode = QStringLiteral("book");
                m_passage = parsed.passage;
                m_passageMap = {
                    { QStringLiteral("book"), book->number },
                    { QStringLiteral("bookName"), bibleBookName(book->number, &m_translation) },
                    { QStringLiteral("chapters"), book->chapterCount },
                };
            }
        } else {
            const QList<BibleVerse> verses = versesOf(m_library, m_translation.id, parsed.passage);
            if (verses.isEmpty()) {
                m_mode = QStringLiteral("error");
                m_error = tr("« %1 » ne figure pas dans la traduction %2.")
                              .arg(formatBiblePassage(parsed.passage, &m_translation), m_translation.abbreviation);
            } else {
                m_mode = QStringLiteral("passage");
                buildPassage(parsed.passage, verses);
            }
        }
        emit resultChanged();
        emit shelvesChanged();
        return;
    }

    // Ce n'est pas une référence : on cherche ces mots dans le texte, une fois la frappe posée.
    m_mode = QStringLiteral("search");
    m_error = parsed.error;
    const bool was = m_searching;
    m_searching = true;
    if (!was)
        emit searchChanged();
    emit resultChanged();
    emit shelvesChanged();
    m_typing.start();
}

void BibleDesk::buildPassage(const BiblePassage &passage, const QList<BibleVerse> &verses)
{
    m_passage = passage;
    m_verses = verses;
    const BibleVerse &first = verses.constFirst();
    const BibleVerse &last = verses.constLast();
    const bool single = passage.spans.size() == 1;
    const QString reference = single && passage.spans.constFirst().verseFrom > 0 ? formatVerseRange(first, last, &m_translation)
                                                                                : formatBiblePassage(passage, &m_translation);
    QVariantList list;
    for (const BibleVerse &verse : verses)
        list.append(verseMap(verse, m_translation));

    // Le contexte : deux versets avant et après, dans le même livre, pour lire la phrase entière.
    QVariantList before;
    QVariantList after;
    if (single) {
        for (const BibleVerse &verse : m_library->versesBetween(m_translation.id, first.book, first.chapter, qMax(1, first.verse - 2),
                                                                first.chapter, first.verse - 1)) {
            if (first.verse > 1)
                before.append(verseMap(verse, m_translation));
        }
        for (const BibleVerse &verse : m_library->versesBetween(m_translation.id, last.book, last.chapter, last.verse + 1, last.chapter,
                                                                last.verse + 2))
            after.append(verseMap(verse, m_translation));
    }

    // Un chapitre absent de la traduction ne compte pas : on ne propose que ce qui peut se lire.
    const QList<int> sizes = m_library->chapterVerseCounts(m_translation.id, first.book);
    bool earlierChapter = false;
    for (int chapter = 1; chapter < first.chapter; ++chapter)
        earlierChapter = earlierChapter || sizes.value(chapter - 1) > 0;
    bool laterChapter = false;
    for (int chapter = last.chapter + 1; chapter <= sizes.size(); ++chapter)
        laterChapter = laterChapter || sizes.value(chapter - 1) > 0;
    const bool hasPrevious = single && (first.verse > 1 || earlierChapter);
    const bool hasNext = single && (last.verse < sizes.value(last.chapter - 1) || laterChapter);

    m_passageMap = {
        { QStringLiteral("reference"), reference },
        { QStringLiteral("abbreviation"), m_translation.abbreviation },
        { QStringLiteral("book"), first.book },
        { QStringLiteral("bookName"), bibleBookName(first.book, &m_translation) },
        { QStringLiteral("chapter"), first.chapter },
        { QStringLiteral("verses"), list },
        { QStringLiteral("verseCount"), int(verses.size()) },
        { QStringLiteral("before"), before },
        { QStringLiteral("after"), after },
        { QStringLiteral("canStep"), single },
        { QStringLiteral("hasPrevious"), hasPrevious },
        { QStringLiteral("hasNext"), hasNext },
        { QStringLiteral("hasPreviousChapter"), earlierChapter },
        { QStringLiteral("hasNextChapter"), laterChapter },
        { QStringLiteral("wholeChapter"), single && passage.spans.constFirst().verseFrom == 0 },
    };

    // Les autres traductions choisies, côte à côte : le même passage, tel que chacune le donne.
    for (const QString &id : std::as_const(m_compareIds)) {
        const BibleTranslation other = m_library->translation(id);
        if (other.id.isEmpty())
            continue;
        QVariantList otherVerses;
        for (const BibleVerse &verse : versesOf(m_library, id, passage))
            otherVerses.append(verseMap(verse, other));
        m_comparison.append(QVariantMap {
            { QStringLiteral("translationId"), other.id },
            { QStringLiteral("name"), other.name },
            { QStringLiteral("abbreviation"), other.abbreviation },
            { QStringLiteral("rightsLabel"), rightsStatusLabel(other.provenance.rightsStatus) },
            { QStringLiteral("verses"), otherVerses },
            { QStringLiteral("missing"), otherVerses.isEmpty() },
        });
    }
}

// --- Recherche par mots -------------------------------------------------------------------------------------

void BibleDesk::setSearchEverywhere(bool everywhere)
{
    if (everywhere == m_searchEverywhere)
        return;
    m_searchEverywhere = everywhere;
    QJsonObject desk = m_library->settingObject(QStringLiteral("bible.desk"));
    desk.insert(QStringLiteral("everywhere"), everywhere);
    m_library->setSettingObject(QStringLiteral("bible.desk"), desk);
    emit optionsChanged();
    if (m_mode == QLatin1String("search"))
        refresh();
}

void BibleDesk::startSearch()
{
    if (m_mode != QLatin1String("search"))
        return;
    QStringList ids { m_translation.id };
    if (m_searchEverywhere) {
        for (const BibleTranslation &translation : m_library->translations()) {
            if (!ids.contains(translation.id))
                ids << translation.id;
        }
    }
    m_request = m_search->search(m_query, ids, kResultLimit);
}

void BibleDesk::onSearchFinished(int request, const QList<BibleHit> &hits, int total, int elapsedMs)
{
    if (request != m_request || m_mode != QLatin1String("search"))
        return;   // la demande a changé entre-temps
    const QStringList terms = BibleIndex::terms(m_query);
    QHash<QString, BibleTranslation> translations;
    m_results.clear();
    for (const BibleHit &hit : hits) {
        if (!translations.contains(hit.translationId))
            translations.insert(hit.translationId, m_library->translation(hit.translationId));
        const BibleTranslation &translation = translations[hit.translationId];
        const BibleVerse verse { hit.book, hit.chapter, hit.verse, hit.text };
        m_results.append(QVariantMap {
            { QStringLiteral("translationId"), hit.translationId },
            { QStringLiteral("abbreviation"), translation.abbreviation },
            { QStringLiteral("reference"), formatVerseRange(verse, verse, &translation) },
            { QStringLiteral("text"), hit.text },
            { QStringLiteral("rich"), BibleIndex::highlight(hit.text, terms) },
        });
    }
    m_resultTotal = total;
    m_searchMs = elapsedMs;
    m_searching = false;
    emit searchChanged();
}

// --- Comparaison et mise en page ----------------------------------------------------------------------------

void BibleDesk::setCompareIds(const QStringList &ids)
{
    QStringList kept;
    for (const QString &id : ids) {
        if (id != m_translationId && !kept.contains(id) && !m_library->translation(id).id.isEmpty())
            kept << id;
    }
    if (kept == m_compareIds)
        return;
    m_compareIds = kept;
    QJsonObject desk = m_library->settingObject(QStringLiteral("bible.desk"));
    desk.insert(QStringLiteral("compare"), QJsonArray::fromStringList(kept));
    m_library->setSettingObject(QStringLiteral("bible.desk"), desk);
    refresh();
}

void BibleDesk::toggleCompare(const QString &translationId)
{
    QStringList ids = m_compareIds;
    if (ids.contains(translationId))
        ids.removeAll(translationId);
    else
        ids << translationId;
    setCompareIds(ids);
}

QVariantMap BibleDesk::options() const
{
    return m_options;
}

SlideBuilder::Options BibleDesk::layout() const
{
    return SlideBuilder::Options::fromJson(QJsonObject::fromVariantMap(m_options));
}

void BibleDesk::setOption(const QString &key, const QVariant &value)
{
    if (!m_options.contains(key) || m_options.value(key) == value)
        return;
    QVariantMap changed = m_options;
    changed.insert(key, value);
    // Les valeurs passent par les bornes de la mise en page : rien d'aberrant n'est gardé.
    m_options = SlideBuilder::Options::fromJson(QJsonObject::fromVariantMap(changed)).toJson().toVariantMap();
    // Pendant une reprise, les réglages ne valent que pour le passage repris.
    if (m_editingId.isEmpty())
        m_library->setSettingObject(QStringLiteral("bible.layout"), QJsonObject::fromVariantMap(m_options));
    m_previewReady = false;
    emit optionsChanged();
    emit resultChanged();
}

ServiceItem BibleDesk::currentItem() const
{
    if (m_mode != QLatin1String("passage") || m_verses.isEmpty())
        return {};
    return m_studio->buildScripture(m_translation, m_passage, m_verses, layout());
}

QVariantMap BibleDesk::readability() const
{
    const ServiceItem item = currentItem();
    if (item.slides.isEmpty())
        return {};
    const QJsonObject style = m_live->themeStyleFor(item);
    const TextFit::Frame frame = TextFit::scriptureFrame(style, layout());
    const int overflowing = TextFit::overflowingSlides(item.slides, style);
    const OutputScreen screen = m_outputProbe ? m_outputProbe() : OutputScreen();
    // La scène de 1920 × 1080 est mise à l'échelle de l'écran, sans déformation.
    const double scale = screen.pixels.isEmpty() ? 1.0 : qMin(screen.pixels.width() / 1920.0, screen.pixels.height() / 1080.0);
    const int onScreen = qRound(frame.size * scale);

    QString text = screen.pixels.isEmpty()
        ? tr("Texte à %1 px sur la scène de 1920 × 1080 ; aucun écran n'est attribué à l'Assemblée.").arg(frame.size)
        : tr("Texte à %1 px sur l'écran de l'Assemblée « %2 » (%3 × %4).").arg(onScreen).arg(screen.name)
              .arg(screen.pixels.width()).arg(screen.pixels.height());
    text += QLatin1Char(' ') + (overflowing == 0 ? tr("Aucune diapositive réduite.")
                                                 : tr("%n diapositive(s) réduite(s) : un mot ne tient pas dans la largeur.", "", overflowing));
    return {
        { QStringLiteral("size"), frame.size },
        { QStringLiteral("screenName"), screen.name },
        { QStringLiteral("screenWidth"), screen.pixels.width() },
        { QStringLiteral("screenHeight"), screen.pixels.height() },
        { QStringLiteral("sizeOnScreen"), onScreen },
        { QStringLiteral("slideCount"), int(item.slides.size()) },
        { QStringLiteral("overflowing"), overflowing },
        { QStringLiteral("text"), text },
    };
}

QVariantList BibleDesk::previewSlides() const
{
    if (!m_previewReady) {
        const ServiceItem item = currentItem();
        m_preview = item.slides.isEmpty() ? QVariantList() : m_live->previewSlides(item);
        m_previewReady = true;
    }
    return m_preview;
}

// --- Parcours ---------------------------------------------------------------------------------------------------

QVariantList BibleDesk::chapterSizes(int book) const
{
    QVariantList sizes;
    for (const int size : m_library->chapterVerseCounts(m_translation.id, book))
        sizes.append(size);
    return sizes;
}

QVariantList BibleDesk::chapterVerses(int book, int chapter) const
{
    QVariantList list;
    for (const BibleVerse &verse : m_library->versesBetween(m_translation.id, book, chapter, 0, chapter, 0))
        list.append(verseMap(verse, m_translation));
    return list;
}

QString BibleDesk::referenceOf(int book, int chapter, int verseFrom, int verseTo) const
{
    BiblePassage passage;
    passage.book = book;
    if (chapter > 0)
        passage.spans.append({ chapter, verseFrom, chapter, verseFrom > 0 ? qMax(verseFrom, verseTo) : 0 });
    return formatBiblePassage(passage, &m_translation);
}

// --- Navigation ---------------------------------------------------------------------------------------------------

void BibleDesk::step(int direction)
{
    if (m_mode != QLatin1String("passage") || m_passage.spans.size() != 1 || m_verses.isEmpty() || direction == 0)
        return;
    const BibleVerse first = m_verses.constFirst();
    const BibleVerse last = m_verses.constLast();
    const QList<int> sizes = m_library->chapterVerseCounts(m_translation.id, first.book);
    const int count = first.chapter == last.chapter ? last.verse - first.verse + 1 : 1;

    int chapter = 0;
    int from = 0;
    int to = 0;
    if (direction > 0) {
        chapter = last.chapter;
        from = last.verse + 1;
        if (from > sizes.value(chapter - 1)) {
            // Chapitre suivant présent dans la traduction ; à la fin du livre, on reste où l'on est.
            do {
                ++chapter;
            } while (chapter <= sizes.size() && sizes.value(chapter - 1) == 0);
            if (chapter > sizes.size())
                return;
            from = 1;
        }
        to = qMin(from + count - 1, sizes.value(chapter - 1));
    } else {
        chapter = first.chapter;
        to = first.verse - 1;
        if (to < 1) {
            do {
                --chapter;
            } while (chapter >= 1 && sizes.value(chapter - 1) == 0);
            if (chapter < 1)
                return;   // début du livre
            to = sizes.value(chapter - 1);
        }
        from = qMax(1, to - count + 1);
    }
    if (to < 1 || from < 1)
        return;
    setQuery(referenceOf(first.book, chapter, from, to));
}

void BibleDesk::stepChapter(int direction)
{
    if ((m_mode != QLatin1String("passage") && m_mode != QLatin1String("book")) || direction == 0)
        return;
    const int book = m_passage.book;
    const int current = m_verses.isEmpty() ? 0 : (direction > 0 ? m_verses.constLast().chapter : m_verses.constFirst().chapter);
    const QList<int> sizes = m_library->chapterVerseCounts(m_translation.id, book);
    int chapter = current;
    do {
        chapter += direction > 0 ? 1 : -1;
    } while (chapter >= 1 && chapter <= sizes.size() && sizes.value(chapter - 1) == 0);
    if (chapter < 1 || chapter > sizes.size())
        return;
    setQuery(referenceOf(book, chapter));
}

void BibleDesk::extend(int verses)
{
    if (m_mode != QLatin1String("passage") || m_passage.spans.size() != 1 || m_verses.isEmpty() || verses == 0)
        return;
    const BibleVerse first = m_verses.constFirst();
    const BibleVerse last = m_verses.constLast();
    if (first.chapter != last.chapter)
        return;
    const int size = m_library->chapterVerseCounts(m_translation.id, first.book).value(first.chapter - 1);
    const int to = qBound(first.verse, last.verse + verses, size);
    if (to != last.verse)
        setQuery(referenceOf(first.book, first.chapter, first.verse, to));
}

// --- Vers le déroulé et l'antenne ---------------------------------------------------------------------------------

QVariantMap BibleDesk::addToRundown()
{
    const ServiceItem item = currentItem();
    if (item.slides.isEmpty())
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), tr("Aucun passage à ajouter : saisissez une référence.") } };
    const int index = m_studio->addBuiltItem(item);
    if (index < 0)
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), tr("Ouvrez ou créez d'abord un service.") } };
    remember(item.title);
    logInfo(kCategory, tr("Passage ajouté au déroulé : %1 (%2).").arg(item.title, m_translation.abbreviation));
    return { { QStringLiteral("ok"), true }, { QStringLiteral("index"), index },
             { QStringLiteral("message"), tr("« %1 » ajouté au déroulé.").arg(item.title) } };
}

QVariantMap BibleDesk::sendLive()
{
    const ServiceItem item = currentItem();
    if (item.slides.isEmpty())
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), tr("Aucun passage à envoyer : saisissez une référence.") } };
    // Juste après ce qui est à l'antenne : l'ordre du déroulé reste celui du culte.
    if (m_live->isOnAir() && m_live->liveItem() >= 0)
        m_live->selectItem(m_live->liveItem());
    const int index = m_studio->addBuiltItem(item);
    if (index < 0)
        return { { QStringLiteral("ok"), false }, { QStringLiteral("message"), tr("Ouvrez ou créez d'abord un service.") } };
    const bool band = m_liveTarget == QLatin1String("band");
    const bool live = band ? m_live->showBand(index, 0) : m_live->goToItem(index);
    remember(item.title);
    logInfo(kCategory, (band ? tr("Passage envoyé en bandeau depuis l'espace Bible : %1 (%2).")
                             : tr("Passage envoyé à l'antenne depuis l'espace Bible : %1 (%2)."))
                           .arg(item.title, m_translation.abbreviation));
    emit liveVersesChanged();
    return { { QStringLiteral("ok"), live }, { QStringLiteral("index"), index },
             { QStringLiteral("message"), live ? (band ? tr("« %1 » en bandeau à l'antenne.") : tr("« %1 » est à l'antenne.")).arg(item.title)
                                               : tr("« %1 » est au déroulé, mais n'a pas pu passer à l'antenne.").arg(item.title) } };
}

namespace {
// La diapositive d'un passage qui porte ce verset (d'après son « verseRange ») ; −1 sinon.
int slideOfVerse(const ServiceItem &item, int chapter, int verse)
{
    const auto position = [](int c, int v) { return c * 1000 + v; };
    for (qsizetype i = 0; i < item.slides.size(); ++i) {
        const QJsonObject range = item.slides.at(i).content.value(QStringLiteral("verseRange")).toObject();
        if (range.isEmpty())
            continue;
        const int from = position(range.value(QStringLiteral("chapter")).toInt(), range.value(QStringLiteral("verse")).toInt());
        const int to = position(range.value(QStringLiteral("toChapter")).toInt(), range.value(QStringLiteral("toVerse")).toInt());
        if (position(chapter, verse) >= from && position(chapter, verse) <= to)
            return int(i);
    }
    return -1;
}
} // namespace

int BibleDesk::readingItemIndex(const ServiceItem &built) const
{
    const auto &items = m_live->serviceItems();
    const auto same = [&](const ServiceItem &item) {
        return item.kind == QLatin1String("bible")
            && item.payload.value(QStringLiteral("translationId")) == built.payload.value(QStringLiteral("translationId"))
            && item.payload.value(QStringLiteral("reference")) == built.payload.value(QStringLiteral("reference"))
            && item.payload.value(QStringLiteral("layout")) == built.payload.value(QStringLiteral("layout"))
            // Un passage d'une version antérieure ne dit pas quels versets portent ses diapositives : on en ajoute un neuf.
            && !item.slides.isEmpty() && item.slides.constFirst().content.contains(QStringLiteral("verseRange"));
    };
    const int live = m_live->liveItem();
    if (live >= 0 && live < items.size() && same(items.at(live)))
        return live;
    for (qsizetype i = items.size() - 1; i >= 0; --i) {
        if (same(items.at(i)))
            return int(i);
    }
    return -1;
}

QVariantMap BibleDesk::sendVerseLive(int chapter, int verse)
{
    const auto fail = [](const QString &message) { return QVariantMap { { QStringLiteral("ok"), false }, { QStringLiteral("message"), message } }; };
    if (m_mode != QLatin1String("passage") || m_verses.isEmpty())
        return fail(tr("Aucun passage affiché."));
    const int book = m_verses.constFirst().book;
    const bool shown = std::any_of(m_verses.cbegin(), m_verses.cend(), [&](const BibleVerse &v) { return v.chapter == chapter && v.verse == verse; });
    if (!shown)
        setQuery(referenceOf(book, chapter));   // verset du contexte : on lit désormais son chapitre
    const ServiceItem built = currentItem();
    if (built.slides.isEmpty())
        return fail(tr("Ce verset n'est pas dans la traduction choisie."));
    int index = readingItemIndex(built);
    if (index < 0) {
        if (m_live->isOnAir() && m_live->liveItem() >= 0)
            m_live->selectItem(m_live->liveItem());
        index = m_studio->addBuiltItem(built);
        if (index < 0)
            return fail(tr("Ouvrez ou créez d'abord un service."));
        remember(built.title);
    }
    const int slide = slideOfVerse(m_live->serviceItems().at(index), chapter, verse);
    if (slide < 0)
        return fail(tr("Ce verset n'a pas de diapositive dans ce passage."));
    const bool band = m_liveTarget == QLatin1String("band");
    const bool live = band ? m_live->showBand(index, slide) : m_live->goTo(index, slide);
    const QString reference = m_live->serviceItems().at(index).slides.at(slide).label;
    logInfo(kCategory, (band ? tr("Verset envoyé en bandeau d'un clic : %1 (%2).") : tr("Verset envoyé à l'antenne d'un clic : %1 (%2)."))
                           .arg(reference, m_translation.abbreviation));
    emit liveVersesChanged();
    return { { QStringLiteral("ok"), live }, { QStringLiteral("index"), index }, { QStringLiteral("slide"), slide },
             { QStringLiteral("message"), live ? (band ? tr("%1 en bandeau à l'antenne.") : tr("%1 à l'antenne.")).arg(reference)
                                               : tr("%1 n'a pas pu passer à l'antenne.").arg(reference) } };
}

void BibleDesk::setLiveTarget(const QString &target)
{
    const QString value = target == QLatin1String("band") ? QStringLiteral("band") : QStringLiteral("full");
    if (value == m_liveTarget)
        return;
    m_liveTarget = value;
    if (m_library->isOpen())
        m_library->setSetting(QStringLiteral("bible.liveTarget"), value);
    emit liveTargetChanged();
    emit liveVersesChanged();
}

QVariantMap BibleDesk::liveVerses() const
{
    // En bandeau, le verset surligné est celui du bandeau ; sinon celui de la base.
    const bool band = m_liveTarget == QLatin1String("band");
    const int index = band ? m_live->bandItem() : m_live->liveItem();
    const int slideIndex = band ? m_live->bandSlideIndex() : m_live->liveSlide();
    const auto &items = m_live->serviceItems();
    if (index < 0 || index >= items.size() || items.at(index).kind != QLatin1String("bible"))
        return {};
    const ServiceItem &item = items.at(index);
    if (item.payload.value(QStringLiteral("translationId")).toString() != m_translation.id)
        return {};
    const Slide slide = item.slides.value(slideIndex);
    const QJsonObject range = slide.content.value(QStringLiteral("verseRange")).toObject();
    if (range.isEmpty() || m_verses.isEmpty() || item.payload.value(QStringLiteral("book")).toInt() != m_verses.constFirst().book)
        return {};
    return range.toVariantMap();
}

// --- Reprendre un passage du déroulé ------------------------------------------------------------------------------

QVariantMap BibleDesk::editing() const
{
    if (m_editingId.isEmpty())
        return {};
    return { { QStringLiteral("itemId"), m_editingId }, { QStringLiteral("title"), m_editingTitle } };
}

QVariantMap BibleDesk::editItem(int index)
{
    const auto fail = [](const QString &message) { return QVariantMap { { QStringLiteral("ok"), false }, { QStringLiteral("message"), message } }; };
    const auto &items = m_live->serviceItems();
    if (index < 0 || index >= items.size())
        return fail(tr("Élément introuvable dans le déroulé."));
    const ServiceItem &item = items.at(index);
    if (item.kind != QLatin1String("bible"))
        return fail(tr("Cet élément n'est pas un passage biblique."));
    const QString translationId = item.payload.value(QStringLiteral("translationId")).toString();
    if (m_library->translation(translationId).id.isEmpty())
        return fail(tr("La traduction de ce passage (%1) n'est plus installée sur ce poste.")
                        .arg(item.payload.value(QStringLiteral("abbreviation")).toString()));

    if (m_editingId.isEmpty())
        m_savedOptions = m_options;
    m_editingId = item.id;
    m_editingTitle = item.title;
    SlideBuilder::Options options = SlideBuilder::Options::fromJson(item.payload.value(QStringLiteral("layout")).toObject());
    options.themeId = item.themeId;
    m_options = options.toJson().toVariantMap();
    m_previewReady = false;
    emit optionsChanged();
    emit editingChanged();
    setTranslationId(translationId);
    setQuery(item.payload.value(QStringLiteral("reference")).toString());
    emit resultChanged();
    logInfo(kCategory, tr("Passage repris depuis le déroulé : %1.").arg(item.title));
    return { { QStringLiteral("ok"), true }, { QStringLiteral("message"), tr("« %1 » repris : modifiez-le, puis « Mettre à jour l'élément ».").arg(item.title) } };
}

QVariantMap BibleDesk::applyEdit()
{
    const auto fail = [](const QString &message) { return QVariantMap { { QStringLiteral("ok"), false }, { QStringLiteral("message"), message } }; };
    if (m_editingId.isEmpty())
        return fail(tr("Aucun passage repris."));
    const auto &items = m_live->serviceItems();
    int index = -1;
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i).id == m_editingId)
            index = i;
    }
    if (index < 0) {
        cancelEdit();
        return fail(tr("Le passage repris n'est plus dans le déroulé : ajoutez-le de nouveau."));
    }
    const ServiceItem built = currentItem();
    if (built.slides.isEmpty())
        return fail(tr("Aucun passage affiché : saisissez une référence."));

    // L'élément garde sa place, ses notes et son état ; un titre que l'on avait changé à la main est gardé.
    ServiceItem item = items.at(index);
    const bool generatedTitle = item.title == item.payload.value(QStringLiteral("generatedTitle")).toString(item.title);
    if (generatedTitle)
        item.title = built.title;
    item.slides = built.slides;
    item.payload = built.payload;
    item.themeId = built.themeId;
    if (!m_studio->replaceItem(index, item, tr("Mettre à jour le passage « %1 »").arg(item.title)))
        return fail(tr("La mise à jour a échoué : %1").arg(m_studio->lastDocumentError()));
    cancelEdit();
    remember(item.title);
    logInfo(kCategory, tr("Passage mis à jour dans le déroulé : %1 (%2).").arg(item.title, m_translation.abbreviation));
    const bool onAir = m_live->isOnAir() && m_live->liveItem() == index;
    return { { QStringLiteral("ok"), true }, { QStringLiteral("index"), index },
             { QStringLiteral("message"), onAir ? tr("« %1 » mis à jour ; il est à l'antenne : « Envoyer en direct » applique la modification.").arg(item.title)
                                                : tr("« %1 » mis à jour dans le déroulé.").arg(item.title) } };
}

void BibleDesk::cancelEdit()
{
    if (m_editingId.isEmpty())
        return;
    m_editingId.clear();
    m_editingTitle.clear();
    m_options = m_savedOptions;
    m_savedOptions.clear();
    m_previewReady = false;
    emit optionsChanged();
    emit editingChanged();
    emit resultChanged();
}

// --- Historique et favoris ------------------------------------------------------------------------------------------

void BibleDesk::loadShelves()
{
    const QJsonObject shelves = m_library->settingObject(QStringLiteral("bible.shelves"));
    m_history = shelves.value(QStringLiteral("history")).toArray().toVariantList();
    m_favorites = shelves.value(QStringLiteral("favorites")).toArray().toVariantList();
}

void BibleDesk::saveShelves()
{
    m_library->setSettingObject(QStringLiteral("bible.shelves"), {
        { QStringLiteral("history"), QJsonArray::fromVariantList(m_history) },
        { QStringLiteral("favorites"), QJsonArray::fromVariantList(m_favorites) },
    });
    emit shelvesChanged();
}

void BibleDesk::remember(const QString &referenceText)
{
    // Le plus récent en tête, sans doublon ; les plus anciens s'effacent d'eux-mêmes.
    for (qsizetype i = m_history.size() - 1; i >= 0; --i) {
        const QVariantMap entry = m_history.at(i).toMap();
        if (text(entry, "reference") == referenceText && text(entry, "translationId") == m_translation.id)
            m_history.removeAt(i);
    }
    m_history.prepend(QVariantMap {
        { QStringLiteral("reference"), referenceText },
        { QStringLiteral("translationId"), m_translation.id },
        { QStringLiteral("abbreviation"), m_translation.abbreviation },
    });
    while (m_history.size() > kHistorySize)
        m_history.removeLast();
    saveShelves();
}

bool BibleDesk::isFavorite() const
{
    const QString current = reference();
    if (current.isEmpty())
        return false;
    for (const QVariant &entry : m_favorites) {
        if (text(entry.toMap(), "reference") == current)
            return true;
    }
    return false;
}

void BibleDesk::toggleFavorite()
{
    const QString current = reference();
    if (current.isEmpty())
        return;
    if (isFavorite()) {
        removeFavorite(current);
        return;
    }
    // Un favori est une référence : il s'ouvre dans la traduction choisie le moment venu.
    m_favorites.append(QVariantMap {
        { QStringLiteral("reference"), current },
        { QStringLiteral("excerpt"), m_verses.isEmpty() ? QString() : m_verses.constFirst().text.left(90) },
    });
    saveShelves();
}

void BibleDesk::removeFavorite(const QString &referenceText)
{
    for (qsizetype i = m_favorites.size() - 1; i >= 0; --i) {
        if (text(m_favorites.at(i).toMap(), "reference") == referenceText)
            m_favorites.removeAt(i);
    }
    saveShelves();
}

void BibleDesk::clearHistory()
{
    m_history.clear();
    saveShelves();
}

} // namespace lyne
