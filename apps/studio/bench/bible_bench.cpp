// Mesure de la recherche biblique de Lyne Studio sur le corpus de référence publié
// (tools/make-bible-corpus.py) : import, chargement de l'index, recherche par mots dans une et trois
// traductions, frappe au clavier hors du fil de l'interface, lecture de références, mise en page d'une
// longue plage. Écrit un rapport Markdown et JSON (docs/performance/bible-recherche.md).
//
// Usage : lyne-bible-bench --corpus <dossier des corpus-*.lyne-bible.json> --report <chemin sans extension>
// Rien ne sort du poste ; la bibliothèque de mesure est un dossier temporaire, effacé à la fin.

#include "app/BibleDesk.h"
#include "app/StudioController.h"
#include "content/Bible.h"
#include "content/BibleSearch.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "presentation/TextFit.h"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cstdio>

using namespace lyne;

namespace {

constexpr int kRuns = 30;          // mesures par demande, après deux tours de chauffe
constexpr int kKeystrokeMs = 80;   // une frappe toutes les 80 ms : un opérateur rapide
// Objectifs de Lyne pour une recherche « fluide » pendant un direct.
constexpr double kSearchGoalMs = 100;      // une recherche, 95 % des cas
constexpr double kTypingGoalMs = 150;      // le résultat après la dernière frappe, 95 % des cas
constexpr double kStallGoalMs = 50;        // le fil de l'interface n'est jamais bloqué plus longtemps (3 images)
constexpr double kReferenceGoalMs = 20;    // une référence lue et ses versets trouvés, 95 % des cas

struct Stats {
    double median = 0;
    double p95 = 0;
    double max = 0;
    int runs = 0;
    QJsonObject json() const
    {
        return { { "medianMs", median }, { "p95Ms", p95 }, { "maxMs", max }, { "runs", runs } };
    }
};

Stats statsOf(QList<double> values)
{
    Stats stats;
    if (values.isEmpty())
        return stats;
    std::sort(values.begin(), values.end());
    const auto at = [&](double q) { return values.at(qMin(values.size() - 1, qsizetype(q * (values.size() - 1) + 0.5))); };
    stats.median = at(0.5);
    stats.p95 = at(0.95);
    stats.max = values.constLast();
    stats.runs = int(values.size());
    return stats;
}

QString ms(double value)
{
    return value < 10 ? QString::number(value, 'f', 2) : QString::number(value, 'f', 1);
}

double elapsedMs(const QElapsedTimer &clock)
{
    return clock.nsecsElapsed() / 1e6;
}

QString sysctl(const char *key)
{
    QProcess process;
    process.start(QStringLiteral("/usr/sbin/sysctl"), { QStringLiteral("-n"), QString::fromLatin1(key) });
    process.waitForFinished(3000);
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

QString machine()
{
#ifdef Q_OS_MACOS
    const QString model = sysctl("hw.model");
    const QString cpu = sysctl("machdep.cpu.brand_string");
    const double memory = sysctl("hw.memsize").toDouble() / (1024.0 * 1024.0 * 1024.0);
    return QStringLiteral("%1, %2, %3 Go de mémoire").arg(model, cpu).arg(qRound(memory));
#else
    return QSysInfo::prettyProductName() + QStringLiteral(", ") + QSysInfo::currentCpuArchitecture();
#endif
}

struct Query {
    QString label;
    QString text;
};

}  // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);   // les polices servent à la mise en page mesurée
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({ QStringLiteral("corpus"), QStringLiteral("Dossier des fichiers corpus-*.lyne-bible.json"), QStringLiteral("dossier") });
    parser.addOption({ QStringLiteral("report"), QStringLiteral("Rapport à écrire, sans extension (.md et .json)"), QStringLiteral("chemin") });
    parser.process(app);
    const QDir corpusDir(parser.value(QStringLiteral("corpus")));
    const QStringList files = corpusDir.entryList({ QStringLiteral("corpus-*.lyne-bible.json") }, QDir::Files, QDir::Name);
    if (files.isEmpty() || !parser.isSet(QStringLiteral("report"))) {
        std::fprintf(stderr, "Corpus introuvable ou rapport non précisé. Voir tools/bible-bench.sh.\n");
        return 2;
    }

