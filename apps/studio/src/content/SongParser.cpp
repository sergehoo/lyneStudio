#include "content/SongParser.h"

#include "core/TextUtils.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::SongParser", text);
}

struct Heading {
    QString kind;
    int number = 0;  // 0 : pas de numéro
    bool valid = false;
};

// Reconnaît « Couplet 2 », « [Refrain] », « Pont : », « Verse 1 », « Chorus »…
Heading parseHeading(const QString &line)
{
    static const QHash<QString, QString> kinds {
        { QStringLiteral("couplet"), QStringLiteral("verse") },
        { QStringLiteral("strophe"), QStringLiteral("verse") },
        { QStringLiteral("verse"), QStringLiteral("verse") },
        { QStringLiteral("refrain"), QStringLiteral("chorus") },
        { QStringLiteral("chorus"), QStringLiteral("chorus") },
        { QStringLiteral("pont"), QStringLiteral("bridge") },
        { QStringLiteral("bridge"), QStringLiteral("bridge") },
        { QStringLiteral("pre refrain"), QStringLiteral("prechorus") },
        { QStringLiteral("prerefrain"), QStringLiteral("prechorus") },
        { QStringLiteral("pre chorus"), QStringLiteral("prechorus") },
        { QStringLiteral("prechorus"), QStringLiteral("prechorus") },
        { QStringLiteral("intro"), QStringLiteral("intro") },
        { QStringLiteral("introduction"), QStringLiteral("intro") },
        { QStringLiteral("fin"), QStringLiteral("outro") },
        { QStringLiteral("final"), QStringLiteral("outro") },
        { QStringLiteral("outro"), QStringLiteral("outro") },
        { QStringLiteral("coda"), QStringLiteral("outro") },
        { QStringLiteral("tag"), QStringLiteral("tag") },
    };

    QString candidate = line.trimmed();
    if (candidate.startsWith(QLatin1Char('[')) && candidate.endsWith(QLatin1Char(']')))
        candidate = candidate.mid(1, candidate.size() - 2);
    if (candidate.endsWith(QLatin1Char(':')))
        candidate.chop(1);

    static const QRegularExpression pattern(QStringLiteral("^([a-z ]+?)\\s*(\\d{1,2})?$"));
    const QRegularExpressionMatch match = pattern.match(normalizeForSearch(candidate));
    if (!match.hasMatch())
        return {};

    const auto it = kinds.constFind(match.captured(1).trimmed());
    if (it == kinds.constEnd())
        return {};

    Heading heading;
    heading.kind = it.value();
    heading.number = match.captured(2).toInt();
    heading.valid = true;
    return heading;
}

QString labelFor(const QString &kind, int number)
{
    const QString base = songSectionKindLabel(kind);
    return number > 0 ? QStringLiteral("%1 %2").arg(base).arg(number) : base;
}

} // namespace

QString songSectionKindLabel(const QString &kind)
{
    if (kind == QLatin1String("verse"))
        return tr("Couplet");
    if (kind == QLatin1String("chorus"))
        return tr("Refrain");
    if (kind == QLatin1String("bridge"))
        return tr("Pont");
    if (kind == QLatin1String("prechorus"))
        return tr("Pré-refrain");
    if (kind == QLatin1String("intro"))
        return tr("Intro");
    if (kind == QLatin1String("outro"))
        return tr("Fin");
    if (kind == QLatin1String("tag"))
        return tr("Tag");
    return tr("Section");
}

