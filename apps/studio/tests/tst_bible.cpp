// Espace Bible : recherche par mots hors du fil de l'interface, plages de versets, mise en page,
// comparaison, navigation, historique, favoris, ajout au déroulé et envoi à l'antenne.
//
// Tous les textes de ces essais sont inventés : aucune traduction biblique n'est citée.

#include "app/BibleDesk.h"
#include "app/StudioController.h"
#include "content/Bible.h"
#include "content/BuiltinThemes.h"
#include "content/BibleSearch.h"
#include "content/SlideBuilder.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

// Une « traduction » d'essai : Jean 3 (20 versets) et 4 (6 versets), Psaumes 23 (4 versets).
QList<BibleVerse> fictionalVerses(const QString &tongue)
{
    QList<BibleVerse> verses;
    const bool french = tongue == QLatin1String("fr");
    for (int verse = 1; verse <= 20; ++verse)
        verses.append({ 43, 3, verse, (french ? QStringLiteral("Phrase inventée numéro %1 du troisième chapitre") : QStringLiteral("Invented sentence number %1 of chapter three")).arg(verse) });
    verses[15].text = french ? QStringLiteral("La lumière du matin éclaire le chemin des marcheurs")
                             : QStringLiteral("The morning light shines on the walkers' path");
    verses[16].text = french ? QStringLiteral("Le veilleur garde la porte jusqu'à l'aube ; le cœur léger, il chante")
                             : QStringLiteral("The watchman keeps the gate until dawn");
    for (int verse = 1; verse <= 6; ++verse)
        verses.append({ 43, 4, verse, (french ? QStringLiteral("Près du puits, parole inventée %1") : QStringLiteral("By the well, invented word %1")).arg(verse) });
    for (int verse = 1; verse <= 4; ++verse)
        verses.append({ 19, 23, verse, (french ? QStringLiteral("Le berger compte ses brebis, strophe %1") : QStringLiteral("The shepherd counts the sheep, stanza %1")).arg(verse) });
    return verses;
}

BibleTranslation fictionalTranslation(const QString &tongue)
{
    BibleTranslation translation;
    const bool french = tongue == QLatin1String("fr");
    translation.name = french ? QStringLiteral("Essai français") : QStringLiteral("English trial");
    translation.abbreviation = french ? QStringLiteral("ESF") : QStringLiteral("ENT");
    translation.language = tongue;
    translation.books = { { 19, QStringLiteral("Ps"), french ? QStringLiteral("Psaumes") : QStringLiteral("Psalms"), 23 },
                          { 43, QStringLiteral("John"), french ? QStringLiteral("Jean") : QStringLiteral("John"), 4 } };
    translation.provenance.source = QStringLiteral("Texte inventé pour les essais");
    translation.provenance.rightsStatus = QStringLiteral("owned");
    return translation;
}

} // namespace

class BibleTest : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<ServiceDocument> m_document;
    std::unique_ptr<LiveSession> m_live;
    std::unique_ptr<StudioController> m_studio;
    std::unique_ptr<BibleDesk> m_desk;
    QString m_french;
    QString m_english;

    void openDesk()
    {
        m_desk.reset();
        m_desk = std::make_unique<BibleDesk>(m_library.get(), m_studio.get(), m_live.get());
    }

