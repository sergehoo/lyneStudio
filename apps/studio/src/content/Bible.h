#pragma once

#include "data/Model.h"

namespace lyne {

// Les 66 livres du canon protestant, dans l'ordre : identifiant OSIS, nom
// français usuel et abréviations courantes. Ce sont des faits de
// nomenclature, pas un texte biblique.
struct CanonBook {
    int number;
    QString osis;
    QString name;
    QStringList aliases;  // abréviations et variantes, hors nom et OSIS
};

const QList<CanonBook> &canonBooks();
const CanonBook *canonBook(int number);
int bookNumberForOsis(const QString &osis);

// Nom anglais usuel d'un livre (« John », « Revelation ») : les références se
// saisissent aussi bien en anglais qu'en français. Nomenclature, pas texte biblique.
QString englishBookName(int number);

// Écritures d'un nom de livre (français, anglais, abréviations, OSIS) qui
// désigneraient deux livres différents : doit rester vide. Sert aux essais.
QStringList bookNameConflicts();

// Référence dans un seul chapitre : « Jean 3:16-18 », « Ps 23 » (chapitre entier).
struct BibleReference {
    int book = 0;
    int chapter = 0;
    int verseFrom = 0;  // 0 : chapitre entier
    int verseTo = 0;

    bool isValid() const { return book > 0 && chapter > 0; }
    bool wholeChapter() const { return verseFrom == 0; }
};

struct BibleReferenceParse {
    BibleReference reference;
    QString error;  // vide si la référence est comprise
};

// Comprend les noms complets, les abréviations françaises, les identifiants
// OSIS et un début de nom sans ambiguïté, sans tenir compte des accents ni
// de la casse : « jean 3:16 », « Jn 3.16-18 », « 1 Co 13 », « II Timothée 1:7 ».
BibleReferenceParse parseBibleReference(const QString &text);

// « Jean 3:16-18 », avec le nom du livre tel que la traduction le donne
// quand elle est fournie.
QString formatBibleReference(const BibleReference &reference, const BibleTranslation *translation = nullptr);

// --- Passages : plusieurs plages, à cheval sur des chapitres ----------------
//
// Une plage va d'un verset à un autre, éventuellement dans un autre chapitre.
// Verset 0 au début : depuis le début du chapitre ; verset 0 à la fin :
// jusqu'à la fin du chapitre.
struct BibleSpan {
    int chapterFrom = 0;
    int verseFrom = 0;
    int chapterTo = 0;
    int verseTo = 0;

    bool operator==(const BibleSpan &other) const = default;
};

struct BiblePassage {
    int book = 0;
    QList<BibleSpan> spans;   // vide : seul le livre a été nommé

    bool isValid() const { return book > 0; }
    bool bookOnly() const { return book > 0 && spans.isEmpty(); }
};

struct BiblePassageParse {
    BiblePassage passage;
    QString error;  // vide si le passage est compris
};

// Comprend ce que saisit une régie pressée, en français comme en anglais :
//   « Jean 3:16 », « Jn 3,16-18 », « jn 3 16 », « John 3:16-4:2 », « Ps 23-24 »,
//   « 1 Co 13:4-7, 13 », « Rm 8:28 ; 12:1-2 », « Gen. 1 », « Apocalypse » (livre seul).
BiblePassageParse parseBiblePassage(const QString &text);

// « Jean 3:16-18 », « Jean 3:16-4:2 », « Psaumes 23-24 », « 1 Corinthiens 13:4-7, 13 ».
QString formatBiblePassage(const BiblePassage &passage, const BibleTranslation *translation = nullptr);

// Référence d'une suite de versets réellement trouvés : « Jean 3:36-4:2 ».
QString formatVerseRange(const BibleVerse &first, const BibleVerse &last, const BibleTranslation *translation = nullptr);

// Nom du livre tel que la traduction le donne, sinon son nom français usuel.
QString bibleBookName(int book, const BibleTranslation *translation = nullptr);

// --- Import d'une traduction -----------------------------------------------
//
// Format JSON « lyne-bible » version 1, décrit dans docs/formats/bible-json.md :
//
// {
//   "format": "lyne-bible", "version": 1,
//   "translation": { "id", "name", "abbreviation", "language", "source", "license", "rightsStatus" },
//   "books": [ { "osis": "John", "name": "Jean", "chapters": [ ["verset 1", "verset 2"], [ … ] ] } ]
// }
//
// Lyne ne fournit aucune traduction : l'organisation importe celles qu'elle
// a le droit d'utiliser et déclare ce droit.
struct BibleImportResult {
    bool ok = false;
    QString error;
    QStringList warnings;
    BibleTranslation translation;
    QList<BibleVerse> verses;
};

BibleImportResult parseBibleJson(const QByteArray &json);
BibleImportResult loadBibleFile(const QString &path);

} // namespace lyne