    QTemporaryDir scratch;
    Library library;
    if (!library.open(scratch.filePath(QStringLiteral("bibliotheque")))) {
        std::fprintf(stderr, "Bibliothèque de mesure : %s\n", qPrintable(library.lastError()));
        return 1;
    }

    // --- 1. Import ---------------------------------------------------------------------------------------
    QJsonArray corpus;
    QStringList ids;
    QHash<QString, QList<BibleVerse>> versesById;
    QString markdownCorpus;
    for (const QString &name : files) {
        QFile file(corpusDir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            std::fprintf(stderr, "Lecture impossible : %s\n", qPrintable(file.fileName()));
            return 1;
        }
        const QByteArray bytes = file.readAll();
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        QElapsedTimer clock;
        clock.start();
        BibleImportResult parsed = loadBibleFile(file.fileName());
        if (!parsed.ok || !library.importTranslation(parsed.translation, parsed.verses)) {
            std::fprintf(stderr, "Import refusé : %s %s\n", qPrintable(name), qPrintable(parsed.error + library.lastError()));
            return 1;
        }
        const double importMs = elapsedMs(clock);
        qsizetype words = 0;
        for (const BibleVerse &verse : std::as_const(parsed.verses))
            words += verse.text.split(QLatin1Char(' '), Qt::SkipEmptyParts).size();
        ids << parsed.translation.id;
        versesById.insert(parsed.translation.id, parsed.verses);
        corpus.append(QJsonObject { { "file", name }, { "sha256", sha }, { "bytes", bytes.size() },
                                    { "translationId", parsed.translation.id }, { "language", parsed.translation.language },
                                    { "verses", int(parsed.verses.size()) }, { "words", int(words) }, { "importMs", importMs } });
        markdownCorpus += QStringLiteral("| `%1` | %2 | %3 | %4 Mo | %5 | %6 | `%7` |\n")
                              .arg(name, parsed.translation.language).arg(parsed.verses.size()).arg(bytes.size() / 1e6, 0, 'f', 1)
                              .arg(words).arg(ms(importMs) + QStringLiteral(" ms")).arg(sha);
        std::printf("importé %s en %.0f ms\n", qPrintable(name), importMs);
    }
    const QString first = ids.constFirst();
    const QString dbPath = library.database().filePath();

    // --- 2. Chargement de l'index depuis la base ----------------------------------------------------------
    BibleIndex index;
    QJsonObject loads;
    double loadTotal = 0;
    for (const QString &id : std::as_const(ids)) {
        QElapsedTimer clock;
        clock.start();
        QString error;
        if (!index.load(dbPath, id, &error)) {
            std::fprintf(stderr, "Index : %s\n", qPrintable(error));
            return 1;
        }
        loads.insert(id, elapsedMs(clock));
        loadTotal += elapsedMs(clock);
    }

