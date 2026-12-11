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

// Nom anglais usuel et abréviations anglaises, dans l'ordre canonique. Une abréviation anglaise qui
// désignerait un autre livre en français (« Mc », « Hb », « So »…) n'y figure pas : le français prime.
struct EnglishBook {
    QString name;
    QStringList aliases;
};

const QList<EnglishBook> &englishBooks()
{
    static const QList<EnglishBook> books {
        { QStringLiteral("Genesis"), { QStringLiteral("Gen"), QStringLiteral("Ge"), QStringLiteral("Gn") } },
        { QStringLiteral("Exodus"), { QStringLiteral("Exo"), QStringLiteral("Ex") } },
        { QStringLiteral("Leviticus"), { QStringLiteral("Lev"), QStringLiteral("Lv") } },
        { QStringLiteral("Numbers"), { QStringLiteral("Num"), QStringLiteral("Nu"), QStringLiteral("Nm") } },
        { QStringLiteral("Deuteronomy"), { QStringLiteral("Deut"), QStringLiteral("Dt") } },
        { QStringLiteral("Joshua"), { QStringLiteral("Josh"), QStringLiteral("Jsh") } },
        { QStringLiteral("Judges"), { QStringLiteral("Judg"), QStringLiteral("Jdg"), QStringLiteral("Jdgs") } },
        { QStringLiteral("Ruth"), { QStringLiteral("Rth") } },
        { QStringLiteral("1 Samuel"), { QStringLiteral("1 Sam"), QStringLiteral("1 Sm") } },
        { QStringLiteral("2 Samuel"), { QStringLiteral("2 Sam"), QStringLiteral("2 Sm") } },
        { QStringLiteral("1 Kings"), { QStringLiteral("1 Kgs"), QStringLiteral("1 Ki"), QStringLiteral("1 K") } },
        { QStringLiteral("2 Kings"), { QStringLiteral("2 Kgs"), QStringLiteral("2 Ki"), QStringLiteral("2 K") } },
        { QStringLiteral("1 Chronicles"), { QStringLiteral("1 Chron"), QStringLiteral("1 Chr") } },
        { QStringLiteral("2 Chronicles"), { QStringLiteral("2 Chron"), QStringLiteral("2 Chr") } },
        { QStringLiteral("Ezra"), { QStringLiteral("Ezr") } },
        { QStringLiteral("Nehemiah"), { QStringLiteral("Neh") } },
        { QStringLiteral("Esther"), { QStringLiteral("Esth") } },
        { QStringLiteral("Job"), {} },
        { QStringLiteral("Psalms"), { QStringLiteral("Psalm"), QStringLiteral("Pss"), QStringLiteral("Psm") } },
        { QStringLiteral("Proverbs"), { QStringLiteral("Prov"), QStringLiteral("Pro"), QStringLiteral("Prv") } },
        { QStringLiteral("Ecclesiastes"), { QStringLiteral("Eccles"), QStringLiteral("Eccl"), QStringLiteral("Ecc"), QStringLiteral("Qoh") } },
        { QStringLiteral("Song of Solomon"), { QStringLiteral("Song of Songs"), QStringLiteral("Song"), QStringLiteral("SoS"),
                                               QStringLiteral("Canticles"), QStringLiteral("Cant") } },
        { QStringLiteral("Isaiah"), { QStringLiteral("Isa") } },
        { QStringLiteral("Jeremiah"), { QStringLiteral("Jer") } },
        { QStringLiteral("Lamentations"), { QStringLiteral("Lam") } },
        { QStringLiteral("Ezekiel"), { QStringLiteral("Ezek"), QStringLiteral("Eze"), QStringLiteral("Ezk") } },
        { QStringLiteral("Daniel"), { QStringLiteral("Dan") } },
        { QStringLiteral("Hosea"), { QStringLiteral("Hos"), QStringLiteral("Ho") } },
        { QStringLiteral("Joel"), {} },
        { QStringLiteral("Amos"), {} },
        { QStringLiteral("Obadiah"), { QStringLiteral("Obad"), QStringLiteral("Oba"), QStringLiteral("Ob") } },
        { QStringLiteral("Jonah"), { QStringLiteral("Jnh") } },
        { QStringLiteral("Micah"), { QStringLiteral("Mic") } },
        { QStringLiteral("Nahum"), { QStringLiteral("Nah") } },
        { QStringLiteral("Habakkuk"), { QStringLiteral("Hab") } },
        { QStringLiteral("Zephaniah"), { QStringLiteral("Zeph"), QStringLiteral("Zep"), QStringLiteral("Zp") } },
        { QStringLiteral("Haggai"), { QStringLiteral("Hag"), QStringLiteral("Hg") } },
        { QStringLiteral("Zechariah"), { QStringLiteral("Zech"), QStringLiteral("Zec"), QStringLiteral("Zc") } },
        { QStringLiteral("Malachi"), { QStringLiteral("Mal") } },
        { QStringLiteral("Matthew"), { QStringLiteral("Matt") } },
        { QStringLiteral("Mark"), { QStringLiteral("Mk"), QStringLiteral("Mrk") } },
        { QStringLiteral("Luke"), { QStringLiteral("Lk"), QStringLiteral("Luk") } },
        { QStringLiteral("John"), { QStringLiteral("Jhn"), QStringLiteral("Joh") } },
        { QStringLiteral("Acts"), { QStringLiteral("Act") } },
        { QStringLiteral("Romans"), { QStringLiteral("Rom") } },
        { QStringLiteral("1 Corinthians"), { QStringLiteral("1 Cor") } },
        { QStringLiteral("2 Corinthians"), { QStringLiteral("2 Cor") } },
        { QStringLiteral("Galatians"), { QStringLiteral("Gal") } },
        { QStringLiteral("Ephesians"), { QStringLiteral("Eph"), QStringLiteral("Ephes") } },
        { QStringLiteral("Philippians"), { QStringLiteral("Phil") } },
        { QStringLiteral("Colossians"), {} },
        { QStringLiteral("1 Thessalonians"), { QStringLiteral("1 Thess"), QStringLiteral("1 Thes") } },
        { QStringLiteral("2 Thessalonians"), { QStringLiteral("2 Thess"), QStringLiteral("2 Thes") } },
        { QStringLiteral("1 Timothy"), { QStringLiteral("1 Tim") } },
        { QStringLiteral("2 Timothy"), { QStringLiteral("2 Tim") } },
        { QStringLiteral("Titus"), { QStringLiteral("Tit") } },
        { QStringLiteral("Philemon"), { QStringLiteral("Philem"), QStringLiteral("Phlm") } },
        { QStringLiteral("Hebrews"), { QStringLiteral("Heb") } },
        { QStringLiteral("James"), { QStringLiteral("Jas"), QStringLiteral("Jam"), QStringLiteral("Jm") } },
        { QStringLiteral("1 Peter"), { QStringLiteral("1 Pet"), QStringLiteral("1 Pe"), QStringLiteral("1 Pt") } },
        { QStringLiteral("2 Peter"), { QStringLiteral("2 Pet"), QStringLiteral("2 Pe"), QStringLiteral("2 Pt") } },
        { QStringLiteral("1 John"), { QStringLiteral("1 Jo"), QStringLiteral("1 Jhn") } },
        { QStringLiteral("2 John"), { QStringLiteral("2 Jo"), QStringLiteral("2 Jhn") } },
        { QStringLiteral("3 John"), { QStringLiteral("3 Jo"), QStringLiteral("3 Jhn") } },
        { QStringLiteral("Jude"), {} },
        { QStringLiteral("Revelation"), { QStringLiteral("Revelations"), QStringLiteral("Rev"), QStringLiteral("Re") } },
    };
    return books;
}