private slots:
    // Un vrai fichier de traduction, à la demande (LYNE_BIBLE_FILE=…/fichier.lyne-bible.json) : importé par le même
    // chemin que le bouton « Importer », dans une bibliothèque temporaire, puis relu. Sans la variable, l'essai est sauté.
    void aRealTranslationFileImportsWhenOneIsGiven()
    {
        const QString path = qEnvironmentVariable("LYNE_BIBLE_FILE");
        if (path.isEmpty())
            QSKIP("LYNE_BIBLE_FILE absent : l'essai d'un vrai fichier de traduction se lance à la demande");
        QElapsedTimer clock;
        clock.start();
        BibleImportResult parsed = loadBibleFile(path);
        QVERIFY2(parsed.ok, qPrintable(parsed.error));
        const qint64 readMs = clock.restart();
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        QVERIFY(library.importTranslation(parsed.translation, parsed.verses));
        const qint64 importMs = clock.restart();
        const auto verse = [&](int book, int chapter, int number) {
            const QList<BibleVerse> found = library.verses(parsed.translation.id, book, chapter, number, number);
            return found.isEmpty() ? QString() : found.constFirst().text;
        };
        const QList<BibleVerse> hits = library.searchVerses(parsed.translation.id, QStringLiteral("lumière"), 50);
        const qint64 searchMs = clock.elapsed();
        qInfo().noquote() << QStringLiteral("%1 (%2) : %3 versets ; lecture %4 ms, import %5 ms, recherche « lumière » %6 ms (%7 résultats) ; "
                                            "avertissements : %8")
                                 .arg(parsed.translation.name, parsed.translation.abbreviation).arg(parsed.verses.size())
                                 .arg(readMs).arg(importMs).arg(searchMs).arg(hits.size()).arg(parsed.warnings.join(QStringLiteral(" / ")));
        for (const auto &[label, book, chapter, number] : { std::tuple { "Genèse 1:1", 1, 1, 1 }, std::tuple { "Psaume 23:1", 19, 23, 1 },
                                                            std::tuple { "Jean 3:16", 43, 3, 16 }, std::tuple { "Apocalypse 22:21", 66, 22, 21 } }) {
            const QString text = verse(book, chapter, number);
            qInfo().noquote() << label << ":" << text;
            QVERIFY2(!text.isEmpty() && !text.contains(QChar(0x00B6)), label);   // présent, sans marque ¶
        }
        QVERIFY(!hits.isEmpty());
    }

    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = std::make_unique<Library>();
        QVERIFY2(m_library->open(m_dir->filePath("bibliotheque")), qPrintable(m_library->lastError()));
        BibleTranslation french = fictionalTranslation("fr");
        QVERIFY(m_library->importTranslation(french, fictionalVerses("fr")));
        BibleTranslation english = fictionalTranslation("en");
        QVERIFY(m_library->importTranslation(english, fictionalVerses("en")));
        m_french = french.id;
        m_english = english.id;
        m_document = std::make_unique<ServiceDocument>(m_library.get());
        m_live = std::make_unique<LiveSession>(m_document.get(), m_library.get());
        m_studio = std::make_unique<StudioController>(m_library.get(), m_document.get(), m_live.get());
        openDesk();
        m_desk->setTranslationId(m_french);
    }

    void cleanup()
    {
        m_desk.reset();
        m_studio.reset();
        m_live.reset();
        m_document.reset();
        m_library.reset();
        m_dir.reset();
    }

    // --- Index et recherche par mots --------------------------------------------------------

    void wordsAreFoundWhateverTheirAccentsOrCase()
    {
        BibleIndex index;
        index.add("fr", fictionalVerses("fr"));
        const auto found = [&](const QString &query) {
            QStringList references;
            for (const BibleHit &hit : index.search(query, { "fr" }, 50).hits)
                references << QStringLiteral("%1 %2:%3").arg(hit.book).arg(hit.chapter).arg(hit.verse);
            return references.join(", ");
        };
        QCOMPARE(found("lumière"), QString("43 3:16"));
        QCOMPARE(found("LUMIERE"), QString("43 3:16"));
        QCOMPARE(found("eclaire matin"), QString("43 3:16"));      // tous les mots, dans n'importe quel ordre
        QCOMPARE(found("coeur"), QString("43 3:17"));              // « cœur »
        QCOMPARE(found("veil"), QString("43 3:17"));               // début de mot
        QCOMPARE(found("clair"), QString());                       // pas au milieu d'un mot (« éclaire »)
        QCOMPARE(found("\"lumière du matin\""), QString("43 3:16"));
        QCOMPARE(found("\"matin du lumière\""), QString());        // une expression se cherche telle quelle
        QCOMPARE(found("« jusqu'à l'aube » veilleur"), QString("43 3:17"));
        QCOMPARE(found("berger strophe"), QString("19 23:1, 19 23:2, 19 23:3, 19 23:4"));   // dans l'ordre des livres
        QCOMPARE(found("lumière berger"), QString());              // jamais dans le même verset
        QCOMPARE(found("l"), QString());                           // une lettre seule ne cherche rien
        QCOMPARE(found(""), QString());
        QCOMPARE(found("   "), QString());
    }

    void searchReportsTheTotalBeyondItsLimitAndCanStayInOneBook()
    {
        BibleIndex index;
        index.add("fr", fictionalVerses("fr"));
        index.add("en", fictionalVerses("en"));
        const BibleIndex::Result limited = index.search("phrase inventée", { "fr" }, 5);
        QCOMPARE(limited.hits.size(), 5);
        QCOMPARE(limited.total, 18);                               // 20 versets du chapitre, moins les deux réécrits
        QCOMPARE(index.search("inventee", { "fr" }, 50, 43).total, 24);   // Jean 3 et 4
        QCOMPARE(index.search("inventee", { "fr" }, 50, 19).total, 0);    // rien dans les Psaumes
        // Plusieurs traductions : chacune la sienne, sans mélange.
        const BibleIndex::Result both = index.search("well puits", { "fr", "en" }, 50);
        QCOMPARE(both.total, 0);
        QCOMPARE(index.search("puits", { "fr", "en" }, 50).total, 6);
        QCOMPARE(index.search("well", { "fr", "en" }, 50).hits.constFirst().translationId, QString("en"));
        QCOMPARE(index.search("well", { "inconnue" }, 50).total, 0);
        QCOMPARE(index.verseCount("fr"), 30);
        QVERIFY(!index.has("inconnue"));
    }

    void foundWordsAreMarkedAndNothingElseIsTrusted()
    {
        const QStringList terms = BibleIndex::terms("LUMIERE \"du matin\"");
        QCOMPARE(terms, QStringList({ "du matin", "lumiere" }));
        QCOMPARE(BibleIndex::highlight("La lumière du matin éclaire", terms), QString("La <b>lumière</b> <b>du</b> <b>matin</b> éclaire"));
        // Le texte d'un verset n'est jamais pris pour du balisage.
        QCOMPARE(BibleIndex::highlight("a < b & <i>lumière</i>", { "lumiere" }), QString("a &lt; b &amp; &lt;i&gt;<b>lumière</b>&lt;/i&gt;"));
        QCOMPARE(BibleIndex::highlight("", { "x" }), QString());
    }

    void aWholeBibleIsSearchedQuicklyEnoughToTypeFreely()
    {
        // Une traduction entière compte environ 31 000 versets : on en fabrique autant, en mots inventés.
        const QStringList words { "matin", "lumière", "chemin", "veilleur", "porte", "aube", "puits", "berger", "brebis", "source",
                                  "montagne", "rivière", "moisson", "semeur", "récolte", "étoile", "nuage", "pierre", "sentier", "village" };
        QList<BibleVerse> verses;
        verses.reserve(31000);
        for (int i = 0; i < 31000; ++i) {
            QStringList parts;
            for (int w = 0; w < 18; ++w)
                parts << words.at((i * 7 + w * 13 + i / 11) % words.size());
            verses.append({ 1 + i / 500, 1 + (i % 500) / 25, 1 + i % 25, parts.join(' ') });
        }
        BibleIndex index;
        QElapsedTimer clock;
        clock.start();
        index.add("grande", verses);
        const qint64 building = clock.restart();
        const BibleIndex::Result result = index.search("etoile sentier", { "grande" }, 200);
        const qint64 searching = clock.elapsed();
        qInfo("index de 31 000 versets : %lld ms ; recherche de deux mots : %lld ms (%d versets)", building, searching, result.total);
        QVERIFY(result.total > 0);
        QCOMPARE(result.hits.size(), qMin(200, result.total));
        QVERIFY2(searching < 400, "la recherche doit rester bien en dessous d'une demi-seconde");
    }

    void searchRunsOffTheInterfaceThreadAndOnlyTheLastRequestAnswers()
    {
        BibleSearch search(m_library->database().filePath());
        QSignalSpy finished(&search, &BibleSearch::finished);
        int last = 0;
        for (const char *query : { "l", "lu", "lum", "lumi", "lumière" })
            last = search.search(query, { m_french });
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() && finished.constLast().at(0).toInt() == last, 5000);
        const auto hits = finished.constLast().at(1).value<QList<BibleHit>>();
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.constFirst().verse, 16);
        QCOMPARE(finished.constLast().at(2).toInt(), 1);
        QVERIFY(finished.count() <= 5);

        // Une traduction importée après coup se cherche dès que l'index est relu.
        BibleTranslation later = fictionalTranslation("fr");
        later.name = "Importée après";
        later.abbreviation = "APR";
        QList<BibleVerse> verses { { 43, 1, 1, "Un mot introuvable ailleurs : zéphyrin" } };
        QVERIFY(m_library->importTranslation(later, verses));
        search.invalidate();
        const int request = search.search("zephyrin", { later.id, m_french });
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() && finished.constLast().at(0).toInt() == request, 5000);
        QCOMPARE(finished.constLast().at(2).toInt(), 1);
    }

    // --- Lecture des plages dans la base ------------------------------------------------------

    void rangesMayCrossChaptersAndStopWhereTheTranslationStops()
    {
        const auto labels = [&](int cf, int vf, int ct, int vt) {
            QStringList list;
            for (const BibleVerse &verse : m_library->versesBetween(m_french, 43, cf, vf, ct, vt))
                list << QStringLiteral("%1:%2").arg(verse.chapter).arg(verse.verse);
            return list.join(' ');
        };
        QCOMPARE(labels(3, 16, 3, 18), QString("3:16 3:17 3:18"));
        QCOMPARE(labels(3, 19, 4, 2), QString("3:19 3:20 4:1 4:2"));            // à cheval sur deux chapitres
        QCOMPARE(labels(4, 0, 4, 0), QString("4:1 4:2 4:3 4:4 4:5 4:6"));        // chapitre entier
        QCOMPARE(labels(4, 5, 4, 99), QString("4:5 4:6"));                       // au-delà de la fin : ce qui existe
        QCOMPARE(labels(7, 1, 7, 3), QString());                                 // chapitre absent
        QCOMPARE(m_library->chapterVerseCounts(m_french, 43), QList<int>({ 0, 0, 20, 6 }));
        QVERIFY(m_library->chapterVerseCounts(m_french, 66).isEmpty());
    }

    // --- Mise en page des passages ----------------------------------------------------------------

    void layoutOptionsDecideWhatEachSlideShows()
    {
        const BibleTranslation translation = m_library->translation(m_french);
        const QList<BibleVerse> verses = m_library->versesBetween(m_french, 43, 3, 16, 3, 18);
        const auto texts = [](const Slide &slide) {
            QStringList list;
            for (const QJsonValue &object : slide.content.value("objects").toArray())
                list << object.toObject().value("text").toString();
            return list;
        };

        SlideBuilder::Options options;
        QList<Slide> slides = SlideBuilder::scriptureSlides(translation, verses, options);
        QCOMPARE(slides.size(), 2);                                              // deux versets par diapositive
        QCOMPARE(slides.at(0).label, QString("Jean 3:16-17"));
        QVERIFY(texts(slides.at(0)).at(0).startsWith("16 La lumière"));
        QVERIFY(texts(slides.at(0)).at(0).contains(" 17 Le veilleur"));
        QCOMPARE(texts(slides.at(0)).at(1), QString("Jean 3:16-17 — ESF"));

        options.verseNumbers = false;
        options.verseLineBreaks = true;
        options.showAbbreviation = false;
        options.versesPerSlide = 3;
        options.maxScriptureChars = 600;
        slides = SlideBuilder::scriptureSlides(translation, verses, options);
        QCOMPARE(slides.size(), 1);
        QCOMPARE(texts(slides.at(0)).at(0).count('\n'), 2);                      // un verset par ligne
        QVERIFY(texts(slides.at(0)).at(0).startsWith("La lumière"));             // sans numéro
        QCOMPARE(texts(slides.at(0)).at(1), QString("Jean 3:16-18"));            // sans sigle

        options.showReference = false;
        slides = SlideBuilder::scriptureSlides(translation, verses, options);
        QCOMPARE(texts(slides.at(0)).size(), 1);                                 // plus de légende
        QCOMPARE(slides.at(0).label, QString("Jean 3:16-18"));                   // la régie garde son repère

        // À cheval sur deux chapitres : la légende le dit.
        options = {};
        slides = SlideBuilder::scriptureSlides(translation, m_library->versesBetween(m_french, 43, 3, 20, 4, 1), options);
        QCOMPARE(slides.size(), 1);
        QCOMPARE(slides.at(0).label, QString("Jean 3:20-4:1"));

        // Les réglages se gardent et se bornent.
        QCOMPARE(SlideBuilder::Options::fromJson(options.toJson()).toJson(), options.toJson());
        const SlideBuilder::Options wild = SlideBuilder::Options::fromJson({ { "versesPerSlide", 99 }, { "maxScriptureChars", 1 } });
        QCOMPARE(wild.versesPerSlide, 6);
        QCOMPARE(wild.maxScriptureChars, 80);
    }

    void aLongVerseIsCutAtTheEndOfASentenceRatherThanShrunk()
    {
        const QString sentence = "Une première phrase inventée, assez longue pour occuper la place. "
                                 "Une deuxième phrase la suit, avec une virgule au milieu ; puis une troisième, plus courte. "
                                 "Enfin la dernière ferme la marche.";
        const QStringList parts = SlideBuilder::splitLongText(sentence, 110);
        QVERIFY(parts.size() >= 2);
        for (const QString &part : parts)
            QVERIFY2(part.size() <= 110, qPrintable(part));
        QCOMPARE(parts.join(' '), sentence);                                     // rien n'est perdu ni ajouté
        QVERIFY(parts.constFirst().endsWith('.') || parts.constFirst().endsWith(';'));
        QCOMPARE(SlideBuilder::splitLongText("Court.", 110), QStringList({ "Court." }));
        QCOMPARE(SlideBuilder::splitLongText(QString(300, 'x'), 100).size(), 3); // un mot démesuré est coupé net

        BibleTranslation translation = m_library->translation(m_french);
        SlideBuilder::Options options;
        options.maxScriptureChars = 110;
        const QList<Slide> slides = SlideBuilder::scriptureSlides(translation, { { 43, 3, 16, sentence }, { 43, 3, 17, "Court." } }, options);
        QCOMPARE(slides.size(), parts.size() + 1);
        QCOMPARE(slides.at(0).label, QString("Jean 3:16 (1/%1)").arg(parts.size()));
        QVERIFY(slides.at(0).content.value("objects").toArray().at(0).toObject().value("text").toString().startsWith("16 Une première"));
        QVERIFY(!slides.at(1).content.value("objects").toArray().at(0).toObject().value("text").toString().startsWith("16"));
        QCOMPARE(slides.constLast().label, QString("Jean 3:17"));
    }

    // --- L'espace Bible -------------------------------------------------------------------------------

    void aReferenceTypedFastIsReadAtOnceWithItsContext()
    {
        m_desk->setQuery("jn 3 16");
        QCOMPARE(m_desk->mode(), QString("passage"));
        const QVariantMap passage = m_desk->passage();
        QCOMPARE(passage.value("reference").toString(), QString("Jean 3:16"));
        QCOMPARE(passage.value("verses").toList().size(), 1);
        QVERIFY(passage.value("verses").toList().at(0).toMap().value("text").toString().startsWith("La lumière"));
        QCOMPARE(passage.value("before").toList().size(), 2);                    // versets 14 et 15
        QCOMPARE(passage.value("before").toList().at(0).toMap().value("verse").toInt(), 14);
        QCOMPARE(passage.value("after").toList().at(1).toMap().value("verse").toInt(), 18);
        QVERIFY(passage.value("hasPrevious").toBool() && passage.value("hasNext").toBool());

        // En anglais, la même référence, dans la traduction choisie.
        m_desk->setQuery("John 3:16-4:2");
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:16-4:2"));
        QCOMPARE(m_desk->passage().value("verseCount").toInt(), 7);

        // Au début d'un chapitre, pas de contexte inventé.
        m_desk->setQuery("Jean 3:1");
        QVERIFY(m_desk->passage().value("before").toList().isEmpty());
        QVERIFY(!m_desk->passage().value("hasPrevious").toBool());              // les chapitres 1 et 2 manquent à cette traduction
        QVERIFY(!m_desk->passage().value("hasPreviousChapter").toBool());
        m_desk->step(-1);                                                       // rien avant : on reste où l'on est
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:1"));
        m_desk->stepChapter(-1);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:1"));
    }

    void whatTheTranslationDoesNotHoldIsSaidPlainly()
    {
        m_desk->setQuery("Jean 99:1");
        QCOMPARE(m_desk->mode(), QString("error"));
        QVERIFY(m_desk->error().contains("ne figure pas"));
        QVERIFY(m_desk->passage().isEmpty());
        QVERIFY(m_desk->previewSlides().isEmpty());
        QVERIFY(!m_desk->addToRundown().value("ok").toBool());

        m_desk->setQuery("Apocalypse");
        QCOMPARE(m_desk->mode(), QString("error"));
        m_desk->setQuery("Jean");
        QCOMPARE(m_desk->mode(), QString("book"));                               // un livre seul s'ouvre pour être parcouru
        QCOMPARE(m_desk->passage().value("chapters").toInt(), 4);
        m_desk->setQuery("");
        QCOMPARE(m_desk->mode(), QString("empty"));
    }

    void browsingGoesFromBookToChapterToVerse()
    {
        const QVariantList books = m_desk->books();
        QCOMPARE(books.size(), 2);
        QCOMPARE(books.at(0).toMap().value("name").toString(), QString("Psaumes"));
        QCOMPARE(books.at(1).toMap().value("testament").toString(), QString("new"));
        QCOMPARE(m_desk->chapterSizes(43), QVariantList({ 0, 0, 20, 6 }));
        const QVariantList chapter = m_desk->chapterVerses(43, 4);
        QCOMPARE(chapter.size(), 6);
        QCOMPARE(chapter.at(2).toMap().value("reference").toString(), QString("Jean 4:3"));
        QCOMPARE(m_desk->referenceOf(43, 4), QString("Jean 4"));
        QCOMPARE(m_desk->referenceOf(43, 4, 2, 5), QString("Jean 4:2-5"));
        QCOMPARE(m_desk->referenceOf(43, 4, 2), QString("Jean 4:2"));
        QCOMPARE(m_desk->translationInfo().value("rightsLabel").toString(), rightsStatusLabel("owned"));
        QCOMPARE(m_desk->translationInfo().value("verseCount").toInt(), 30);
    }

    void previousAndNextFollowTheReadingAcrossChapters()
    {
        m_desk->setQuery("Jean 3:17-18");
        m_desk->step(1);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:19-20"));
        m_desk->step(1);                                                         // fin du chapitre : le suivant commence
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 4:1-2"));
        m_desk->step(-1);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:19-20"));
        m_desk->extend(-1);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:19"));
        m_desk->extend(5);                                                       // jamais au-delà de la fin du chapitre
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:19-20"));
        m_desk->stepChapter(1);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 4"));
        m_desk->stepChapter(1);                                                  // dernier chapitre : on y reste
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 4"));
        m_desk->setQuery("Jean 4:6");
        m_desk->step(1);                                                         // fin du livre : on y reste
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 4:6"));
    }

    void wordsAreSearchedWithoutEverBlockingAndShowWhereTheyWereFound()
    {
        QSignalSpy changed(m_desk.get(), &BibleDesk::searchChanged);
        m_desk->setQuery("veilleur");
        QCOMPARE(m_desk->mode(), QString("search"));
        QVERIFY(m_desk->isSearching());                                          // la réponse viendra : rien n'a attendu
        QVERIFY(m_desk->results().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!m_desk->isSearching(), 5000);
        QCOMPARE(m_desk->resultTotal(), 1);
        const QVariantMap hit = m_desk->results().at(0).toMap();
        QCOMPARE(hit.value("reference").toString(), QString("Jean 3:17"));
        QVERIFY(hit.value("rich").toString().contains("<b>veilleur</b>"));
        QCOMPARE(hit.value("abbreviation").toString(), QString("ESF"));

        // Dans toutes les traductions installées, si on le demande.
        m_desk->setQuery("watchman");
        QTRY_VERIFY_WITH_TIMEOUT(!m_desk->isSearching(), 5000);
        QCOMPARE(m_desk->resultTotal(), 0);
        m_desk->setSearchEverywhere(true);
        QTRY_VERIFY_WITH_TIMEOUT(!m_desk->isSearching() && m_desk->resultTotal() == 1, 5000);
        QCOMPARE(m_desk->results().at(0).toMap().value("abbreviation").toString(), QString("ENT"));

        // Un résultat s'ouvre comme une référence ; la recherche s'efface.
        m_desk->open(m_desk->results().at(0).toMap().value("reference").toString());
        QCOMPARE(m_desk->mode(), QString("passage"));
        QVERIFY(m_desk->results().isEmpty());
        // Frappe rapide : seule la dernière demande rend un résultat.
        for (const char *text : { "b", "be", "ber", "berger" })
            m_desk->setQuery(text);
        QTRY_VERIFY_WITH_TIMEOUT(!m_desk->isSearching(), 5000);
        QCOMPARE(m_desk->resultTotal(), 4);
    }

    void installedTranslationsAreComparedSideBySide()
    {
        m_desk->setQuery("Jean 3:16-17");
        QVERIFY(m_desk->comparison().isEmpty());
        m_desk->toggleCompare(m_english);
        QCOMPARE(m_desk->comparison().size(), 1);
        const QVariantMap other = m_desk->comparison().at(0).toMap();
        QCOMPARE(other.value("abbreviation").toString(), QString("ENT"));
        QCOMPARE(other.value("verses").toList().size(), 2);
        QVERIFY(other.value("verses").toList().at(0).toMap().value("text").toString().startsWith("The morning light"));
        QCOMPARE(other.value("verses").toList().at(0).toMap().value("reference").toString(), QString("John 3:16"));
        QVERIFY(!other.value("missing").toBool());
        // La traduction choisie ne se compare pas à elle-même ; une inconnue est ignorée.
        m_desk->setCompareIds({ m_french, m_english, "inconnue" });
        QCOMPARE(m_desk->compareIds(), QStringList({ m_english }));
        m_desk->toggleCompare(m_english);
        QVERIFY(m_desk->comparison().isEmpty());
    }

    void thePreviewShowsTheSlidesAsTheyWillBe()
    {
        m_desk->setQuery("Jean 3:16-18");
        QCOMPARE(m_desk->previewSlides().size(), 2);
        QCOMPARE(m_desk->previewSlides().at(0).toMap().value("label").toString(), QString("Jean 3:16-17"));
        QVERIFY(!m_desk->previewSlides().at(0).toMap().value("slide").toMap().value("objects").toList().isEmpty());
        QSignalSpy changed(m_desk.get(), &BibleDesk::resultChanged);
        m_desk->setOption("versesPerSlide", 1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_desk->previewSlides().size(), 3);
        m_desk->setOption("versesPerSlide", 500);                                // borné
        QCOMPARE(m_desk->options().value("versesPerSlide").toInt(), 6);
        m_desk->setOption("réglage inconnu", true);                              // ignoré
        QVERIFY(!m_desk->options().contains("réglage inconnu"));
    }

    void aPassageGoesToTheRundownOrStraightOnAirInOneGesture()
    {
        m_desk->setQuery("Jean 3:16-17");
        // Sans service ouvert, rien n'est ajouté, et c'est dit.
        QVERIFY(!m_desk->addToRundown().value("ok").toBool());
        QVERIFY(m_desk->history().isEmpty());

        QVERIFY(m_studio->newService("Culte d'essai"));
        QCOMPARE(m_studio->addSection("Louange"), 0);
        QCOMPARE(m_studio->addAnnouncement("Accueil", "Bienvenue"), 1);
        QCOMPARE(m_studio->addAnnouncement("Offrande", "Merci"), 2);
        m_live->selectItem(1);
        const QVariantMap added = m_desk->addToRundown();
        QVERIFY(added.value("ok").toBool());
        QCOMPARE(added.value("index").toInt(), 2);                               // après l'élément sélectionné
        QCOMPARE(m_document->service().items.at(2).kind, QString("bible"));
        QCOMPARE(m_document->service().items.at(2).title, QString("Jean 3:16-17"));
        QCOMPARE(m_document->service().items.at(2).payload.value("reference").toString(), QString("Jean 3:16-17"));
        QVERIFY(!m_live->isOnAir());                                             // ajouter n'envoie rien

        // À l'antenne en un geste : juste après ce qui s'y trouve, quel que soit l'élément sélectionné.
        QVERIFY(m_live->goToItem(1));
        m_live->selectItem(3);
        m_desk->setQuery("ps 23 1-2");
        const QVariantMap sent = m_desk->sendLive();
        QVERIFY2(sent.value("ok").toBool(), qPrintable(sent.value("message").toString()));
        QCOMPARE(sent.value("index").toInt(), 2);
        QCOMPARE(m_live->liveItem(), 2);
        QCOMPARE(m_document->service().items.at(2).title, QString("Psaumes 23:1-2"));
        QCOMPARE(m_document->service().items.size(), 5);

        // L'historique : le plus récent en tête, sans doublon.
        m_desk->setQuery("Jean 3:16-17");
        QVERIFY(m_desk->addToRundown().value("ok").toBool());
        QCOMPARE(m_desk->history().size(), 2);
        QCOMPARE(m_desk->history().at(0).toMap().value("reference").toString(), QString("Jean 3:16-17"));
        QCOMPARE(m_desk->history().at(1).toMap().value("reference").toString(), QString("Psaumes 23:1-2"));
    }

    // En bandeau : le verset passe par-dessus ce qui est à l'antenne, qui reste ; le choix est gardé.
    void aVerseCanGoOnAirAsABandOverTheBase()
    {
        QVERIFY(m_studio->newService("Culte d'essai"));
        QCOMPARE(m_studio->addAnnouncement("Accueil", "Bienvenue"), 0);
        QVERIFY(m_live->goToItem(0));
        m_desk->setOption("versesPerSlide", 1);
        m_desk->setQuery("Jean 3");
        QSignalSpy target(m_desk.get(), &BibleDesk::liveTargetChanged);
        m_desk->setLiveTarget("band");
        m_desk->setLiveTarget("ailleurs");                                         // inconnu : plein écran
        QCOMPARE(m_desk->liveTarget(), QString("full"));
        m_desk->setLiveTarget("band");
        QCOMPARE(target.count(), 3);
        const QVariantMap first = m_desk->sendVerseLive(3, 16);
        QVERIFY2(first.value("ok").toBool(), qPrintable(first.value("message").toString()));
        QVERIFY(first.value("message").toString().contains("bandeau"));
        QCOMPARE(m_live->liveItem(), 0);                                           // la base reste
        QCOMPARE(m_live->bandItem(), 1);
        QVERIFY(m_live->bandLabel().contains("3:16"));
        QCOMPARE(m_desk->liveVerses().value("verse").toInt(), 16);
        QVERIFY(m_desk->sendVerseLive(3, 17).value("ok").toBool());
        QCOMPARE(m_document->service().items.size(), 2);                          // même élément, rien d'ajouté
        QVERIFY(m_live->bandLabel().contains("3:17"));
        QCOMPARE(m_live->liveItem(), 0);
        // Le choix est gardé d'une séance à l'autre.
        BibleDesk again(m_library.get(), m_studio.get(), m_live.get());
        QCOMPARE(again.liveTarget(), QString("band"));
        m_desk->setLiveTarget("full");
    }

    void aClickOnAVerseSendsItsSlideOnAirWithoutFloodingTheRundown()
    {
        QVERIFY(m_studio->newService("Culte d'essai"));
        QCOMPARE(m_studio->addAnnouncement("Accueil", "Bienvenue"), 0);
        QVERIFY(m_live->goToItem(0));
        m_desk->setOption("versesPerSlide", 1);
        m_desk->setQuery("Jean 3");
        QVERIFY(m_desk->liveVerses().isEmpty());                                   // rien de ce chapitre à l'antenne

        // Premier clic : le chapitre va au déroulé, juste après ce qui est à l'antenne, et le verset passe à l'antenne.
        const QVariantMap first = m_desk->sendVerseLive(3, 16);
        QVERIFY2(first.value("ok").toBool(), qPrintable(first.value("message").toString()));
        QCOMPARE(first.value("index").toInt(), 1);
        QCOMPARE(m_document->service().items.size(), 2);
        QCOMPARE(m_live->liveItem(), 1);
        QVERIFY(m_live->liveSlideLabel().contains("3:16"));
        QCOMPARE(m_desk->liveVerses().value("verse").toInt(), 16);

        // Clics suivants : on se déplace dans le même élément, sans en ajouter, en avant comme en arrière.
        QVERIFY(m_desk->sendVerseLive(3, 18).value("ok").toBool());
        QCOMPARE(m_document->service().items.size(), 2);
        QCOMPARE(m_live->liveItem(), 1);
        QVERIFY(m_live->liveSlideLabel().contains("3:18"));
        QVERIFY(m_desk->sendVerseLive(3, 17).value("ok").toBool());
        QVERIFY(m_live->liveSlideLabel().contains("3:17"));
        QCOMPARE(m_desk->liveVerses().value("verse").toInt(), 17);
        QCOMPARE(m_document->service().items.size(), 2);

        // Avec plusieurs versets par diapositive, c'est la diapositive qui porte le verset qui part.
        m_desk->setOption("versesPerSlide", 3);
        QVERIFY(m_desk->sendVerseLive(3, 17).value("ok").toBool());
        QCOMPARE(m_document->service().items.size(), 3);                          // autre mise en page : autre élément
        const QVariantMap range = m_desk->liveVerses();
        QVERIFY(range.value("verse").toInt() <= 17 && range.value("toVerse").toInt() >= 17);

        // Un verset inconnu ne casse rien et le dit.
        QVERIFY(!m_desk->sendVerseLive(3, 999).value("ok").toBool());
    }

    void aPassageKeepsItsTranslationReferenceAndLayoutAndCanBeTakenUpAgain()
    {
        QVERIFY(m_studio->newService("Culte d'essai"));
        m_desk->setOption("verseNumbers", false);
        m_desk->setOption("themeId", themes::kLight);
        m_desk->setQuery("Jean 3:16-17");
        QVERIFY(m_desk->addToRundown().value("ok").toBool());
        const ServiceItem added = m_document->service().items.at(0);
        QCOMPARE(added.themeId, themes::kLight);                                 // le thème choisi pour ce passage
        QCOMPARE(added.payload.value("translationId").toString(), m_french);
        QCOMPARE(added.payload.value("layout").toObject().value("verseNumbers").toBool(), false);
        QCOMPARE(added.payload.value("layout").toObject().value("themeId").toString(), themes::kLight);
        QVariantMap info = m_studio->itemInfo(0);
        QCOMPARE(info.value("reference").toString(), QString("Jean 3:16-17"));
        QCOMPARE(info.value("abbreviation").toString(), QString("ESF"));
        QCOMPARE(info.value("translationName").toString(), QString("Essai français"));
        QCOMPARE(info.value("source").toString(), QString("Texte inventé pour les essais"));
        QCOMPARE(info.value("rightsLabel").toString(), rightsStatusLabel("owned"));
        QVERIFY(info.value("intact").toBool());
        QCOMPARE(info.value("overflowing").toInt(), 0);

        // Les réglages du poste changent ensuite : le passage du déroulé garde les siens.
        m_desk->setOption("verseNumbers", true);
        m_desk->setOption("themeId", QString());
        QCOMPARE(m_document->service().items.at(0).payload.value("layout").toObject().value("verseNumbers").toBool(), false);

        // Reprise : traduction, référence et options du passage reviennent dans l'espace Bible.
        m_desk->setTranslationId(m_english);
        m_desk->setQuery("ps 23");
        const QVariantMap taken = m_desk->editItem(0);
        QVERIFY2(taken.value("ok").toBool(), qPrintable(taken.value("message").toString()));
        QCOMPARE(m_desk->translationId(), m_french);
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("Jean 3:16-17"));
        QCOMPARE(m_desk->options().value("verseNumbers").toBool(), false);
        QCOMPARE(m_desk->options().value("themeId").toString(), themes::kLight);
        QCOMPARE(m_desk->editing().value("itemId").toString(), added.id);

        // On allonge le passage et on change son thème, pour lui seul, puis on met à jour : une étape à annuler.
        m_desk->extend(1);
        m_desk->setOption("themeId", themes::kNight);
        const QVariantMap applied = m_desk->applyEdit();
        QVERIFY2(applied.value("ok").toBool(), qPrintable(applied.value("message").toString()));
        QCOMPARE(applied.value("index").toInt(), 0);
        QCOMPARE(m_document->service().items.size(), 1);
        const ServiceItem updated = m_document->service().items.at(0);
        QCOMPARE(updated.id, added.id);                                          // même élément, même place
        QCOMPARE(updated.title, QString("Jean 3:16-18"));
        QCOMPARE(updated.themeId, themes::kNight);
        QVERIFY(m_desk->editing().isEmpty());
        // Les réglages du poste reviennent : la reprise ne les a pas changés.
        QCOMPARE(m_desk->options().value("verseNumbers").toBool(), true);
        QCOMPARE(SlideBuilder::Options::fromJson(m_library->settingObject("bible.layout")).verseNumbers, true);
        QVERIFY(m_studio->undo());
        QCOMPARE(m_document->service().items.at(0).title, QString("Jean 3:16-17"));
        QCOMPARE(m_document->service().items.at(0).themeId, themes::kLight);

        // Un titre retouché à la main est gardé par la mise à jour.
        QVERIFY(m_studio->setItemField(0, "title", "Lecture du jour"));
        QVERIFY(m_desk->editItem(0).value("ok").toBool());
        m_desk->extend(1);
        QVERIFY(m_desk->applyEdit().value("ok").toBool());
        QCOMPARE(m_document->service().items.at(0).title, QString("Lecture du jour"));
        QCOMPARE(m_document->service().items.at(0).payload.value("reference").toString(), QString("Jean 3:16-18"));

        // Un passage retiré du déroulé pendant sa reprise : c'est dit, et rien n'est ajouté en douce.
        QVERIFY(m_desk->editItem(0).value("ok").toBool());
        QVERIFY(m_studio->removeItem(0));
        QVERIFY(!m_desk->applyEdit().value("ok").toBool());
        QVERIFY(m_document->service().items.isEmpty());
        QVERIFY(m_desk->editing().isEmpty());

        // Seul un passage biblique se reprend.
        QCOMPARE(m_studio->addAnnouncement("Accueil", "Bienvenue"), 0);
        QVERIFY(!m_desk->editItem(0).value("ok").toBool());
    }

    void aNewThemeRelaysThePassageUnlessItWasRetouchedByHand()
    {
        QVERIFY(m_studio->newService("Culte d'essai"));
        m_desk->setQuery("Jean 3:1-20");
        QVERIFY(m_desk->addToRundown().value("ok").toBool());
        const qsizetype before = m_document->service().items.at(0).slides.size();
        const QString big = m_studio->duplicateTheme(themes::kNight, "Très gros");
        QVERIFY(!big.isEmpty());
        QVERIFY(m_studio->setThemeValue(big, "text.body.size", 150));

        // Changer le thème d'un passage le redécoupe pour sa taille de texte, dans la même étape.
        QVERIFY(m_studio->setItemField(0, "themeId", big));
        QVERIFY(m_document->service().items.at(0).slides.size() > before);
        QCOMPARE(m_studio->itemInfo(0).value("overflowing").toInt(), 0);
        QVERIFY(m_studio->itemInfo(0).value("intact").toBool());
        QVERIFY(m_studio->undo());
        QCOMPARE(m_document->service().items.at(0).slides.size(), before);
        QVERIFY(m_document->service().items.at(0).themeId.isEmpty());

        // Retouché à la main : gardé tel quel ; l'inspecteur dit qu'il déborde, la remise en page est refusée.
        Slide slide = m_document->service().items.at(0).slides.at(0);
        QJsonArray objects = slide.content.value("objects").toArray();
        QJsonObject body = objects.at(0).toObject();
        body.insert("text", body.value("text").toString() + " (retouché)");
        objects.replace(0, body);
        slide.content.insert("objects", objects);
        QVERIFY(m_document->updateSlide(0, 0, slide));
        QVERIFY(!m_studio->itemInfo(0).value("intact").toBool());
        QVERIFY(m_studio->setItemField(0, "themeId", big));
        QCOMPARE(m_document->service().items.at(0).slides.size(), before);
        QCOMPARE(m_document->service().items.at(0).themeId, big);
        QVERIFY(m_studio->itemInfo(0).value("overflowing").toInt() > 0);
        QVERIFY(!m_studio->reflowItem(0));
    }

    void theDeskSaysHowBigTheTextWillBeOnTheAudienceScreen()
    {
        m_desk->setQuery("Jean 3:16-18");
        QVariantMap seen = m_desk->readability();
        QCOMPARE(seen.value("size").toInt(), 78);
        QVERIFY(seen.value("text").toString().contains("aucun écran"));
        QCOMPARE(seen.value("overflowing").toInt(), 0);
        m_desk->setOutputProbe([] { return BibleDesk::OutputScreen { "Projecteur d'essai", QSize(1280, 720) }; });
        seen = m_desk->readability();
        QCOMPARE(seen.value("sizeOnScreen").toInt(), 52);                       // 78 × 720 / 1080
        QVERIFY(seen.value("text").toString().contains("Projecteur d'essai"));
        m_desk->setQuery("");
        QVERIFY(m_desk->readability().isEmpty());
    }

    void favoritesHistoryAndSettingsSurviveARestart()
    {
        m_desk->setQuery("Jean 3:16");
        QVERIFY(!m_desk->isFavorite());
        m_desk->toggleFavorite();
        QVERIFY(m_desk->isFavorite());
        m_desk->setQuery("Psaumes 23");
        m_desk->toggleFavorite();
        QCOMPARE(m_desk->favorites().size(), 2);
        QVERIFY(m_studio->newService("Culte"));
        QVERIFY(m_desk->addToRundown().value("ok").toBool());
        m_desk->setOption("verseNumbers", false);
        m_desk->setTranslationId(m_english);
        m_desk->toggleCompare(m_french);

        openDesk();   // comme au redémarrage du poste
        QCOMPARE(m_desk->translationId(), m_english);
        QCOMPARE(m_desk->compareIds(), QStringList({ m_french }));
        QCOMPARE(m_desk->favorites().size(), 2);
        QCOMPARE(m_desk->history().size(), 1);
        QCOMPARE(m_desk->options().value("verseNumbers").toBool(), false);
        m_desk->setQuery("John 3:16");
        QCOMPARE(m_desk->passage().value("reference").toString(), QString("John 3:16"));   // nom du livre de la traduction
        QVERIFY(!m_desk->isFavorite());                                          // un favori est une référence écrite
        m_desk->removeFavorite("Jean 3:16");
        QCOMPARE(m_desk->favorites().size(), 1);
        m_desk->clearHistory();
        QVERIFY(m_desk->history().isEmpty());

        // Une traduction retirée ne reste ni choisie ni comparée.
        QVERIFY(m_library->deleteTranslation(m_english));
        QCOMPARE(m_desk->translationId(), m_french);
        QVERIFY(m_desk->compareIds().isEmpty());
    }

    void theRundownAcceptsExtendedReferencesToo()
    {
        QVERIFY(m_studio->newService("Culte"));
        QCOMPARE(m_studio->addScripture(m_french, "John 3:19-4:2"), 0);
        QCOMPARE(m_document->service().items.at(0).title, QString("Jean 3:19-4:2"));
        QCOMPARE(m_document->service().items.at(0).slides.size(), 2);
        QCOMPARE(m_studio->addScripture(m_french, "jn 3 16"), 1);
        QCOMPARE(m_studio->addScripture(m_french, "Jean"), -1);                  // un livre seul ne s'ajoute pas
        QCOMPARE(m_studio->addScripture(m_french, "Apocalypse 1:1"), -1);
        QCOMPARE(m_studio->addScripture(m_french, "Livre inventé 3:1"), -1);
        QCOMPARE(m_document->service().items.size(), 2);
    }
};

QTEST_MAIN(BibleTest)
#include "tst_bible.moc"