    // --- 3. Demandes : choisies par fréquence dans le corpus, donc identiques d'une mesure à l'autre ---------
    QHash<QString, int> frequency;
    for (const BibleVerse &verse : versesById.value(first)) {
        QStringList seen;
        for (const QString &term : BibleIndex::terms(verse.text)) {
            if (!seen.contains(term)) {
                seen << term;
                ++frequency[term];
            }
        }
    }
    QList<QPair<int, QString>> ranked;
    for (auto it = frequency.constBegin(); it != frequency.constEnd(); ++it) {
        if (it.key().size() >= 4)   // des mots qu'on chercherait vraiment, pas « et » ou « le »
            ranked.append({ -it.value(), it.key() });
    }
    std::sort(ranked.begin(), ranked.end());
    const auto word = [&](int rank) { return ranked.at(qMin(rank, int(ranked.size()) - 1)).second; };
    const QStringList phraseWords = versesById.value(first).at(5000).text.split(QLatin1Char(' ')).mid(1, 3);
    QString phrase = phraseWords.join(QLatin1Char(' '));
    phrase.remove(QLatin1Char(',')).remove(QLatin1Char('.')).remove(QLatin1Char(';')).remove(QLatin1Char(':'));
    const QList<Query> queries {
        { QStringLiteral("mot très fréquent (rang 1)"), word(0) },
        { QStringLiteral("mot fréquent (rang 30)"), word(30) },
        { QStringLiteral("mot moyen (rang 300)"), word(300) },
        { QStringLiteral("mot rare (rang 3 000)"), word(3000) },
        { QStringLiteral("deux mots"), word(30) + QLatin1Char(' ') + word(300) },
        { QStringLiteral("trois mots"), word(10) + QLatin1Char(' ') + word(100) + QLatin1Char(' ') + word(1000) },
        { QStringLiteral("accents et capitales indifférents"), QStringLiteral("LUMIERE") },
        { QStringLiteral("expression entre guillemets"), QLatin1Char('"') + phrase + QLatin1Char('"') },
        { QStringLiteral("deux lettres (début de frappe)"), word(30).left(2) },
        { QStringLiteral("absent du corpus"), QStringLiteral("zzqxw") },
    };

    QJsonArray searchResults;
    QString markdownSearch;
    QList<double> allOne, allThree;
    for (const Query &query : queries) {
        QJsonObject row { { "label", query.label }, { "query", query.text } };
        QString cells;
        for (const bool everywhere : { false, true }) {
            const QStringList scope = everywhere ? ids : QStringList { first };
            for (int warm = 0; warm < 2; ++warm)
                index.search(query.text, scope, BibleDesk::kResultLimit);
            QList<double> times;
            int total = 0;
            for (int run = 0; run < kRuns; ++run) {
                QElapsedTimer clock;
                clock.start();
                total = index.search(query.text, scope, BibleDesk::kResultLimit).total;
                times << elapsedMs(clock);
            }
            const Stats stats = statsOf(times);
            (everywhere ? allThree : allOne) << stats.p95;
            row.insert(everywhere ? "three" : "one", QJsonObject { { "verses", total }, { "stats", stats.json() } });
            cells += QStringLiteral(" %1 | %2 | %3 |").arg(total).arg(ms(stats.median)).arg(ms(stats.p95));
        }
        searchResults.append(row);
        markdownSearch += QStringLiteral("| %1 | `%2` |%3\n").arg(query.label, query.text, cells);
    }
    const double worstOne = *std::max_element(allOne.begin(), allOne.end());
    const double worstThree = *std::max_element(allThree.begin(), allThree.end());
    // Les accents et la casse ne changent rien : « LUMIERE » et « lumière » trouvent les mêmes versets.
    const bool foldingHolds = index.search(QStringLiteral("LUMIERE"), { first }, 10).total
                              == index.search(QStringLiteral("lumière"), { first }, 10).total;

    // --- 4. Frappe au clavier, hors du fil de l'interface ------------------------------------------------
    BibleSearch search(dbPath);
    int lastRequest = 0;
    int answered = -1;
    QElapsedTimer sinceLastKey;
    double latency = 0;
    QEventLoop loop;
    QTimer guard;   // garde-fou : on n'attend jamais indéfiniment une réponse
    guard.setSingleShot(true);
    QObject::connect(&guard, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&search, &BibleSearch::finished, &app, [&](int request, const QList<BibleHit> &, int, int) {
        if (request == lastRequest) {
            answered = request;
            latency = elapsedMs(sinceLastKey);
            loop.quit();
        }
    });
    const auto waitForLast = [&](int timeoutMs) {
        if (answered == lastRequest)
            return;
        guard.start(timeoutMs);
        loop.exec();
        guard.stop();
    };
    // Première demande : l'index des trois traductions se charge dans le fil de recherche.
    QElapsedTimer coldClock;
    coldClock.start();
    lastRequest = search.search(word(30), ids, BibleDesk::kResultLimit);
    sinceLastKey.start();
    waitForLast(60000);
    const double coldMs = elapsedMs(coldClock);
    int unanswered = answered == lastRequest ? 0 : 1;