// Toutes les écritures d'un livre : nom et abréviations français, identifiant OSIS, nom et abréviations anglais.
QStringList bookSpellings(const CanonBook &book)
{
    QStringList spellings { book.name, book.osis };
    spellings += book.aliases;
    const EnglishBook &english = englishBooks().at(book.number - 1);
    spellings << english.name;
    spellings += english.aliases;
    return spellings;
}

const QHash<QString, int> &exactBookIndex()
{
    static const QHash<QString, int> index = [] {
        QHash<QString, int> map;
        for (const CanonBook &book : canonBooks()) {
            for (const QString &spelling : bookSpellings(book))
                map.insert(bookKey(spelling), book.number);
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

    // Début de nom sans ambiguïté (au moins trois caractères), en français comme en anglais.
    QList<const CanonBook *> candidates;
    if (key.size() >= 3) {
        for (const CanonBook &book : canonBooks()) {
            if (bookKey(book.name).startsWith(key) || bookKey(englishBooks().at(book.number - 1).name).startsWith(key))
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

QString englishBookName(int number)
{
    return number >= 1 && number <= englishBooks().size() ? englishBooks().at(number - 1).name : QString();
}

QStringList bookNameConflicts()
{
    QStringList conflicts;
    QHash<QString, int> seen;
    for (const CanonBook &book : canonBooks()) {
        for (const QString &spelling : bookSpellings(book)) {
            const QString key = bookKey(spelling);
            const auto known = seen.constFind(key);
            if (known != seen.constEnd() && known.value() != book.number)
                conflicts << QStringLiteral("%1 : %2 et %3").arg(spelling, canonBook(known.value())->name, book.name);
            seen.insert(key, book.number);
        }
    }
    return conflicts;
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

QString bibleBookName(int number, const BibleTranslation *translation)
{
    if (translation) {
        if (const BibleBook *book = translation->book(number)) {
            if (!book->name.isEmpty())
                return book->name;
        }
    }
    const CanonBook *book = canonBook(number);
    return book ? book->name : QString();
}

namespace {

struct Token {
    enum Kind { Number, Colon, Dash, Comma, Dot, Semicolon, Space };
    Kind kind = Number;
    int value = 0;
};

// Découpe la partie chiffrée d'une référence. Une espace ne compte que entre deux nombres
// (« 3 16 » se lit 3:16) ; ailleurs elle est ignorée. Faux si un caractère inattendu s'y trouve.
bool tokenize(const QString &text, QList<Token> *tokens)
{
    for (qsizetype i = 0; i < text.size();) {
        const QChar c = text.at(i);
        if (c.isDigit()) {
            int value = 0;
            int digits = 0;
            while (i < text.size() && text.at(i).isDigit()) {
                value = value * 10 + text.at(i).digitValue();
                ++digits;
                ++i;
            }
            if (digits > 3)
                return false;
            tokens->append({ Token::Number, value });
            continue;
        }
        if (c.isSpace()) {
            qsizetype next = i;
            while (next < text.size() && text.at(next).isSpace())
                ++next;
            if (!tokens->isEmpty() && tokens->constLast().kind == Token::Number && next < text.size() && text.at(next).isDigit())
                tokens->append({ Token::Space, 0 });
            i = next;
            continue;
        }
        Token::Kind kind;
        if (c == QLatin1Char(':'))
            kind = Token::Colon;
        else if (c == QLatin1Char('-') || c == QChar(0x2013) || c == QChar(0x2014))
            kind = Token::Dash;
        else if (c == QLatin1Char(','))
            kind = Token::Comma;
        else if (c == QLatin1Char('.'))
            kind = Token::Dot;
        else if (c == QLatin1Char(';'))
            kind = Token::Semicolon;
        else
            return false;
        tokens->append({ kind, 0 });
        ++i;
    }
    return true;
}

} // namespace

BiblePassageParse parseBiblePassage(const QString &input)
{
    BiblePassageParse result;
    const QString text = input.simplified();
    if (text.isEmpty()) {
        result.error = tr("Référence vide.");
        return result;
    }
    const auto misunderstood = [&] {
        result.passage = {};
        result.error = tr("Référence non comprise : « %1 ». Exemples : « Jean 3:16-18 », « Jn 3 16 », « Psaumes 23-24 ».").arg(text);
        return result;
    };

    // Le livre : tout ce qui précède le premier nombre qui n'est pas son numéro d'ordre (« 1 Co », « 2 Timothée »).
    qsizetype cursor = 0;
    while (cursor < text.size() && (text.at(cursor).isDigit() || text.at(cursor).isSpace()))
        ++cursor;
    if (cursor >= text.size()) {
        result.error = tr("Nom de livre manquant.");
        return result;
    }
    qsizetype split = cursor;
    while (split < text.size() && !text.at(split).isDigit())
        ++split;
    QString bookText = text.left(split).trimmed();
    while (bookText.endsWith(QLatin1Char('.')))   // « Gen. 1 », « Jn. 3:16 »
        bookText.chop(1);
    // Un signe de plage ou de liste n'a rien à faire dans un nom de livre (« Jean -3 »).
    static const QRegularExpression stray(QStringLiteral("[:,;\\-\x{2013}\x{2014}]"));
    if (stray.match(bookText).hasMatch())
        return misunderstood();

    QString error;
    const int book = resolveBook(bookText, &error);
    if (book == 0) {
        result.error = error;
        return result;
    }
    result.passage.book = book;

    QList<Token> tokens;
    if (!tokenize(text.mid(split), &tokens))
        return misunderstood();
    if (tokens.isEmpty())
        return result;   // le livre seul

    const auto invalidRange = [&] {
        result.passage = {};
        result.error = tr("Plage invalide : la fin précède le début.");
        return result;
    };

    qsizetype at = 0;
    const auto peek = [&](Token::Kind kind) { return at < tokens.size() && tokens.at(at).kind == kind; };
    const auto number = [&](int *value) {
        if (!peek(Token::Number))
            return false;
        *value = tokens.at(at++).value;
        return true;
    };

    while (at < tokens.size()) {
        int chapter = 0;
        if (!number(&chapter))
            return misunderstood();
        if (chapter < 1) {
            result.passage = {};
            result.error = tr("Numéro de chapitre invalide.");
            return result;
        }

        if (at >= tokens.size() || peek(Token::Semicolon)) {
            result.passage.spans.append({ chapter, 0, chapter, 0 });              // chapitre entier
        } else if (peek(Token::Dash)) {
            // « 23-24 » : chapitres entiers ; « 3-4:2 » : du début du chapitre 3 à 4:2.
            ++at;
            int last = 0;
            if (!number(&last))
                return misunderstood();
            int verse = 0;
            if (peek(Token::Colon)) {
                ++at;
                if (!number(&verse) || verse < 1)
                    return misunderstood();
            }
            if (last < chapter)
                return invalidRange();
            result.passage.spans.append({ chapter, 0, last, verse });
        } else {
            // Séparateur chapitre-verset : « : », ou à la française « , » et « . », ou une simple espace.
            const Token::Kind separator = tokens.at(at).kind;
            if (separator != Token::Colon && separator != Token::Comma && separator != Token::Dot && separator != Token::Space)
                return misunderstood();
            ++at;
            bool first = true;
            while (true) {
                int from = 0;
                if (!number(&from) || from < 1)
                    return misunderstood();
                BibleSpan span { chapter, from, chapter, from };
                if (peek(Token::Dash) || (separator == Token::Space && first && peek(Token::Space))) {
                    // « 16-18 », « 16 18 » (saisie rapide), ou « 16-4:2 » à cheval sur deux chapitres.
                    ++at;
                    int to = 0;
                    if (!number(&to) || to < 1)
                        return misunderstood();
                    const bool frenchCrossing = (separator == Token::Comma || separator == Token::Dot) && to < from && peek(separator)
                        && at + 1 < tokens.size() && tokens.at(at + 1).kind == Token::Number;
                    if (peek(Token::Colon) || frenchCrossing) {
                        ++at;
                        int verse = 0;
                        if (!number(&verse) || verse < 1)
                            return misunderstood();
                        if (to < chapter)
                            return invalidRange();
                        span.chapterTo = to;
                        span.verseTo = verse;
                        chapter = to;   // la suite de la liste se lit dans ce chapitre
                    } else {
                        if (to < from) {
                            result.passage = {};
                            result.error = tr("Plage de versets invalide : le dernier verset précède le premier.");
                            return result;
                        }
                        span.verseTo = to;
                    }
                }
                result.passage.spans.append(span);
                first = false;
                // Autres versets du même chapitre : « 13:4-7, 13 ».
                if (peek(Token::Comma) || peek(Token::Dot)) {
                    ++at;
                    continue;
                }
                break;
            }
        }

        if (at < tokens.size()) {
            if (!peek(Token::Semicolon))
                return misunderstood();
            ++at;
            if (at >= tokens.size())
                return misunderstood();
        }
    }
    return result;
}

QString formatBiblePassage(const BiblePassage &passage, const BibleTranslation *translation)
{
    if (!passage.isValid())
        return {};
    QString text = bibleBookName(passage.book, translation);
    int lastChapter = 0;   // chapitre dans lequel une suite « , verset » peut s'écrire
    for (qsizetype i = 0; i < passage.spans.size(); ++i) {
        const BibleSpan &span = passage.spans.at(i);
        const bool verses = span.verseFrom > 0;
        const bool sameChapter = span.chapterFrom == span.chapterTo;
        if (i > 0 && verses && sameChapter && span.chapterFrom == lastChapter) {
            text += QStringLiteral(", %1").arg(span.verseFrom);
            if (span.verseTo > span.verseFrom)
                text += QStringLiteral("-%1").arg(span.verseTo);
            continue;
        }
        text += i == 0 ? QStringLiteral(" ") : QStringLiteral(" ; ");
        text += QString::number(span.chapterFrom);
        if (verses)
            text += QStringLiteral(":%1").arg(span.verseFrom);
        if (!sameChapter) {
            text += QStringLiteral("-%1").arg(span.chapterTo);
            if (span.verseTo > 0)
                text += QStringLiteral(":%1").arg(span.verseTo);
        } else if (verses && span.verseTo > span.verseFrom) {
            text += QStringLiteral("-%1").arg(span.verseTo);
        }
        lastChapter = verses ? span.chapterTo : 0;
    }
    return text;
}

QString formatVerseRange(const BibleVerse &first, const BibleVerse &last, const BibleTranslation *translation)
{
    if (first.book <= 0)
        return {};
    QString text = QStringLiteral("%1 %2:%3").arg(bibleBookName(first.book, translation)).arg(first.chapter).arg(first.verse);
    if (last.chapter != first.chapter)
        text += QStringLiteral("-%1:%2").arg(last.chapter).arg(last.verse);
    else if (last.verse > first.verse)
        text += QStringLiteral("-%1").arg(last.verse);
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