SongParseResult parseSongText(const QString &text, const QString &fallbackTitle)
{
    SongParseResult result;
    Song &song = result.song;

    QString normalizedText = text;
    normalizedText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalizedText.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines = normalizedText.split(QLatin1Char('\n'));

    // --- En-têtes facultatifs en tête de texte ---------------------------------
    static const QRegularExpression headerPattern(
        QStringLiteral("^\\s*(titre|title|auteur|auteurs|author|copyright|source|licence|license)\\s*:\\s*(.*)$"),
        QRegularExpression::CaseInsensitiveOption);

    int index = 0;
    while (index < lines.size()) {
        const QString line = lines.at(index);
        if (line.trimmed().isEmpty()) {
            ++index;
            continue;
        }
        const QRegularExpressionMatch match = headerPattern.match(line);
        if (!match.hasMatch())
            break;

        const QString key = match.captured(1).toLower();
        const QString value = match.captured(2).trimmed();
        if (key == QLatin1String("titre") || key == QLatin1String("title"))
            song.title = value;
        else if (key.startsWith(QLatin1String("aut")))
            song.author = value;
        else if (key == QLatin1String("copyright"))
            song.copyright = value;
        else if (key == QLatin1String("source"))
            song.provenance.source = value;
        else
            song.provenance.license = value;
        ++index;
    }

    if (song.title.isEmpty())
        song.title = fallbackTitle.trimmed();

    // --- Blocs séparés par des lignes vides -------------------------------------
    QList<QStringList> blocks;
    QStringList current;
    for (; index < lines.size(); ++index) {
        const QString line = lines.at(index).trimmed();
        if (line.isEmpty()) {
            if (!current.isEmpty()) {
                blocks.append(current);
                current.clear();
            }
        } else {
            current.append(line);
        }
    }
    if (!current.isEmpty())
        blocks.append(current);

    QHash<QString, QString> idByLabel;  // libellé normalisé → identifiant de section
    QHash<QString, int> countByKind;

    for (QStringList block : std::as_const(blocks)) {
        const Heading heading = parseHeading(block.constFirst());
        QString kind = QStringLiteral("verse");
        int number = 0;

        if (heading.valid) {
            block.removeFirst();
            kind = heading.kind;
            number = heading.number;
        }

        if (heading.valid && block.isEmpty()) {
            // Intitulé seul : reprise d'une section déjà définie.
            const QString label = labelFor(kind, number);
            QString id = idByLabel.value(normalizeForSearch(label));
            if (id.isEmpty() && number == 0) {
                // « Refrain » seul reprend le dernier refrain défini, numéroté ou non.
                for (auto it = song.sections.crbegin(); it != song.sections.crend(); ++it) {
                    if (it->kind == kind) {
                        id = it->id;
                        break;
                    }
                }
            }
            if (id.isEmpty())
                result.warnings << tr("Reprise de « %1 » ignorée : cette section n'est pas définie plus haut.").arg(label);
            else
                song.sequence.append(id);
            continue;
        }

        // Numérotation automatique des couplets sans numéro ni intitulé.
        if (kind == QLatin1String("verse") && number == 0)
            number = countByKind.value(kind) + 1;
        countByKind[kind] = qMax(countByKind.value(kind), number);

        SongSection section;
        section.id = newId();
        section.kind = kind;
        section.label = labelFor(kind, number);
        section.text = block.join(QLatin1Char('\n'));

        const QString key = normalizeForSearch(section.label);
        if (idByLabel.contains(key)) {
            // Même intitulé avec un autre texte : on distingue par un suffixe.
            int suffix = 2;
            while (idByLabel.contains(normalizeForSearch(QStringLiteral("%1 (%2)").arg(section.label).arg(suffix))))
                ++suffix;
            section.label = QStringLiteral("%1 (%2)").arg(section.label).arg(suffix);
        }
        idByLabel.insert(normalizeForSearch(section.label), section.id);

        song.sections.append(section);
        song.sequence.append(section.id);
    }

    if (song.sections.isEmpty())
        result.warnings << tr("Aucune parole trouvée dans le texte importé.");
    if (song.title.isEmpty())
        result.warnings << tr("Aucun titre : ajoutez une ligne « Titre: … » ou saisissez-le.");

    return result;
}

QString songToText(const Song &song)
{
    QStringList parts;

    QStringList header;
    if (!song.title.isEmpty())
        header << QStringLiteral("Titre: %1").arg(song.title);
    if (!song.author.isEmpty())
        header << QStringLiteral("Auteur: %1").arg(song.author);
    if (!song.copyright.isEmpty())
        header << QStringLiteral("Copyright: %1").arg(song.copyright);
    if (!song.provenance.source.isEmpty())
        header << QStringLiteral("Source: %1").arg(song.provenance.source);
    if (!song.provenance.license.isEmpty())
        header << QStringLiteral("Licence: %1").arg(song.provenance.license);
    if (!header.isEmpty())
        parts << header.join(QLatin1Char('\n'));

    // On écrit les sections dans l'ordre de présentation : la première
    // occurrence porte le texte, les suivantes ne sont qu'un intitulé.
    QStringList written;
    const QStringList order = song.sequence.isEmpty()
        ? [&song] {
              QStringList ids;
              for (const SongSection &section : song.sections)
                  ids << section.id;
              return ids;
          }()
        : song.sequence;

    for (const QString &id : order) {
        const SongSection *section = song.section(id);
        if (!section)
            continue;
        if (written.contains(id)) {
            parts << section->label;
        } else {
            parts << section->label + QLatin1Char('\n') + section->text;
            written << id;
        }
    }

    // Sections définies mais absentes de l'ordre : on ne les perd pas.
    for (const SongSection &section : song.sections) {
        if (!written.contains(section.id))
            parts << section.label + QLatin1Char('\n') + section.text;
    }

    return parts.join(QStringLiteral("\n\n")) + QLatin1Char('\n');
}

} // namespace lyne