    // Pendant la frappe, une horloge de 2 ms relève le plus long blocage du fil de l'interface.
    double worstStall = 0;
    QElapsedTimer tick;
    QTimer stallProbe;
    stallProbe.setTimerType(Qt::PreciseTimer);
    stallProbe.setInterval(2);
    QObject::connect(&stallProbe, &QTimer::timeout, &app, [&] {
        worstStall = qMax(worstStall, elapsedMs(tick));
        tick.restart();
    });
    QList<double> typing;
    const QStringList typed { word(5), word(30), word(80), word(150), word(300), word(600), word(1200), word(2500),
                              word(30) + QLatin1Char(' ') + word(300), word(10) + QLatin1Char(' ') + word(100) };
    tick.start();
    stallProbe.start();
    for (int session = 0; session < 3; ++session) {
        for (const QString &text : typed) {
            for (int length = 1; length <= text.size(); ++length) {
                lastRequest = search.search(text.left(length), ids, BibleDesk::kResultLimit);
                sinceLastKey.restart();
                if (length < text.size()) {
                    QEventLoop pause;
                    QTimer::singleShot(kKeystrokeMs, &pause, &QEventLoop::quit);
                    pause.exec();
                }
            }
            waitForLast(10000);
            if (answered == lastRequest)
                typing << latency;
            else
                ++unanswered;
        }
    }
    stallProbe.stop();
    const Stats typingStats = statsOf(typing);

    // --- 5. Références : lues et leurs versets trouvés dans la base ----------------------------------------
    QList<QPair<int, int>> chapters;   // (livre, chapitre) présents, avec leur nombre de versets
    QHash<QPair<int, int>, int> sizes;
    for (const BibleVerse &verse : versesById.value(first)) {
        const QPair<int, int> key { verse.book, verse.chapter };
        if (!sizes.contains(key))
            chapters << key;
        sizes[key] = qMax(sizes.value(key), verse.verse);
    }
    QList<double> lookups;
    int found = 0;
    for (int i = 0; i < 2000; ++i) {
        const QPair<int, int> chapter = chapters.at((i * 7919) % chapters.size());
        const int size = sizes.value(chapter);
        const int from = 1 + (i * 31) % size;
        const int to = qMin(size, from + (i % 6));
        const QString text = QStringLiteral("%1 %2:%3-%4").arg(bibleBookName(chapter.first)).arg(chapter.second).arg(from).arg(to);
        QElapsedTimer clock;
        clock.start();
        const BiblePassageParse parsed = parseBiblePassage(text);
        const QList<BibleVerse> verses = BibleDesk::versesOf(&library, first, parsed.passage);
        lookups << elapsedMs(clock);
        if (verses.size() == to - from + 1)
            ++found;
    }
    const Stats lookupStats = statsOf(lookups);

    // --- 6. Une longue plage mise en page à la taille du thème ----------------------------------------------
    ServiceDocument document(&library);
    LiveSession live(&document, &library);
    StudioController studio(&library, &document, &live);
    const BiblePassageParse longest = parseBiblePassage(QStringLiteral("Psaumes 119"));
    const QList<BibleVerse> longVerses = BibleDesk::versesOf(&library, first, longest.passage);
    QElapsedTimer layoutClock;
    layoutClock.start();
    const ServiceItem longItem = studio.buildScripture(library.translation(first), longest.passage, longVerses, SlideBuilder::Options());
    const double layoutMs = elapsedMs(layoutClock);
    ServiceItem probe;
    probe.kind = QStringLiteral("bible");
    const int overflowing = TextFit::overflowingSlides(longItem.slides, live.themeStyleFor(probe));

