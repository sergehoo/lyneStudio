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

QJsonObject Options::toJson() const
{
    return {
        { QStringLiteral("versesPerSlide"), versesPerSlide },
        { QStringLiteral("maxScriptureChars"), maxScriptureChars },
        { QStringLiteral("verseNumbers"), verseNumbers },
        { QStringLiteral("verseLineBreaks"), verseLineBreaks },
        { QStringLiteral("showReference"), showReference },
        { QStringLiteral("showAbbreviation"), showAbbreviation },
        { QStringLiteral("themeId"), themeId },
    };
}

Options Options::fromJson(const QJsonObject &object)
{
    Options options;
    options.versesPerSlide = qBound(1, object.value(QStringLiteral("versesPerSlide")).toInt(options.versesPerSlide), 6);
    options.maxScriptureChars = qBound(80, object.value(QStringLiteral("maxScriptureChars")).toInt(options.maxScriptureChars), 900);
    options.verseNumbers = object.value(QStringLiteral("verseNumbers")).toBool(options.verseNumbers);
    options.verseLineBreaks = object.value(QStringLiteral("verseLineBreaks")).toBool(options.verseLineBreaks);
    options.showReference = object.value(QStringLiteral("showReference")).toBool(options.showReference);
    options.showAbbreviation = object.value(QStringLiteral("showAbbreviation")).toBool(options.showAbbreviation);
    options.themeId = object.value(QStringLiteral("themeId")).toString();
    return options;
}

QStringList splitLongText(const QString &text, int maxChars)
{
    const QString whole = text.simplified();
    maxChars = qMax(40, maxChars);
    QStringList parts;
    qsizetype start = 0;
    while (whole.size() - start > maxChars) {
        // La meilleure coupe dans la fenêtre : fin de phrase, sinon virgule, sinon espace.
        const qsizetype limit = start + maxChars;
        const qsizetype earliest = start + maxChars / 2;   // pas de morceau ridiculement court
        qsizetype sentence = -1;
        qsizetype clause = -1;
        qsizetype space = -1;
        for (qsizetype i = earliest; i < limit; ++i) {
            if (!whole.at(i).isSpace())
                continue;
            space = i;
            const QChar before = whole.at(i - 1);
            if (before == QLatin1Char('.') || before == QLatin1Char('!') || before == QLatin1Char('?') || before == QLatin1Char(';')
                || before == QLatin1Char(':') || before == QChar(0x00BB))
                sentence = i;
            else if (before == QLatin1Char(','))
                clause = i;
        }
        qsizetype cut = sentence >= 0 ? sentence : (clause >= 0 ? clause : space);
        if (cut < 0)
            cut = limit;   // un seul mot démesuré : coupé net plutôt que débordant
        parts << whole.mid(start, cut - start).trimmed();
        start = cut;
        while (start < whole.size() && whole.at(start).isSpace())
            ++start;
    }
    if (start < whole.size())
        parts << whole.mid(start).trimmed();
    return parts;
}

