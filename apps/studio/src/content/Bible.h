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