    // --- 7. Rapport ---------------------------------------------------------------------------------------------
#ifdef NDEBUG
    const QString build = QStringLiteral("publication (optimisée)");
#else
    const QString build = QStringLiteral("débogage (non optimisée)");
#endif
    const QString when = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    const auto verdict = [](bool ok) { return ok ? QStringLiteral("**atteint**") : QStringLiteral("**non atteint**"); };
    const bool searchOk = worstOne <= kSearchGoalMs && worstThree <= kSearchGoalMs;
    const bool typingOk = typingStats.p95 <= kTypingGoalMs && unanswered == 0;
    const bool stallOk = worstStall <= kStallGoalMs;
    const bool lookupOk = lookupStats.p95 <= kReferenceGoalMs && found == lookups.size();

    QJsonObject report {
        { "generatedAt", when }, { "machine", machine() }, { "system", QSysInfo::prettyProductName() },
        { "qt", QString::fromLatin1(qVersion()) }, { "build", build }, { "corpus", corpus },
        { "indexLoadMs", loads }, { "indexLoadTotalMs", loadTotal },
        { "search", searchResults }, { "searchWorstP95Ms", QJsonObject { { "one", worstOne }, { "three", worstThree } } },
        { "accentAndCaseFolding", foldingHolds },
        { "typing", QJsonObject { { "firstRequestWithIndexLoadMs", coldMs }, { "afterLastKeystroke", typingStats.json() },
                                  { "words", typed.size() * 3 }, { "keystrokeIntervalMs", kKeystrokeMs },
                                  { "worstInterfaceStallMs", worstStall }, { "unanswered", unanswered } } },
        { "references", QJsonObject { { "lookups", int(lookups.size()) }, { "complete", found }, { "stats", lookupStats.json() } } },
        { "longPassage", QJsonObject { { "reference", QStringLiteral("Psaumes 119") }, { "verses", int(longVerses.size()) },
                                       { "slides", int(longItem.slides.size()) }, { "overflowing", overflowing }, { "layoutMs", layoutMs } } },
        { "goals", QJsonObject { { "searchP95Ms", kSearchGoalMs }, { "typingP95Ms", kTypingGoalMs }, { "stallMs", kStallGoalMs },
                                 { "referenceP95Ms", kReferenceGoalMs } } },
        { "goalsMet", searchOk && typingOk && stallOk && lookupOk },
    };

