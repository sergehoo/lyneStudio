#include "content/Bible.h"

#include "core/TextUtils.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Bible", text);
}

// Clé de comparaison d'un nom de livre : « 1 Corinthiens » → « 1corinthiens ».
QString bookKey(const QString &text)
{
    QString key = normalizeForSearch(text);
    key.remove(QLatin1Char(' '));
    return key;
}

const QHash<QString, int> &exactBookIndex()
{
    static const QHash<QString, int> index = [] {
        QHash<QString, int> map;
        for (const CanonBook &book : canonBooks()) {
            map.insert(bookKey(book.name), book.number);
            map.insert(bookKey(book.osis), book.number);
            for (const QString &alias : book.aliases)
                map.insert(bookKey(alias), book.number);
        }
        return map;
    }();
    return index;
}

// Résout un nom de livre saisi. Renvoie 0 et un message si rien ne convient.
int resolveBook(const QString &input, QString *error)
{
    QString text = input.trimmed();

    // Chiffres romains en tête : « II Timothée » → « 2 Timothée ».
    static const QRegularExpression roman(QStringLiteral("^(III|II|I)\\s+"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch romanMatch = roman.match(text);
    if (romanMatch.hasMatch())
        text = QString::number(romanMatch.captured(1).size()) + QLatin1Char(' ') + text.mid(romanMatch.capturedLength());

    const QString key = bookKey(text);
    if (key.isEmpty()) {
        *error = tr("Nom de livre manquant.");
        return 0;
    }

    const auto exact = exactBookIndex().constFind(key);
    if (exact != exactBookIndex().constEnd())
        return exact.value();

    // Début de nom sans ambiguïté (au moins trois caractères).
    QList<const CanonBook *> candidates;
    if (key.size() >= 3) {
        for (const CanonBook &book : canonBooks()) {
            if (bookKey(book.name).startsWith(key))
                candidates.append(&book);
        }
    }
    if (candidates.size() == 1)
        return candidates.constFirst()->number;

    if (candidates.size() > 1) {
        QStringList names;
        for (const CanonBook *book : std::as_const(candidates))
            names << book->name;
        *error = tr("« %1 » peut désigner plusieurs livres : %2.").arg(input.trimmed(), names.join(QStringLiteral(", ")));
    } else {
        *error = tr("Livre inconnu : « %1 ».").arg(input.trimmed());
    }
    return 0;
}

} // namespace

const QList<CanonBook> &canonBooks()
{
    static const QList<CanonBook> books {
        { 1, QStringLiteral("Gen"), QStringLiteral("Genèse"), { QStringLiteral("Gn"), QStringLiteral("Ge") } },
        { 2, QStringLiteral("Exod"), QStringLiteral("Exode"), { QStringLiteral("Ex") } },
        { 3, QStringLiteral("Lev"), QStringLiteral("Lévitique"), { QStringLiteral("Lv"), QStringLiteral("Lé") } },
        { 4, QStringLiteral("Num"), QStringLiteral("Nombres"), { QStringLiteral("Nb"), QStringLiteral("No") } },
        { 5, QStringLiteral("Deut"), QStringLiteral("Deutéronome"), { QStringLiteral("Dt"), QStringLiteral("De") } },
        { 6, QStringLiteral("Josh"), QStringLiteral("Josué"), { QStringLiteral("Jos") } },
        { 7, QStringLiteral("Judg"), QStringLiteral("Juges"), { QStringLiteral("Jg"), QStringLiteral("Jug") } },
        { 8, QStringLiteral("Ruth"), QStringLiteral("Ruth"), { QStringLiteral("Rt"), QStringLiteral("Ru") } },
        { 9, QStringLiteral("1Sam"), QStringLiteral("1 Samuel"), { QStringLiteral("1S"), QStringLiteral("1Sa") } },
        { 10, QStringLiteral("2Sam"), QStringLiteral("2 Samuel"), { QStringLiteral("2S"), QStringLiteral("2Sa") } },
        { 11, QStringLiteral("1Kgs"), QStringLiteral("1 Rois"), { QStringLiteral("1R"), QStringLiteral("1Ro") } },
        { 12, QStringLiteral("2Kgs"), QStringLiteral("2 Rois"), { QStringLiteral("2R"), QStringLiteral("2Ro") } },
        { 13, QStringLiteral("1Chr"), QStringLiteral("1 Chroniques"), { QStringLiteral("1Ch") } },
        { 14, QStringLiteral("2Chr"), QStringLiteral("2 Chroniques"), { QStringLiteral("2Ch") } },
        { 15, QStringLiteral("Ezra"), QStringLiteral("Esdras"), { QStringLiteral("Esd") } },
        { 16, QStringLiteral("Neh"), QStringLiteral("Néhémie"), { QStringLiteral("Né"), QStringLiteral("Ne") } },
        { 17, QStringLiteral("Esth"), QStringLiteral("Esther"), { QStringLiteral("Est") } },
        { 18, QStringLiteral("Job"), QStringLiteral("Job"), { QStringLiteral("Jb") } },
        { 19, QStringLiteral("Ps"), QStringLiteral("Psaumes"), { QStringLiteral("Psaume"), QStringLiteral("Psa") } },
        { 20, QStringLiteral("Prov"), QStringLiteral("Proverbes"), { QStringLiteral("Pr"), QStringLiteral("Pv") } },
        { 21, QStringLiteral("Eccl"), QStringLiteral("Ecclésiaste"), { QStringLiteral("Ec"), QStringLiteral("Qo"), QStringLiteral("Qohélet") } },
        { 22, QStringLiteral("Song"), QStringLiteral("Cantique des cantiques"), { QStringLiteral("Ct"), QStringLiteral("Ca"), QStringLiteral("Cantique") } },
        { 23, QStringLiteral("Isa"), QStringLiteral("Ésaïe"), { QStringLiteral("És"), QStringLiteral("Isaïe"), QStringLiteral("Is") } },
        { 24, QStringLiteral("Jer"), QStringLiteral("Jérémie"), { QStringLiteral("Jr"), QStringLiteral("Jé") } },
        { 25, QStringLiteral("Lam"), QStringLiteral("Lamentations"), { QStringLiteral("Lm"), QStringLiteral("La") } },
        { 26, QStringLiteral("Ezek"), QStringLiteral("Ézéchiel"), { QStringLiteral("Éz"), QStringLiteral("Ezé") } },
        { 27, QStringLiteral("Dan"), QStringLiteral("Daniel"), { QStringLiteral("Dn"), QStringLiteral("Da") } },
        { 28, QStringLiteral("Hos"), QStringLiteral("Osée"), { QStringLiteral("Os") } },
        { 29, QStringLiteral("Joel"), QStringLiteral("Joël"), { QStringLiteral("Jl") } },
        { 30, QStringLiteral("Amos"), QStringLiteral("Amos"), { QStringLiteral("Am") } },
        { 31, QStringLiteral("Obad"), QStringLiteral("Abdias"), { QStringLiteral("Ab") } },
        { 32, QStringLiteral("Jonah"), QStringLiteral("Jonas"), { QStringLiteral("Jon") } },
        { 33, QStringLiteral("Mic"), QStringLiteral("Michée"), { QStringLiteral("Mi") } },
        { 34, QStringLiteral("Nah"), QStringLiteral("Nahum"), { QStringLiteral("Na") } },
        { 35, QStringLiteral("Hab"), QStringLiteral("Habacuc"), { QStringLiteral("Ha") } },
        { 36, QStringLiteral("Zeph"), QStringLiteral("Sophonie"), { QStringLiteral("So") } },
        { 37, QStringLiteral("Hag"), QStringLiteral("Aggée"), { QStringLiteral("Ag") } },
        { 38, QStringLiteral("Zech"), QStringLiteral("Zacharie"), { QStringLiteral("Za") } },
        { 39, QStringLiteral("Mal"), QStringLiteral("Malachie"), { QStringLiteral("Ml") } },
        { 40, QStringLiteral("Matt"), QStringLiteral("Matthieu"), { QStringLiteral("Mt") } },
        { 41, QStringLiteral("Mark"), QStringLiteral("Marc"), { QStringLiteral("Mc"), QStringLiteral("Mr") } },
        { 42, QStringLiteral("Luke"), QStringLiteral("Luc"), { QStringLiteral("Lc") } },
        { 43, QStringLiteral("John"), QStringLiteral("Jean"), { QStringLiteral("Jn") } },
        { 44, QStringLiteral("Acts"), QStringLiteral("Actes"), { QStringLiteral("Ac"), QStringLiteral("Actes des Apôtres") } },
        { 45, QStringLiteral("Rom"), QStringLiteral("Romains"), { QStringLiteral("Rm"), QStringLiteral("Ro") } },
        { 46, QStringLiteral("1Cor"), QStringLiteral("1 Corinthiens"), { QStringLiteral("1Co") } },
        { 47, QStringLiteral("2Cor"), QStringLiteral("2 Corinthiens"), { QStringLiteral("2Co") } },
        { 48, QStringLiteral("Gal"), QStringLiteral("Galates"), { QStringLiteral("Ga") } },
        { 49, QStringLiteral("Eph"), QStringLiteral("Éphésiens"), { QStringLiteral("Ép") } },
        { 50, QStringLiteral("Phil"), QStringLiteral("Philippiens"), { QStringLiteral("Ph"), QStringLiteral("Php") } },
        { 51, QStringLiteral("Col"), QStringLiteral("Colossiens"), {} },
        { 52, QStringLiteral("1Thess"), QStringLiteral("1 Thessaloniciens"), { QStringLiteral("1Th") } },
        { 53, QStringLiteral("2Thess"), QStringLiteral("2 Thessaloniciens"), { QStringLiteral("2Th") } },
        { 54, QStringLiteral("1Tim"), QStringLiteral("1 Timothée"), { QStringLiteral("1Tm"), QStringLiteral("1Ti") } },
        { 55, QStringLiteral("2Tim"), QStringLiteral("2 Timothée"), { QStringLiteral("2Tm"), QStringLiteral("2Ti") } },
        { 56, QStringLiteral("Titus"), QStringLiteral("Tite"), { QStringLiteral("Tt") } },
        { 57, QStringLiteral("Phlm"), QStringLiteral("Philémon"), { QStringLiteral("Phm") } },
        { 58, QStringLiteral("Heb"), QStringLiteral("Hébreux"), { QStringLiteral("Hé"), QStringLiteral("Hb") } },
        { 59, QStringLiteral("Jas"), QStringLiteral("Jacques"), { QStringLiteral("Jc"), QStringLiteral("Ja") } },
        { 60, QStringLiteral("1Pet"), QStringLiteral("1 Pierre"), { QStringLiteral("1P"), QStringLiteral("1Pi") } },
        { 61, QStringLiteral("2Pet"), QStringLiteral("2 Pierre"), { QStringLiteral("2P"), QStringLiteral("2Pi") } },
        { 62, QStringLiteral("1John"), QStringLiteral("1 Jean"), { QStringLiteral("1Jn") } },
        { 63, QStringLiteral("2John"), QStringLiteral("2 Jean"), { QStringLiteral("2Jn") } },
        { 64, QStringLiteral("3John"), QStringLiteral("3 Jean"), { QStringLiteral("3Jn") } },
        { 65, QStringLiteral("Jude"), QStringLiteral("Jude"), { QStringLiteral("Jd") } },
        { 66, QStringLiteral("Rev"), QStringLiteral("Apocalypse"), { QStringLiteral("Ap"), QStringLiteral("Apoc") } },
    };
    return books;
}

const CanonBook *canonBook(int number)
{
    const auto &books = canonBooks();
    return (number >= 1 && number <= books.size()) ? &books.at(number - 1) : nullptr;
}

int bookNumberForOsis(const QString &osis)
{
    for (const CanonBook &book : canonBooks()) {
        if (book.osis.compare(osis, Qt::CaseInsensitive) == 0)
            return book.number;
    }
    return 0;
}

BibleReferenceParse parseBibleReference(const QString &text)
{
    BibleReferenceParse result;

    // Livre, chapitre, puis éventuellement « :verset » ou « :début-fin ».
    static const QRegularExpression pattern(
        QStringLiteral("^\\s*(.+?)\\s*(\\d{1,3})\\s*(?:[:.,]\\s*(\\d{1,3})\\s*(?:[-–—]\\s*(\\d{1,3}))?)?\\s*$"));
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch()) {
        result.error = text.trimmed().isEmpty()
            ? tr("Référence vide.")
            : tr("Référence non comprise : « %1 ». Exemple attendu : « Jean 3:16-18 ».").arg(text.trimmed());
        return result;
    }

    QString error;
    const int book = resolveBook(match.captured(1), &error);
    if (book == 0) {
        result.error = error;
        return result;
    }

    BibleReference reference;
    reference.book = book;
    reference.chapter = match.captured(2).toInt();
    if (!match.captured(3).isEmpty()) {
        reference.verseFrom = match.captured(3).toInt();
        reference.verseTo = match.captured(4).isEmpty() ? reference.verseFrom : match.captured(4).toInt();
    }

    if (reference.chapter < 1) {
        result.error = tr("Numéro de chapitre invalide.");
        return result;
    }
    if (!reference.wholeChapter() && (reference.verseFrom < 1 || reference.verseTo < reference.verseFrom)) {
        result.error = tr("Plage de versets invalide : le dernier verset précède le premier.");
        return result;
    }

    result.reference = reference;
    return result;
}

