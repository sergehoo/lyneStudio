// Contenus : import texte des chants, références et import bibliques,
// génération des diapositives.

#include "content/Bible.h"
#include "content/SlideBuilder.h"
#include "content/SongParser.h"
#include "core/TextUtils.h"

#include <QJsonDocument>
#include <QtTest>

using namespace lyne;

namespace {

QStringList objectTexts(const Slide &slide, const QString &role)
{
    QStringList texts;
    const QJsonArray objects = slide.content.value("objects").toArray();
    for (const QJsonValue &value : objects) {
        const QJsonObject object = value.toObject();
        if (object.value("role").toString() == role && object.value("type").toString() == "text")
            texts << object.value("text").toString();
    }
    return texts;
}

QByteArray bibleJson(const QString &osis = "John", const QString &rights = "owned")
{
    const QJsonObject root {
        { "format", "lyne-bible" },
        { "version", 1 },
        { "translation", QJsonObject { { "id", "ex" }, { "name", "Traduction d'exemple" }, { "abbreviation", "EX" },
                                       { "language", "fr" }, { "source", "test" }, { "rightsStatus", rights } } },
        { "books", QJsonArray { QJsonObject {
            { "osis", osis },
            { "name", "Jean" },
            { "chapters", QJsonArray { QJsonArray { "Fictif 1:1", "Fictif 1:2", "" }, QJsonArray { "Fictif 2:1" } } },
        } } },
    };
    return QJsonDocument(root).toJson();
}

} // namespace

class ContentTest : public QObject
{
    Q_OBJECT

private slots:
    // --- Texte --------------------------------------------------------------

    void normalizesTextForSearch()
    {
        QCOMPARE(normalizeForSearch("Éternel, Très-Haut !"), QString("eternel tres haut"));
        QCOMPARE(normalizeForSearch("  Cœur  à cœur "), QString("coeur a coeur"));
        QCOMPARE(normalizeForSearch("1 Corinthiens 13:4"), QString("1 corinthiens 13 4"));
        QCOMPARE(escapeLike("100%_a\\b"), QString("100\\%\\_a\\\\b"));
    }

    // --- Chants -------------------------------------------------------------