    QString md;
    md += QStringLiteral("# Recherche biblique : mesures sur le corpus de référence\n\n");
    md += QStringLiteral("Rapport écrit par `lyne-bible-bench` (`tools/bible-bench.sh`) le %1. Ne pas le modifier à la main : "
                         "relancer la mesure.\n\n").arg(when);
    md += QStringLiteral("- Machine : %1\n- Système : %2\n- Qt %3, compilation %4\n- Hors ligne : la mesure n'ouvre aucune connexion.\n\n")
              .arg(machine(), QSysInfo::prettyProductName(), QString::fromLatin1(qVersion()), build);
    md += QStringLiteral("## Corpus\n\n"
                         "Trois traductions générées par `tools/make-bible-corpus.py` : la forme d'une Bible protestante "
                         "(66 livres, 1 189 chapitres, 31 102 versets, un chapitre de 176 versets) remplie de **phrases "
                         "générées sans aucun sens ni rapport avec un texte biblique** — mots courants et mots inventés tirés "
                         "selon une loi de Zipf. Le générateur est déterministe : relancé, il redonne ces fichiers octet pour "
                         "octet, ce que les empreintes ci-dessous permettent de vérifier.\n\n"
                         "| Fichier | Langue | Versets | Taille | Mots | Import | SHA-256 |\n| --- | --- | --- | --- | --- | --- | --- |\n");
    md += markdownCorpus;
    md += QStringLiteral("\n## Objectifs et résultats\n\n| Objectif | Mesure | Résultat |\n| --- | --- | --- |\n");
    md += QStringLiteral("| Recherche par mots ≤ %1 ms (95 % des cas), une ou trois traductions | pire p95 : %2 ms (une), %3 ms (trois) | %4 |\n")
              .arg(kSearchGoalMs).arg(ms(worstOne), ms(worstThree), verdict(searchOk));
    md += QStringLiteral("| Résultat ≤ %1 ms après la dernière frappe (95 % des cas) | médiane %2 ms, p95 %3 ms, max %4 ms | %5 |\n")
              .arg(kTypingGoalMs).arg(ms(typingStats.median), ms(typingStats.p95), ms(typingStats.max), verdict(typingOk));
    md += QStringLiteral("| Fil de l'interface jamais bloqué plus de %1 ms pendant la frappe | plus long blocage : %2 ms | %3 |\n")
              .arg(kStallGoalMs).arg(ms(worstStall), verdict(stallOk));
    md += QStringLiteral("| Référence lue et versets trouvés ≤ %1 ms (95 % des cas) | médiane %2 ms, p95 %3 ms ; %4/%5 complètes | %6 |\n")
              .arg(kReferenceGoalMs).arg(ms(lookupStats.median), ms(lookupStats.p95)).arg(found).arg(lookups.size()).arg(verdict(lookupOk));
    md += QStringLiteral("\n## Recherche par mots\n\n"
                         "Index en mémoire (`BibleIndex`), %1 mesures par demande après deux tours de chauffe, au plus %2 versets "
                         "rendus. Les demandes sont choisies par leur rang de fréquence dans le corpus A : elles restent les mêmes "
                         "d'une mesure à l'autre. Accents et capitales indifférents : %3. Une seule lettre ne lance pas de "
                         "recherche (il en faut deux).\n\n"
                         "| Demande | Texte | Versets (A) | Médiane (ms) | p95 (ms) | Versets (A+B+C) | Médiane (ms) | p95 (ms) |\n"
                         "| --- | --- | --- | --- | --- | --- | --- | --- |\n")
              .arg(kRuns).arg(BibleDesk::kResultLimit).arg(foldingHolds ? QStringLiteral("vérifié") : QStringLiteral("**non vérifié**"));
    md += markdownSearch;
    md += QStringLiteral("\n## Index, frappe et références\n\n");
    md += QStringLiteral("- Chargement de l'index depuis la base locale (SQLite) : %1 ms pour les trois traductions (une fois, au premier besoin).\n")
              .arg(ms(loadTotal));
    md += QStringLiteral("- Première recherche dans le fil de recherche, chargement de l'index compris : %1 ms.\n").arg(ms(coldMs));
    md += QStringLiteral("- Frappe : %1 mots tapés lettre à lettre, une frappe toutes les %2 ms, dans les trois traductions, par `BibleSearch` "
                         "(fil à part ; seule la dernière demande répond).\n").arg(typed.size() * 3).arg(kKeystrokeMs);
    md += QStringLiteral("- Références : %1 passages de 1 à 6 versets répartis dans tout le corpus, lus (`parseBiblePassage`) puis cherchés "
                         "dans la base.\n").arg(lookups.size());
    md += QStringLiteral("- Longue plage : « Psaumes 119 » (%1 versets) mise en page à la taille du texte du thème par défaut en %2 ms : "
                         "%3 diapositives, %4 réduite(s).\n").arg(longVerses.size()).arg(ms(layoutMs)).arg(longItem.slides.size()).arg(overflowing);
    md += QStringLiteral("\n## Limites\n\n"
                         "- Une seule machine, celle indiquée plus haut ; un poste plus ancien sera plus lent.\n"
                         "- Texte généré : la répartition des mots imite une langue, pas une traduction réelle. Les traductions "
                         "importées par une organisation peuvent donner d'autres chiffres.\n"
                         "- La mémoire occupée par l'index n'est pas mesurée ici.\n");

    const QString base = parser.value(QStringLiteral("report"));
    QDir().mkpath(QFileInfo(base).absolutePath());
    QFile mdFile(base + QStringLiteral(".md"));
    QFile jsonFile(base + QStringLiteral(".json"));
    if (!mdFile.open(QIODevice::WriteOnly | QIODevice::Truncate) || !jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::fprintf(stderr, "Rapport non écrit : %s\n", qPrintable(base));
        return 1;
    }
    mdFile.write(md.toUtf8());
    jsonFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
    std::printf("%s", qPrintable(md));
    return report.value("goalsMet").toBool() ? 0 : 3;
}