namespace {

// Où couper avant `limit` (exclu), en partant de `start` : fin de phrase, sinon virgule, sinon espace ;
// jamais avant `earliest`. -1 s'il n'y a aucun espace.
qsizetype bestCut(const QString &whole, qsizetype start, qsizetype earliest, qsizetype limit)
{
    qsizetype sentence = -1;
    qsizetype clause = -1;
    qsizetype space = -1;
    for (qsizetype i = qMax(start + 1, earliest); i < limit && i < whole.size(); ++i) {
        if (!whole.at(i).isSpace())
            continue;
        space = i;
        const QChar before = whole.at(i - 1);
        if (before == QLatin1Char('.') || before == QLatin1Char('!') || before == QLatin1Char('?') || before == QLatin1Char(';')
            || before == QLatin1Char(':') || before == QChar(0x00BB))
            sentence = i;
        else if (before == QLatin1Char(','))
            clause = i;
    }
    return sentence >= 0 ? sentence : (clause >= 0 ? clause : space);
}

// Le plus long début de whole[start…] qui tient, coupé entre deux mots : position de fin (exclue).
qsizetype longestFitting(const QString &whole, qsizetype start, const QString &prefix,
                         const std::function<bool(const QString &)> &fits)
{
    QList<qsizetype> ends;   // fins de mots candidates
    for (qsizetype i = start + 1; i < whole.size(); ++i) {
        if (whole.at(i).isSpace() && !whole.at(i - 1).isSpace())
            ends << i;
    }
    ends << whole.size();
    // Recherche dichotomique : la mesure est monotone en longueur.
    qsizetype low = 0;
    qsizetype high = ends.size() - 1;
    qsizetype best = -1;
    while (low <= high) {
        const qsizetype middle = (low + high) / 2;
        if (fits(prefix + whole.mid(start, ends.at(middle) - start))) {
            best = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return best >= 0 ? ends.at(best) : ends.constFirst();   // un seul mot démesuré : il part seul
}

void skipSpaces(const QString &whole, qsizetype *start)
{
    while (*start < whole.size() && whole.at(*start).isSpace())
        ++*start;
}

}  // namespace

QStringList splitToFit(const QString &text, const QString &firstPrefix, const std::function<bool(const QString &)> &fits)
{
    const QString whole = text.simplified();
    if (!fits || fits(firstPrefix + whole))
        return { whole };

    // 1. Au plus serré : combien de morceaux faut-il ?
    QStringList greedy;
    qsizetype start = 0;
    while (start < whole.size()) {
        const QString prefix = greedy.isEmpty() ? firstPrefix : QString();
        if (fits(prefix + whole.mid(start))) {
            greedy << whole.mid(start).trimmed();
            break;
        }
        const qsizetype limit = longestFitting(whole, start, prefix, fits);
        qsizetype cut = bestCut(whole, start, start + (limit - start) / 2, limit + 1);
        if (cut < 0 || cut <= start)
            cut = limit;
        greedy << whole.mid(start, cut - start).trimmed();
        start = cut;
        skipSpaces(whole, &start);
    }
    if (greedy.size() < 2)
        return greedy;

    // 2. Même nombre de morceaux, de longueurs voisines : chaque coupe vise une part égale du reste,
    //    à la meilleure ponctuation proche. Si un morceau ne tient pas, on garde le découpage serré.
    QStringList balanced;
    start = 0;
    for (qsizetype remaining = greedy.size(); remaining > 0; --remaining) {
        const QString prefix = balanced.isEmpty() ? firstPrefix : QString();
        if (remaining == 1) {
            balanced << whole.mid(start).trimmed();
            break;
        }
        const qsizetype target = start + (whole.size() - start) / remaining;
        const qsizetype limit = qMin(longestFitting(whole, start, prefix, fits), whole.size());
        const qsizetype reach = qMin(limit + 1, target + (target - start) / 4);
        qsizetype cut = bestCut(whole, start, target - (target - start) / 4, reach);
        if (cut < 0 || cut <= start)
            cut = bestCut(whole, start, start + 1, qMin(limit + 1, target + 1));
        if (cut < 0 || cut <= start)
            return greedy;
        balanced << whole.mid(start, cut - start).trimmed();
        start = cut;
        skipSpaces(whole, &start);
    }
    for (qsizetype i = 0; i < balanced.size(); ++i) {
        if (!fits((i == 0 ? firstPrefix : QString()) + balanced.at(i)))
            return greedy;
    }
    return balanced;
}

QList<Slide> scriptureSlides(const BibleTranslation &translation, const QList<BibleVerse> &verses, const Options &options)
{
    QList<Slide> slides;
    const int perSlide = qMax(1, options.versesPerSlide);
    const QString joint = options.verseLineBreaks ? QStringLiteral("\n") : QStringLiteral(" ");
    const auto caption = [&](const BibleVerse &first, const BibleVerse &last, const QString &suffix) {
        QString text = formatVerseRange(first, last, &translation) + suffix;
        if (options.showAbbreviation && !translation.abbreviation.isEmpty())
            text += QStringLiteral(" — %1").arg(translation.abbreviation);
        return text;
    };
    const auto append = [&](const QString &body, const BibleVerse &first, const BibleVerse &last, const QString &suffix) {
        QJsonArray objects { textObject(QStringLiteral("body"), body) };
        if (options.showReference)
            objects.append(textObject(QStringLiteral("caption"), caption(first, last, suffix)));
        Slide slide = makeSlide(QStringLiteral("scripture"), formatVerseRange(first, last, &translation) + suffix, objects);
        // Les versets que porte la diapositive : un clic sur un verset de l'espace Bible retrouve la sienne.
        slide.content.insert(QStringLiteral("verseRange"), QJsonObject {
            { QStringLiteral("chapter"), first.chapter }, { QStringLiteral("verse"), first.verse },
            { QStringLiteral("toChapter"), last.chapter }, { QStringLiteral("toVerse"), last.verse } });
        slides.append(slide);
    };

    const auto numbered = [&](const BibleVerse &verse) {
        return options.verseNumbers ? QStringLiteral("%1 %2").arg(verse.verse).arg(verse.text) : verse.text;
    };

    int index = 0;
    if (options.fits) {
        // Mesuré : chaque diapositive prend autant de versets que le thème en loge à sa taille, sans dépasser
        // le nombre choisi ; un verset qui ne tient pas seul est découpé en morceaux équilibrés.
        while (index < verses.size()) {
            const BibleVerse &head = verses.at(index);
            if (!options.fits(numbered(head))) {
                const QString prefix = options.verseNumbers ? QStringLiteral("%1 ").arg(head.verse) : QString();
                const QStringList pieces = splitToFit(head.text, prefix, options.fits);
                for (qsizetype piece = 0; piece < pieces.size(); ++piece)
                    append((piece == 0 ? prefix : QString()) + pieces.at(piece), head, head,
                           pieces.size() > 1 ? QStringLiteral(" (%1/%2)").arg(piece + 1).arg(pieces.size()) : QString());
                ++index;
                continue;
            }
            QStringList parts { numbered(head) };
            const int firstIndex = index++;
            while (index < verses.size() && parts.size() < perSlide) {
                QStringList candidate = parts;
                candidate << numbered(verses.at(index));
                if (!options.fits(candidate.join(joint)))
                    break;
                parts = candidate;
                ++index;
            }
            append(parts.join(joint), verses.at(firstIndex), verses.at(index - 1), {});
        }
        return slides;
    }

    while (index < verses.size()) {
        const BibleVerse &head = verses.at(index);
        // Un verset trop long pour une diapositive est découpé, de préférence en fin de phrase.
        if (head.text.size() > options.maxScriptureChars + options.maxScriptureChars / 4) {
            const QStringList pieces = splitLongText(head.text, options.maxScriptureChars);
            for (qsizetype piece = 0; piece < pieces.size(); ++piece) {
                const QString prefix = piece == 0 && options.verseNumbers ? QStringLiteral("%1 ").arg(head.verse) : QString();
                append(prefix + pieces.at(piece), head, head,
                       pieces.size() > 1 ? QStringLiteral(" (%1/%2)").arg(piece + 1).arg(pieces.size()) : QString());
            }
            ++index;
            continue;
        }

        // On prend jusqu'à perSlide versets, moins si le texte devient trop long ou si le chapitre change.
        QStringList parts;
        int charCount = 0;
        int taken = 0;
        const int firstIndex = index;
        while (index < verses.size() && taken < perSlide) {
            const BibleVerse &verse = verses.at(index);
            if (taken > 0 && (charCount + verse.text.size() > options.maxScriptureChars
                              || verse.text.size() > options.maxScriptureChars + options.maxScriptureChars / 4))
                break;
            parts << (options.verseNumbers ? QStringLiteral("%1 %2").arg(verse.verse).arg(verse.text) : verse.text);
            charCount += int(verse.text.size());
            ++taken;
            ++index;
        }
        append(parts.join(joint), verses.at(firstIndex), verses.at(index - 1), {});
    }
    return slides;
}

QList<Slide> scriptureSlides(const BibleTranslation &translation, const BibleReference &, const QList<BibleVerse> &verses,
                             const Options &options)
{
    return scriptureSlides(translation, verses, options);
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

ServiceItem scriptureItem(const BibleTranslation &translation, const BiblePassage &passage, const QList<BibleVerse> &verses,
                          const Options &options)
{
    // Le titre dit ce qui a réellement été trouvé : une seule plage se résume à ses bornes
    // (« 16-99 » sur un chapitre de 36 versets s'affiche « 16-36 »), plusieurs gardent leur écriture.
    const QString title = passage.spans.size() == 1 && !verses.isEmpty() && passage.spans.constFirst().verseFrom > 0
        ? formatVerseRange(verses.constFirst(), verses.constLast(), &translation)
        : formatBiblePassage(passage, &translation);
    ServiceItem item = makeItem(QStringLiteral("bible"), title);
    const BibleSpan first = passage.spans.value(0);
    item.payload = {
        { QStringLiteral("translationId"), translation.id },
        { QStringLiteral("abbreviation"), translation.abbreviation },
        { QStringLiteral("book"), passage.book },
        { QStringLiteral("reference"), formatBiblePassage(passage) },
        { QStringLiteral("chapter"), first.chapterFrom },
        { QStringLiteral("verseFrom"), first.verseFrom },
        { QStringLiteral("verseTo"), first.chapterTo == first.chapterFrom ? first.verseTo : 0 },
        { QStringLiteral("layout"), options.toJson() },
        { QStringLiteral("rightsStatus"), translation.provenance.rightsStatus },
    };
    item.slides = scriptureSlides(translation, verses, options);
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

ServiceItem sequenceItem(const QString &title, const Sequence &sequence)
{
    ServiceItem item = makeItem(QStringLiteral("sequence"), title.isEmpty() ? tr("Séquence") : title);
    Slide slide;
    slide.id = newId();
    slide.label = tr("Montage");
    slide.content = {
        { QStringLiteral("layout"), QStringLiteral("sequence") },
        { QStringLiteral("background"), QJsonObject { { QStringLiteral("type"), QStringLiteral("color") }, { QStringLiteral("color"), QStringLiteral("#000000") } } },
        { QStringLiteral("objects"), QJsonArray() },
        { QStringLiteral("sequence"), sequence.toJson() },
    };
    item.slides = { slide };
    return item;
}

ServiceItem freeItem(const QString &title)
{
    ServiceItem item = makeItem(QStringLiteral("free"), title.isEmpty() ? tr("Élément libre") : title);
    item.slides = { blankSlide() };
    return item;
}

} // namespace lyne::SlideBuilder