    void parsesHeadersSectionsAndRepeats()
    {
        const QString text =
            "Titre: Lumière du matin\r\n"
            "Auteur: Équipe Lyne\r\n"
            "Copyright: Exemple libre\r\n"
            "Source: carnet de l'église\r\n"
            "\r\n"
            "Couplet 1\r\n"
            "Ligne un\r\n"
            "Ligne deux\r\n"
            "\r\n"
            "[Refrain]\r\n"
            "Chantons ensemble\r\n"
            "\r\n"
            "Couplet 2\r\n"
            "Ligne trois\r\n"
            "\r\n"
            "Refrain\r\n"
            "\r\n"
            "Pont :\r\n"
            "Encore un peu\r\n";

        const SongParseResult result = parseSongText(text);
        const Song &song = result.song;
        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(" | ")));
        QCOMPARE(song.title, QString("Lumière du matin"));
        QCOMPARE(song.author, QString("Équipe Lyne"));
        QCOMPARE(song.copyright, QString("Exemple libre"));
        QCOMPARE(song.provenance.source, QString("carnet de l'église"));

        QCOMPARE(song.sections.size(), 4);
        QCOMPARE(song.sections.at(0).label, QString("Couplet 1"));
        QCOMPARE(song.sections.at(0).kind, QString("verse"));
        QCOMPARE(song.sections.at(0).text, QString("Ligne un\nLigne deux"));
        QCOMPARE(song.sections.at(1).label, QString("Refrain"));
        QCOMPARE(song.sections.at(1).kind, QString("chorus"));
        QCOMPARE(song.sections.at(3).label, QString("Pont"));
        QCOMPARE(song.sections.at(3).kind, QString("bridge"));

        // Ordre : C1, R, C2, R (reprise), Pont — le refrain n'est stocké qu'une fois.
        QCOMPARE(song.sequence.size(), 5);
        QCOMPARE(song.sequence.at(1), song.sections.at(1).id);
        QCOMPARE(song.sequence.at(3), song.sections.at(1).id);
        QCOMPARE(song.orderedSections().size(), 5);
    }

    void numbersUnlabelledBlocksAsVerses()
    {
        const SongParseResult result = parseSongText("Premier bloc\nsuite\n\nDeuxième bloc\n\nRefrain\nLe refrain\n\nTroisième bloc",
                                                     "Titre de repli");
        const Song &song = result.song;
        QCOMPARE(song.title, QString("Titre de repli"));
        QCOMPARE(song.sections.size(), 4);
        QCOMPARE(song.sections.at(0).label, QString("Couplet 1"));
        QCOMPARE(song.sections.at(1).label, QString("Couplet 2"));
        QCOMPARE(song.sections.at(2).label, QString("Refrain"));
        QCOMPARE(song.sections.at(3).label, QString("Couplet 3"));
    }

    void warnsAboutProblemsInsteadOfGuessing()
    {
        SongParseResult result = parseSongText("Refrain\n\nCouplet 1\nUne ligne");
        QCOMPARE(result.song.sections.size(), 1);  // la reprise sans définition est ignorée…
        QCOMPARE(result.warnings.size(), 2);       // …et signalée, comme l'absence de titre

        result = parseSongText("   \n\n");
        QVERIFY(result.song.sections.isEmpty());
        QVERIFY(!result.warnings.isEmpty());
    }

    void sameHeadingWithDifferentTextIsKeptDistinct()
    {
        const Song song = parseSongText("Titre: T\n\nRefrain\nVersion A\n\nRefrain\nVersion B").song;
        QCOMPARE(song.sections.size(), 2);
        QCOMPARE(song.sections.at(0).label, QString("Refrain"));
        QCOMPARE(song.sections.at(1).label, QString("Refrain (2)"));
        QCOMPARE(song.sections.at(1).text, QString("Version B"));
    }

    void exportedTextParsesBackToTheSameSong()
    {
        const Song original = parseSongText(
            "Titre: Aller-retour\nAuteur: Quelqu'un\n\nCouplet 1\nA\nB\n\nRefrain\nC\n\nCouplet 2\nD\n\nRefrain\n\nFin\nE").song;
        const Song again = parseSongText(songToText(original)).song;

        QCOMPARE(again.title, original.title);
        QCOMPARE(again.author, original.author);
        QCOMPARE(again.sections.size(), original.sections.size());
        for (int i = 0; i < original.sections.size(); ++i) {
            QCOMPARE(again.sections.at(i).label, original.sections.at(i).label);
            QCOMPARE(again.sections.at(i).kind, original.sections.at(i).kind);
            QCOMPARE(again.sections.at(i).text, original.sections.at(i).text);
        }
        QStringList originalOrder, againOrder;
        for (const SongSection &section : original.orderedSections())
            originalOrder << section.label;
        for (const SongSection &section : again.orderedSections())
            againOrder << section.label;
        QCOMPARE(againOrder, originalOrder);
    }

    // --- Références bibliques -----------------------------------------------

    void parsesReferences_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("book");
        QTest::addColumn<int>("chapter");
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");

        QTest::newRow("nom complet") << "Jean 3:16" << 43 << 3 << 16 << 16;
        QTest::newRow("plage") << "Jean 3:16-18" << 43 << 3 << 16 << 18;
        QTest::newRow("point") << "Jn 3.16" << 43 << 3 << 16 << 16;
        QTest::newRow("virgule et tiret long") << "jean 3,16–18" << 43 << 3 << 16 << 18;
        QTest::newRow("casse et accents") << "GENESE 1:1" << 1 << 1 << 1 << 1;
        QTest::newRow("chapitre entier") << "Psaume 23" << 19 << 23 << 0 << 0;
        QTest::newRow("abréviation") << "Ps 23:1-3" << 19 << 23 << 1 << 3;
        QTest::newRow("livre numéroté") << "1 Corinthiens 13:4-7" << 46 << 13 << 4 << 7;
        QTest::newRow("numéro collé") << "1Co 13" << 46 << 13 << 0 << 0;
        QTest::newRow("chiffres romains") << "II Timothée 1:7" << 55 << 1 << 7 << 7;
        QTest::newRow("épître de Jean") << "1 Jean 4:8" << 62 << 4 << 8 << 8;
        QTest::newRow("osis") << "Rev 21:4" << 66 << 21 << 4 << 4;
        QTest::newRow("début de nom") << "Apoc 1:8" << 66 << 1 << 8 << 8;
        QTest::newRow("préfixe non ambigu") << "Deut 6:4" << 5 << 6 << 4 << 4;
        QTest::newRow("sans espace") << "Jean3:16" << 43 << 3 << 16 << 16;
        QTest::newRow("nom composé") << "Cantique des cantiques 2:1" << 22 << 2 << 1 << 1;
        QTest::newRow("isaïe") << "Isaïe 40:31" << 23 << 40 << 31 << 31;
        QTest::newRow("espaces") << "   Luc   2 : 10 - 11  " << 42 << 2 << 10 << 11;
    }

    void parsesReferences()
    {
        QFETCH(QString, text);
        QFETCH(int, book);
        QFETCH(int, chapter);
        QFETCH(int, from);
        QFETCH(int, to);

        const BibleReferenceParse result = parseBibleReference(text);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.reference.book, book);
        QCOMPARE(result.reference.chapter, chapter);
        QCOMPARE(result.reference.verseFrom, from);
        QCOMPARE(result.reference.verseTo, to);
    }

    void rejectsReferencesItCannotUnderstand()
    {
        QVERIFY(!parseBibleReference("").error.isEmpty());
        QVERIFY(!parseBibleReference("Jean").error.isEmpty());                 // pas de chapitre
        QVERIFY(parseBibleReference("Livre inventé 3:1").error.contains("inconnu"));
        QVERIFY(parseBibleReference("Jean 3:18-16").error.contains("invalide"));
        QVERIFY(!parseBibleReference("Jean 0:1").error.isEmpty());
        QVERIFY(!parseBibleReference("Jean 3:16").reference.wholeChapter());

        // « Phi » peut être Philippiens ou Philémon : on demande de préciser.
        const BibleReferenceParse ambiguous = parseBibleReference("Phi 2:5");
        QVERIFY2(ambiguous.error.contains("plusieurs"), qPrintable(ambiguous.error));
        QVERIFY(!ambiguous.reference.isValid());
    }

    void formatsReferences()
    {
        QCOMPARE(formatBibleReference({ 43, 3, 16, 18 }), QString("Jean 3:16-18"));
        QCOMPARE(formatBibleReference({ 43, 3, 16, 16 }), QString("Jean 3:16"));
        QCOMPARE(formatBibleReference({ 19, 23, 0, 0 }), QString("Psaumes 23"));
        QCOMPARE(formatBibleReference({}), QString());

        // Le nom du livre est celui de la traduction quand elle le donne.
        BibleTranslation translation;
        translation.books = { { 19, "Ps", "Psaume", 150 } };
        QCOMPARE(formatBibleReference({ 19, 23, 1, 1 }, &translation), QString("Psaume 23:1"));
        QCOMPARE(formatBibleReference({ 43, 1, 1, 1 }, &translation), QString("Jean 1:1"));
    }

    // --- Passages : ce que saisit une régie pressée, en français comme en anglais --------------

    void parsesPassages_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("book");
        QTest::addColumn<QString>("spans");      // « chapitre:verset-chapitre:verset », plages séparées par « | »
        QTest::addColumn<QString>("formatted");

        QTest::newRow("verset") << "Jean 3:16" << 43 << "3:16-3:16" << "Jean 3:16";
        QTest::newRow("plage") << "Jean 3:16-18" << 43 << "3:16-3:18" << "Jean 3:16-18";
        QTest::newRow("chapitre") << "Psaume 23" << 19 << "23:0-23:0" << "Psaumes 23";
        QTest::newRow("chapitres") << "Ps 23-24" << 19 << "23:0-24:0" << "Psaumes 23-24";
        QTest::newRow("à cheval sur deux chapitres") << "Jean 3:16-4:2" << 43 << "3:16-4:2" << "Jean 3:16-4:2";
        QTest::newRow("du début d'un chapitre") << "Jean 3-4:2" << 43 << "3:0-4:2" << "Jean 3-4:2";
        QTest::newRow("liste de versets") << "1 Co 13:4-7, 13" << 46 << "13:4-13:7|13:13-13:13" << "1 Corinthiens 13:4-7, 13";
        QTest::newRow("liste longue") << "Jean 3:16,18,20-22" << 43 << "3:16-3:16|3:18-3:18|3:20-3:22" << "Jean 3:16, 18, 20-22";
        QTest::newRow("deux chapitres") << "Rm 8:28 ; 12:1-2" << 45 << "8:28-8:28|12:1-12:2" << "Romains 8:28 ; 12:1-2";
        QTest::newRow("chapitre puis versets") << "Ps 23; 24:1" << 19 << "23:0-23:0|24:1-24:1" << "Psaumes 23 ; 24:1";
        QTest::newRow("notation française") << "Jn 3,16-18" << 43 << "3:16-3:18" << "Jean 3:16-18";
        QTest::newRow("française, versets séparés") << "Jn 3,16.18" << 43 << "3:16-3:16|3:18-3:18" << "Jean 3:16, 18";
        QTest::newRow("française, à cheval") << "Jn 3,36–4,2" << 43 << "3:36-4:2" << "Jean 3:36-4:2";
        QTest::newRow("saisie rapide") << "jn 3 16" << 43 << "3:16-3:16" << "Jean 3:16";
        QTest::newRow("saisie rapide, plage") << "jn 3 16 18" << 43 << "3:16-3:18" << "Jean 3:16-18";
        QTest::newRow("saisie rapide, tiret") << "ps 23 1-3" << 19 << "23:1-23:3" << "Psaumes 23:1-3";
        QTest::newRow("collé") << "jn3:16" << 43 << "3:16-3:16" << "Jean 3:16";
        QTest::newRow("abréviation pointée") << "Gen. 1:1" << 1 << "1:1-1:1" << "Genèse 1:1";
        QTest::newRow("livre numéroté") << "2 Tm 1:7" << 55 << "1:7-1:7" << "2 Timothée 1:7";
        QTest::newRow("chiffres romains") << "II Timothée 1:7" << 55 << "1:7-1:7" << "2 Timothée 1:7";
        QTest::newRow("espaces") << "  Luc   2 : 10 - 11 " << 42 << "2:10-2:11" << "Luc 2:10-11";
        // En anglais : noms, abréviations courantes.
        QTest::newRow("anglais") << "John 3:16" << 43 << "3:16-3:16" << "Jean 3:16";
        QTest::newRow("anglais, chapitre") << "Genesis 1" << 1 << "1:0-1:0" << "Genèse 1";
        QTest::newRow("anglais, abréviation") << "Matt 5:3-10" << 40 << "5:3-5:10" << "Matthieu 5:3-10";
        QTest::newRow("anglais, livre numéroté") << "1 Kings 8:27" << 11 << "8:27-8:27" << "1 Rois 8:27";
        QTest::newRow("anglais, nom composé") << "Song of Solomon 2:1" << 22 << "2:1-2:1" << "Cantique des cantiques 2:1";
        QTest::newRow("anglais, psaume") << "Psalm 23:1" << 19 << "23:1-23:1" << "Psaumes 23:1";
        QTest::newRow("anglais, Phil") << "Phil 4:13" << 50 << "4:13-4:13" << "Philippiens 4:13";
        QTest::newRow("anglais, Philem") << "Philem 1:6" << 57 << "1:6-1:6" << "Philémon 1:6";
        QTest::newRow("anglais, apocalypse") << "Revelation 21:4" << 66 << "21:4-21:4" << "Apocalypse 21:4";
        QTest::newRow("anglais, début de nom") << "Deuter 6:4" << 5 << "6:4-6:4" << "Deutéronome 6:4";
        // Le livre seul : pour l'ouvrir et le parcourir.
        QTest::newRow("livre seul") << "Apocalypse" << 66 << "" << "Apocalypse";
        QTest::newRow("livre numéroté seul") << "3 Jean" << 64 << "" << "3 Jean";
    }

    void parsesPassages()
    {
        QFETCH(QString, text);
        QFETCH(int, book);
        QFETCH(QString, spans);
        QFETCH(QString, formatted);

        const BiblePassageParse result = parseBiblePassage(text);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.passage.book, book);
        QStringList found;
        for (const BibleSpan &span : result.passage.spans)
            found << QStringLiteral("%1:%2-%3:%4").arg(span.chapterFrom).arg(span.verseFrom).arg(span.chapterTo).arg(span.verseTo);
        QCOMPARE(found.join('|'), spans);
        QCOMPARE(result.passage.bookOnly(), spans.isEmpty());
        QCOMPARE(formatBiblePassage(result.passage), formatted);
        // Ce qui est affiché se relit à l'identique.
        const BiblePassageParse again = parseBiblePassage(formatted);
        QVERIFY2(again.error.isEmpty(), qPrintable(again.error));
        QCOMPARE(again.passage.book, result.passage.book);
        QVERIFY(again.passage.spans == result.passage.spans);
    }

    void rejectsPassagesItCannotUnderstand()
    {
        QVERIFY(!parseBiblePassage("").error.isEmpty());
        QVERIFY(!parseBiblePassage("   ").error.isEmpty());
        QVERIFY(parseBiblePassage("23").error.contains("manquant"));
        QVERIFY(parseBiblePassage("Livre inventé 3:1").error.contains("inconnu"));
        QVERIFY(parseBiblePassage("Jean 3:18-16").error.contains("invalide"));
        QVERIFY(parseBiblePassage("Jean 4-3").error.contains("invalide"));
        QVERIFY(parseBiblePassage("Jean 4:2-3:1").error.contains("invalide"));
        QVERIFY(!parseBiblePassage("Jean 0:1").error.isEmpty());
        QVERIFY(!parseBiblePassage("Jean 3:0").error.isEmpty());
        for (const char *text : { "Jean 3:", "Jean 3:16-", "Jean 3;;4", "Jean 3:16;", "Jean 3:a", "Jean 3:16 et 17", "Jean 12345:1", "Jean -3" })
            QVERIFY2(!parseBiblePassage(text).error.isEmpty(), text);
        // Un refus ne laisse aucun morceau de passage derrière lui.
        QVERIFY(!parseBiblePassage("Jean 3:16, x").passage.isValid());

        // « Phi » : Philippiens ou Philémon ? « Jud » : Juges (Judges) ou Jude ? On demande de préciser.
        QVERIFY2(parseBiblePassage("Phi 2:5").error.contains("plusieurs"), qPrintable(parseBiblePassage("Phi 2:5").error));
        QVERIFY2(parseBiblePassage("Jud 1:3").error.contains("plusieurs"), qPrintable(parseBiblePassage("Jud 1:3").error));
    }

    void bookNamesNeverDesignateTwoBooks()
    {
        // Français, anglais, abréviations, OSIS : aucune écriture ne peut désigner deux livres.
        QVERIFY2(bookNameConflicts().isEmpty(), qPrintable(bookNameConflicts().join("; ")));
        for (int number = 1; number <= 66; ++number) {
            QVERIFY(!englishBookName(number).isEmpty());
            // Le nom anglais comme le nom français désignent bien ce livre.
            QCOMPARE(parseBiblePassage(englishBookName(number)).passage.book, number);
            QCOMPARE(parseBiblePassage(canonBook(number)->name).passage.book, number);
            QCOMPARE(parseBiblePassage(canonBook(number)->osis + " 1").passage.book, number);
        }
        QVERIFY(englishBookName(0).isEmpty());
        QVERIFY(englishBookName(67).isEmpty());
    }

    void formatsRangesOfVersesActuallyFound()
    {
        QCOMPARE(formatVerseRange({ 43, 3, 16, {} }, { 43, 3, 16, {} }), QString("Jean 3:16"));
        QCOMPARE(formatVerseRange({ 43, 3, 16, {} }, { 43, 3, 18, {} }), QString("Jean 3:16-18"));
        QCOMPARE(formatVerseRange({ 43, 3, 36, {} }, { 43, 4, 2, {} }), QString("Jean 3:36-4:2"));
        QCOMPARE(formatVerseRange({}, {}), QString());
        BibleTranslation translation;
        translation.books = { { 19, "Ps", "Psaume", 150 } };
        QCOMPARE(formatVerseRange({ 19, 23, 1, {} }, { 19, 23, 3, {} }, &translation), QString("Psaume 23:1-3"));
        QCOMPARE(bibleBookName(19, &translation), QString("Psaume"));
        QCOMPARE(bibleBookName(43, &translation), QString("Jean"));
        QCOMPARE(bibleBookName(99), QString());
    }

    void canonHasSixtySixBooksWithUniqueNames()
    {
        QCOMPARE(canonBooks().size(), 66);
        QSet<QString> osis, names;
        for (const CanonBook &book : canonBooks()) {
            QCOMPARE(book.number, int(osis.size()) + 1);  // numérotation continue
            osis.insert(book.osis.toLower());
            names.insert(normalizeForSearch(book.name));
            // Chaque livre se retrouve par son nom, son identifiant OSIS et ses abréviations.
            QCOMPARE(parseBibleReference(book.name + " 1").reference.book, book.number);
            QCOMPARE(parseBibleReference(book.osis + " 1").reference.book, book.number);
            for (const QString &alias : book.aliases)
                QCOMPARE(parseBibleReference(alias + " 1").reference.book, book.number);
        }
        QCOMPARE(osis.size(), 66);
        QCOMPARE(names.size(), 66);
        QCOMPARE(bookNumberForOsis("john"), 43);
        QCOMPARE(bookNumberForOsis("Inconnu"), 0);
    }

    // --- Import d'une traduction ----------------------------------------------

    void importsBibleJson()
    {
        const BibleImportResult result = parseBibleJson(bibleJson());
        QVERIFY2(result.ok, qPrintable(result.error));
        QVERIFY(result.warnings.isEmpty());
        QCOMPARE(result.translation.name, QString("Traduction d'exemple"));
        QCOMPARE(result.translation.provenance.rightsStatus, QString("owned"));
        QCOMPARE(result.translation.books.size(), 1);
        QCOMPARE(result.translation.books.constFirst().number, 43);
        QCOMPARE(result.translation.books.constFirst().chapterCount, 2);
        QCOMPARE(result.verses.size(), 3);  // le verset vide est ignoré
        QCOMPARE(result.verses.constLast().chapter, 2);
        QCOMPARE(result.verses.constLast().text, QString("Fictif 2:1"));
    }

    void warnsWhenRightsAreNotDeclared()
    {
        const BibleImportResult result = parseBibleJson(bibleJson("John", ""));
        QVERIFY(result.ok);
        QCOMPARE(result.translation.provenance.rightsStatus, QString("unknown"));
        QCOMPARE(result.warnings.size(), 1);
    }

    void rejectsInvalidBibleFiles()
    {
        QVERIFY(parseBibleJson("pas du json").error.contains("illisible"));
        QVERIFY(parseBibleJson("{\"format\":\"autre\"}").error.contains("lyne-bible"));
        QVERIFY(parseBibleJson("{\"format\":\"lyne-bible\",\"version\":7}").error.contains("Version 7"));
        QVERIFY(parseBibleJson(bibleJson("Jeann")).error.contains("inconnu"));

        QJsonObject root = QJsonDocument::fromJson(bibleJson()).object();
        QJsonArray books = root.value("books").toArray();
        books.append(books.at(0));
        root.insert("books", books);
        QVERIFY(parseBibleJson(QJsonDocument(root).toJson()).error.contains("deux fois"));

        root.insert("books", QJsonArray { QJsonObject { { "osis", "John" }, { "chapters", QJsonArray { QJsonArray { 12 } } } } });
        QVERIFY(parseBibleJson(QJsonDocument(root).toJson()).error.contains("texte"));

        root.insert("books", QJsonArray());
        QVERIFY(!parseBibleJson(QJsonDocument(root).toJson()).ok);

        QVERIFY(loadBibleFile("/chemin/inexistant.json").error.contains("Impossible"));
    }

    // --- Diapositives ------------------------------------------------------------

    void splitsLinesIntoBalancedGroups()
    {
        const QStringList six { "1", "2", "3", "4", "5", "6" };
        auto sizes = [](const QList<QStringList> &groups) {
            QList<int> result;
            for (const QStringList &group : groups)
                result << int(group.size());
            return result;
        };
        QCOMPARE(sizes(SlideBuilder::splitLines(six, 4)), (QList<int> { 3, 3 }));
        QCOMPARE(sizes(SlideBuilder::splitLines(six.mid(0, 5), 4)), (QList<int> { 3, 2 }));
        QCOMPARE(sizes(SlideBuilder::splitLines(six.mid(0, 4), 4)), (QList<int> { 4 }));
        QCOMPARE(sizes(SlideBuilder::splitLines(six, 2)), (QList<int> { 2, 2, 2 }));
        QCOMPARE(sizes(SlideBuilder::splitLines(six, 0)), (QList<int> { 1, 1, 1, 1, 1, 1 }));
        QVERIFY(SlideBuilder::splitLines({}, 4).isEmpty());
        QCOMPARE(SlideBuilder::splitLines(six, 4).constFirst(), (QStringList { "1", "2", "3" }));  // ordre conservé
    }

    void buildsSongSlidesInPresentationOrder()
    {
        const Song song = parseSongText(
            "Titre: T\nAuteur: A\nCopyright: C\n\nCouplet 1\nl1\nl2\nl3\nl4\nl5\nl6\n\nRefrain\nr1\nr2\n\nRefrain").song;
        const ServiceItem item = SlideBuilder::songItem(song);

        QCOMPARE(item.kind, QString("song"));
        QCOMPARE(item.title, QString("T"));
        QCOMPARE(item.payload.value("songId").toString(), song.id);
        QCOMPARE(item.slides.size(), 4);  // couplet coupé en deux, refrain, reprise du refrain
        QCOMPARE(item.slides.at(0).label, QString("Couplet 1 (1/2)"));
        QCOMPARE(item.slides.at(1).label, QString("Couplet 1 (2/2)"));
        QCOMPARE(item.slides.at(2).label, QString("Refrain"));
        QCOMPARE(item.slides.at(3).label, QString("Refrain"));
        QCOMPARE(objectTexts(item.slides.at(0), "body"), QStringList { "l1\nl2\nl3" });
        QCOMPARE(objectTexts(item.slides.at(1), "body"), QStringList { "l4\nl5\nl6" });

        // Les mentions n'apparaissent que sur la première diapositive.
        QCOMPARE(objectTexts(item.slides.at(0), "caption"), QStringList { "A · C" });
        QVERIFY(objectTexts(item.slides.at(1), "caption").isEmpty());

        // Chaque diapositive et chaque objet a son identifiant.
        QSet<QString> ids;
        for (const Slide &slide : item.slides)
            ids.insert(slide.id);
        QCOMPARE(ids.size(), 4);
        QCOMPARE(item.slides.at(0).content.value("layout").toString(), QString("lyrics"));
        QCOMPARE(item.slides.at(0).content.value("background").toObject().value("type").toString(), QString("theme"));
    }

    void buildsScriptureSlidesWithReferences()
    {
        BibleTranslation translation;
        translation.id = "ex";
        translation.abbreviation = "EX";
        translation.books = { { 43, "John", "Jean", 21 } };
        QList<BibleVerse> verses;
        for (int verse = 16; verse <= 20; ++verse)
            verses.append({ 43, 3, verse, QStringLiteral("Texte fictif du verset %1.").arg(verse) });

        const ServiceItem item = SlideBuilder::scriptureItem(translation, { 43, 3, 16, 99 }, verses);
        QCOMPARE(item.kind, QString("bible"));
        QCOMPARE(item.title, QString("Jean 3:16-20"));  // plage réellement trouvée
        QCOMPARE(item.payload.value("translationId").toString(), QString("ex"));
        QCOMPARE(item.slides.size(), 3);  // 16-17, 18-19, 20
        QCOMPARE(item.slides.at(0).label, QString("Jean 3:16-17"));
        QCOMPARE(item.slides.at(2).label, QString("Jean 3:20"));
        QCOMPARE(objectTexts(item.slides.at(0), "body"),
                 QStringList { "16 Texte fictif du verset 16. 17 Texte fictif du verset 17." });
        QCOMPARE(objectTexts(item.slides.at(0), "caption"), QStringList { "Jean 3:16-17 — EX" });

        // Un verset très long occupe seul sa diapositive.
        SlideBuilder::Options options;
        options.maxScriptureChars = 30;
        QCOMPARE(SlideBuilder::scriptureSlides(translation, { 43, 3, 16, 20 }, verses, options).size(), 5);

        // Chapitre entier : le titre reste « Jean 3 ».
        QCOMPARE(SlideBuilder::scriptureItem(translation, { 43, 3, 0, 0 }, verses).title, QString("Jean 3"));
    }

    void buildsOtherItems()
    {
        const ServiceItem announcement = SlideBuilder::announcementItem("Repas partagé", "Dimanche à midi");
        QCOMPARE(announcement.kind, QString("announcement"));
        QCOMPARE(announcement.slides.size(), 1);
        QCOMPARE(objectTexts(announcement.slides.constFirst(), "title"), QStringList { "Repas partagé" });
        QCOMPARE(objectTexts(announcement.slides.constFirst(), "body"), QStringList { "Dimanche à midi" });
        QVERIFY(!announcement.themeId.isEmpty());

        MediaAsset asset;
        asset.id = "m1";
        asset.name = "Clip d'accueil";
        asset.kind = "video";
        asset.durationMs = 90500;
        const ServiceItem media = SlideBuilder::mediaItem(asset);
        QCOMPARE(media.kind, QString("media"));
        QCOMPARE(media.durationSec, 90);
        QCOMPARE(media.payload.value("mediaId").toString(), QString("m1"));
        QVERIFY(media.payload.value("autoplay").toBool());
        const QJsonObject background = media.slides.constFirst().content.value("background").toObject();
        QCOMPARE(background.value("type").toString(), QString("media"));
        QCOMPARE(background.value("mediaId").toString(), QString("m1"));

        const ServiceItem countdown = SlideBuilder::countdownItem(305, "Le culte commence bientôt");
        QCOMPARE(countdown.kind, QString("countdown"));
        QCOMPARE(countdown.title, QString("Compte à rebours 5:05"));
        QCOMPARE(countdown.durationSec, 305);
        const QJsonObject clock = countdown.slides.constFirst().content.value("objects").toArray().at(0).toObject();
        QCOMPARE(clock.value("type").toString(), QString("countdown"));
        QCOMPARE(clock.value("seconds").toInt(), 305);
        QCOMPARE(SlideBuilder::countdownItem(-5, {}).payload.value("seconds").toInt(), 0);

        QCOMPARE(SlideBuilder::sectionItem("Louange").kind, QString("section"));
        QVERIFY(SlideBuilder::sectionItem("Louange").slides.isEmpty());
        QCOMPARE(SlideBuilder::freeItem({}).slides.size(), 1);
    }
};

QTEST_GUILESS_MAIN(ContentTest)
#include "tst_content.moc"