QString formatBibleReference(const BibleReference &reference, const BibleTranslation *translation)
{
    if (!reference.isValid())
        return {};

    QString name;
    if (translation) {
        if (const BibleBook *book = translation->book(reference.book))
            name = book->name;
    }
    if (name.isEmpty()) {
        if (const CanonBook *book = canonBook(reference.book))
            name = book->name;
    }

    QString text = QStringLiteral("%1 %2").arg(name).arg(reference.chapter);
    if (!reference.wholeChapter()) {
        text += QStringLiteral(":%1").arg(reference.verseFrom);
        if (reference.verseTo > reference.verseFrom)
            text += QStringLiteral("-%1").arg(reference.verseTo);
    }
    return text;
}

BibleImportResult parseBibleJson(const QByteArray &json)
{
    BibleImportResult result;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = tr("Fichier JSON illisible : %1 (position %2).").arg(parseError.errorString()).arg(parseError.offset);
        return result;
    }

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("lyne-bible")) {
        result.error = tr("Ce fichier n'est pas au format « lyne-bible » (champ « format » absent ou différent).");
        return result;
    }
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version != 1) {
        result.error = tr("Version %1 du format « lyne-bible » non prise en charge (version attendue : 1).").arg(version);
        return result;
    }

    const QJsonObject meta = root.value(QStringLiteral("translation")).toObject();
    BibleTranslation &translation = result.translation;
    translation.id = meta.value(QStringLiteral("id")).toString().trimmed();
    translation.name = meta.value(QStringLiteral("name")).toString().trimmed();
    translation.abbreviation = meta.value(QStringLiteral("abbreviation")).toString().trimmed();
    translation.language = meta.value(QStringLiteral("language")).toString().trimmed();
    translation.provenance = Provenance::fromJson(meta);

    if (translation.name.isEmpty()) {
        result.error = tr("Nom de la traduction manquant (« translation.name »).");
        return result;
    }
    if (translation.abbreviation.isEmpty())
        translation.abbreviation = translation.name.left(6).toUpper();
    if (translation.provenance.rightsStatus == QLatin1String("unknown"))
        result.warnings << tr("Statut des droits non renseigné : vérifiez que votre organisation a le droit d'utiliser cette traduction.");

    const QJsonArray books = root.value(QStringLiteral("books")).toArray();
    if (books.isEmpty()) {
        result.error = tr("Aucun livre dans le fichier (« books »).");
        return result;
    }

    QList<int> seen;
    for (const QJsonValue &bookValue : books) {
        const QJsonObject bookObject = bookValue.toObject();
        const QString osis = bookObject.value(QStringLiteral("osis")).toString().trimmed();
        const int number = bookNumberForOsis(osis);
        if (number == 0) {
            result.error = tr("Identifiant de livre inconnu : « %1 ». Les identifiants OSIS sont attendus (Gen, Exod, … Rev).").arg(osis);
            return result;
        }
        if (seen.contains(number)) {
            result.error = tr("Le livre « %1 » figure deux fois dans le fichier.").arg(osis);
            return result;
        }
        seen.append(number);

        BibleBook book;
        book.number = number;
        book.osis = canonBook(number)->osis;
        book.name = bookObject.value(QStringLiteral("name")).toString().trimmed();
        if (book.name.isEmpty())
            book.name = canonBook(number)->name;

        const QJsonArray chapters = bookObject.value(QStringLiteral("chapters")).toArray();
        book.chapterCount = int(chapters.size());
        for (int c = 0; c < chapters.size(); ++c) {
            if (!chapters.at(c).isArray()) {
                result.error = tr("%1, chapitre %2 : une liste de versets est attendue.").arg(book.name).arg(c + 1);
                return result;
            }
            const QJsonArray verses = chapters.at(c).toArray();
            for (int v = 0; v < verses.size(); ++v) {
                if (!verses.at(v).isString()) {
                    result.error = tr("%1 %2:%3 : le verset doit être un texte.").arg(book.name).arg(c + 1).arg(v + 1);
                    return result;
                }
                const QString verseText = verses.at(v).toString().simplified();
                if (verseText.isEmpty())
                    continue;  // verset absent de cette traduction
                result.verses.append({ number, c + 1, v + 1, verseText });
            }
        }
        translation.books.append(book);
    }

    if (result.verses.isEmpty()) {
        result.error = tr("Aucun verset dans le fichier.");
        return result;
    }

    std::sort(translation.books.begin(), translation.books.end(),
              [](const BibleBook &a, const BibleBook &b) { return a.number < b.number; });
    translation.verseCount = int(result.verses.size());
    result.ok = true;
    return result;
}

BibleImportResult loadBibleFile(const QString &path)
{
    BibleImportResult result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = tr("Impossible d'ouvrir %1 : %2").arg(path, file.errorString());
        return result;
    }
    constexpr qint64 kMaxBytes = 64 * 1024 * 1024;
    if (file.size() > kMaxBytes) {
        result.error = tr("Fichier trop volumineux (%1 Mo, limite 64 Mo).").arg(file.size() / (1024 * 1024));
        return result;
    }
    result = parseBibleJson(file.readAll());
    if (result.ok && result.translation.provenance.source.isEmpty())
        result.translation.provenance.source = path;
    return result;
}

} // namespace lyne
