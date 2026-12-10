#include "content/SlideBuilder.h"

#include "content/BuiltinThemes.h"

#include <QCoreApplication>

namespace lyne::SlideBuilder {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::SlideBuilder", text);
}

QJsonObject themeBackground()
{
    return { { QStringLiteral("type"), QStringLiteral("theme") } };
}

Slide makeSlide(const QString &layout, const QString &label, const QJsonArray &objects,
                const QJsonObject &background = themeBackground())
{
    Slide slide;
    slide.id = newId();
    slide.label = label;
    slide.content = {
        { QStringLiteral("layout"), layout },
        { QStringLiteral("background"), background },
        { QStringLiteral("objects"), objects },
    };
    return slide;
}

ServiceItem makeItem(const QString &kind, const QString &title)
{
    ServiceItem item;
    item.id = newId();
    item.kind = kind;
    item.title = title;
    return item;
}

QString formatDuration(int seconds)
{
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

QJsonObject textObject(const QString &role, const QString &text)
{
    return {
        { QStringLiteral("id"), newId() },
        { QStringLiteral("type"), QStringLiteral("text") },
        { QStringLiteral("role"), role },
        { QStringLiteral("text"), text },
    };
}

QList<QStringList> splitLines(const QStringList &lines, int maxLines)
{
    QList<QStringList> groups;
    if (lines.isEmpty())
        return groups;
    maxLines = qMax(1, maxLines);

    // Groupes de tailles voisines : 6 lignes pour 4 au plus donnent 3 + 3,
    // pas 4 + 2.
    const int count = int(lines.size());
    const int groupCount = (count + maxLines - 1) / maxLines;
    const int base = count / groupCount;
    int extra = count % groupCount;

    int index = 0;
    for (int g = 0; g < groupCount; ++g) {
        const int size = base + (extra > 0 ? 1 : 0);
        if (extra > 0)
            --extra;
        groups.append(lines.mid(index, size));
        index += size;
    }
    return groups;
}

QList<Slide> songSlides(const Song &song, const Options &options)
{
    QList<Slide> slides;
    const QList<SongSection> sections = song.orderedSections();

    for (const SongSection &section : sections) {
        const QStringList lines = section.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        const QList<QStringList> groups = splitLines(lines, options.maxLinesPerSlide);

        for (int g = 0; g < groups.size(); ++g) {
            const QString label = groups.size() > 1
                ? QStringLiteral("%1 (%2/%3)").arg(section.label).arg(g + 1).arg(groups.size())
                : section.label;
            QJsonArray objects { textObject(QStringLiteral("body"), groups.at(g).join(QLatin1Char('\n'))) };

            // Mention d'auteur et de droits sur la première diapositive du chant.
            if (slides.isEmpty()) {
                QStringList credits;
                if (!song.author.isEmpty())
                    credits << song.author;
                if (!song.copyright.isEmpty())
                    credits << song.copyright;
                if (!credits.isEmpty())
                    objects.append(textObject(QStringLiteral("caption"), credits.join(QStringLiteral(" · "))));
            }
            slides.append(makeSlide(QStringLiteral("lyrics"), label, objects));
        }
    }
    return slides;
}

QList<Slide> scriptureSlides(const BibleTranslation &translation, const BibleReference &reference,
                             const QList<BibleVerse> &verses, const Options &options)
{
    QList<Slide> slides;
    const int perSlide = qMax(1, options.versesPerSlide);

    int index = 0;
    while (index < verses.size()) {
        // On prend jusqu'à perSlide versets, moins si le texte devient trop long.
        QStringList parts;
        int charCount = 0;
        int first = verses.at(index).verse;
        int last = first;
        int taken = 0;
        while (index < verses.size() && taken < perSlide) {
            const BibleVerse &verse = verses.at(index);
            if (taken > 0 && charCount + verse.text.size() > options.maxScriptureChars)
                break;
            parts << QStringLiteral("%1 %2").arg(verse.verse).arg(verse.text);
            charCount += int(verse.text.size());
            last = verse.verse;
            ++taken;
            ++index;
        }

        BibleReference range = reference;
        range.verseFrom = first;
        range.verseTo = last;
        QString caption = formatBibleReference(range, &translation);
        if (!translation.abbreviation.isEmpty())
            caption += QStringLiteral(" — %1").arg(translation.abbreviation);

        slides.append(makeSlide(QStringLiteral("scripture"), formatBibleReference(range, &translation), {
            textObject(QStringLiteral("body"), parts.join(QLatin1Char(' '))),
            textObject(QStringLiteral("caption"), caption),
        }));
    }
    return slides;
}

Slide announcementSlide(const QString &title, const QString &body)
{
    QJsonArray objects;
    if (!title.isEmpty())
        objects.append(textObject(QStringLiteral("title"), title));
    if (!body.isEmpty())
        objects.append(textObject(QStringLiteral("body"), body));
    return makeSlide(QStringLiteral("announcement"), title.isEmpty() ? tr("Annonce") : title, objects);
}

Slide textSlide(const QString &body, const QString &label)
{
    return makeSlide(QStringLiteral("lyrics"), label.isEmpty() ? body.section(QLatin1Char('\n'), 0, 0).left(40) : label,
                     { textObject(QStringLiteral("body"), body) });
}

Slide mediaSlide(const MediaAsset &asset)
{
    return makeSlide(QStringLiteral("media"), asset.name, {}, {
        { QStringLiteral("type"), QStringLiteral("media") },
        { QStringLiteral("mediaId"), asset.id },
    });
}

Slide countdownSlide(int seconds, const QString &caption)
{
    QJsonArray objects {
        QJsonObject {
            { QStringLiteral("id"), newId() },
            { QStringLiteral("type"), QStringLiteral("countdown") },
            { QStringLiteral("role"), QStringLiteral("title") },
            { QStringLiteral("seconds"), qMax(0, seconds) },
        },
    };
    if (!caption.isEmpty())
        objects.append(textObject(QStringLiteral("body"), caption));
    return makeSlide(QStringLiteral("countdown"), tr("Compte à rebours %1").arg(formatDuration(qMax(0, seconds))), objects);
}

Slide blankSlide()
{
    return makeSlide(QStringLiteral("blank"), tr("Diapositive vide"), {});
}

ServiceItem sectionItem(const QString &title)
{
    return makeItem(QStringLiteral("section"), title.isEmpty() ? tr("Nouvelle section") : title);
}

ServiceItem songItem(const Song &song, const Options &options)
{
    ServiceItem item = makeItem(QStringLiteral("song"), song.title);
    item.payload = {
        { QStringLiteral("songId"), song.id },
        { QStringLiteral("author"), song.author },
        { QStringLiteral("copyright"), song.copyright },
        { QStringLiteral("rightsStatus"), song.provenance.rightsStatus },
    };
    item.slides = songSlides(song, options);
    return item;
}

ServiceItem scriptureItem(const BibleTranslation &translation, const BibleReference &reference,
                          const QList<BibleVerse> &verses, const Options &options)
{
    // Le titre reprend la plage réellement trouvée dans la traduction (une
    // demande « 16-99 » sur un chapitre de 36 versets s'affiche « 16-36 »).
    BibleReference shown = reference;
    if (!reference.wholeChapter() && !verses.isEmpty()) {
        shown.verseFrom = verses.constFirst().verse;
        shown.verseTo = verses.constLast().verse;
    }

    ServiceItem item = makeItem(QStringLiteral("bible"), formatBibleReference(shown, &translation));
    item.payload = {
        { QStringLiteral("translationId"), translation.id },
        { QStringLiteral("abbreviation"), translation.abbreviation },
        { QStringLiteral("book"), reference.book },
        { QStringLiteral("chapter"), reference.chapter },
        { QStringLiteral("verseFrom"), reference.verseFrom },
        { QStringLiteral("verseTo"), reference.verseTo },
        { QStringLiteral("rightsStatus"), translation.provenance.rightsStatus },
    };
    item.slides = scriptureSlides(translation, reference, verses, options);
    return item;
}

ServiceItem announcementItem(const QString &title, const QString &body)
{
    ServiceItem item = makeItem(QStringLiteral("announcement"), title.isEmpty() ? tr("Annonce") : title);
    item.themeId = themes::kAnnouncement;
    item.slides = { announcementSlide(title, body) };
    return item;
}

ServiceItem mediaItem(const MediaAsset &asset)
{
    ServiceItem item = makeItem(QStringLiteral("media"), asset.name);
    item.payload = {
        { QStringLiteral("mediaId"), asset.id },
        { QStringLiteral("mediaKind"), asset.kind },
        { QStringLiteral("autoplay"), true },
        { QStringLiteral("loop"), false },
    };
    item.durationSec = int(asset.durationMs / 1000);
    item.slides = { mediaSlide(asset) };
    return item;
}

ServiceItem countdownItem(int seconds, const QString &caption)
{
    ServiceItem item = makeItem(QStringLiteral("countdown"), tr("Compte à rebours %1").arg(formatDuration(qMax(0, seconds))));
    item.themeId = themes::kCountdown;
    item.payload = { { QStringLiteral("seconds"), qMax(0, seconds) } };
    item.durationSec = qMax(0, seconds);
    item.slides = { countdownSlide(seconds, caption) };
    return item;
}

ServiceItem freeItem(const QString &title)
{
    ServiceItem item = makeItem(QStringLiteral("free"), title.isEmpty() ? tr("Élément libre") : title);
    item.slides = { blankSlide() };
    return item;
}

} // namespace lyne::SlideBuilder
