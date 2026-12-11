// Bibliothèque de contenus enrichie : repères (favori, mots-clés, langue, catégorie), éléments gardés,
// recherche unifiée, réutilisation rapide.

#include "app/ContentCatalog.h"
#include "app/StudioController.h"
#include "content/SongParser.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

class CatalogTest : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<ServiceDocument> m_document;
    std::unique_ptr<LiveSession> m_live;
    std::unique_ptr<StudioController> m_studio;
    std::unique_ptr<ContentCatalog> m_catalog;
    QString m_song;
    QString m_carol;
    QString m_image;

    QStringList titles() const
    {
        QStringList list;
        for (const QVariant &entry : m_catalog->results())
            list << entry.toMap().value("title").toString();
        return list;
    }

    int count(const QString &kind) const
    {
        for (const QVariant &entry : m_catalog->kinds()) {
            if (entry.toMap().value("kind").toString() == kind)
                return entry.toMap().value("count").toInt();
        }
        return -1;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = std::make_unique<Library>();
        QVERIFY2(m_library->open(m_dir->filePath("bibliotheque")), qPrintable(m_library->lastError()));
        m_document = std::make_unique<ServiceDocument>(m_library.get());
        m_live = std::make_unique<LiveSession>(m_document.get(), m_library.get());
        m_studio = std::make_unique<StudioController>(m_library.get(), m_document.get(), m_live.get());

        // Deux chants aux paroles inventées, et une image.
        m_song = m_studio->saveSong({}, "Titre: Lumière du matin\nAuteur: Équipe d'essai\n\n[Couplet 1]\nLe jour se lève sur la ville\n", "owned")
                     .value("songId").toString();
        m_carol = m_studio->saveSong({}, "Titre: Veillée d'hiver\n\n[Couplet 1]\nLa neige tombe sur le village\n", "unknown").value("songId").toString();
        QVERIFY(!m_song.isEmpty() && !m_carol.isEmpty());
        MediaAsset image;
        image.name = "Fond étoilé";
        image.kind = "image";
        image.path = m_dir->filePath("fond.png");
        QFile file(image.path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("png");
        file.close();
        image.provenance.rightsStatus = "licensed";
        QVERIFY(m_library->saveMedia(image));
        m_image = image.id;

        m_catalog = std::make_unique<ContentCatalog>(m_library.get(), m_studio.get(), m_document.get(), m_live.get());
    }

    void cleanup()
    {
        m_catalog.reset();
        m_studio.reset();
        m_live.reset();
        m_document.reset();
        m_library.reset();
        m_dir.reset();
    }

    void everythingTheLibraryHoldsIsInOnePlace()
    {
        QCOMPARE(count("song"), 2);
        QCOMPARE(count("media"), 1);
        QCOMPARE(count("item"), 0);
        QVERIFY(count("template") >= 8);
        QCOMPARE(count("all"), 3 + count("template"));
        QVERIFY(titles().contains("Lumière du matin") && titles().contains("Fond étoilé"));
        // Chaque contenu dit les droits déclarés à son entrée dans la bibliothèque.
        QCOMPARE(m_catalog->entry("song", m_carol).value("rights").toString(), QString("unknown"));
        QCOMPARE(m_catalog->entry("media", m_image).value("rightsLabel").toString(), rightsStatusLabel("licensed"));
        QVERIFY(m_catalog->entry("song", "inconnu").isEmpty());
    }

    void contentIsFoundByTitleTextKindLanguageCategoryAndKeyword()
    {
        m_catalog->setQuery("NEIGE village");                       // paroles, sans accents ni casse
        QCOMPARE(titles(), QStringList({ "Veillée d'hiver" }));
        m_catalog->setQuery("equipe");                              // auteur
        QCOMPARE(titles(), QStringList({ "Lumière du matin" }));
        m_catalog->setQuery("etoile");                              // nom d'un média
        QCOMPARE(titles(), QStringList({ "Fond étoilé" }));
        m_catalog->setQuery("bandeau");                             // modèle de titre
        QVERIFY(titles().contains("Bandeau — nom et fonction"));
        m_catalog->setQuery("introuvable");
        QVERIFY(titles().isEmpty());

        // Repères posés par l'organisation : ils se cherchent comme le reste.
        m_catalog->setQuery("");
        m_catalog->setTags("song", m_carol, " Noël, veillée ,, noël ");
        m_catalog->setLanguage("song", m_carol, "français");
        m_catalog->setCategory("song", m_carol, "Fêtes");
        QCOMPARE(m_catalog->entry("song", m_carol).value("tags").toStringList(), QStringList({ "Noël", "veillée" }));   // sans doublon ni vide
        m_catalog->setQuery("noel");
        QCOMPARE(titles(), QStringList({ "Veillée d'hiver" }));
        m_catalog->setQuery("fetes francais");
        QCOMPARE(titles(), QStringList({ "Veillée d'hiver" }));

        // Filtres : par type, par mot-clé.
        m_catalog->setQuery("");
        m_catalog->setKind("media");
        QCOMPARE(titles(), QStringList({ "Fond étoilé" }));
        QCOMPARE(count("song"), 2);                                 // les autres onglets disent toujours ce qu'ils contiennent
        m_catalog->setKind("n'importe quoi");
        QCOMPARE(m_catalog->kind(), QString("all"));
        m_catalog->setTag("NOËL");
        QCOMPARE(titles(), QStringList({ "Veillée d'hiver" }));
        m_catalog->setTag("");
        QCOMPARE(m_catalog->tags().size(), 2);
        QCOMPARE(m_catalog->tags().at(0).toMap().value("count").toInt(), 1);
    }

    void favoritesComeFirstAndCanBeShownAlone()
    {
        QVERIFY(!m_catalog->entry("media", m_image).value("favorite").toBool());
        m_catalog->toggleFavorite("media", m_image);
        m_catalog->toggleFavorite("template", "lower-third");       // un modèle aussi peut être favori
        m_catalog->setKind("all");
        QVERIFY(m_catalog->results().at(0).toMap().value("favorite").toBool());
        QVERIFY(m_catalog->results().at(1).toMap().value("favorite").toBool());
        QVERIFY(!m_catalog->results().at(2).toMap().value("favorite").toBool());
        m_catalog->setFavoritesOnly(true);
        QCOMPARE(titles(), QStringList({ "Bandeau — nom et fonction", "Fond étoilé" }));
        m_catalog->toggleFavorite("media", m_image);
        QCOMPARE(titles(), QStringList({ "Bandeau — nom et fonction" }));
        // Un repère redevenu vide ne laisse rien dans la base.
        m_catalog->toggleFavorite("template", "lower-third");
        QVERIFY(m_library->marks().isEmpty());
    }

    void anItemOfTheRundownIsKeptAndReusedAsACopy()
    {
        QSignalSpy notices(m_catalog.get(), &ContentCatalog::notice);
        QVERIFY(!m_catalog->keepRundownItem(0).value("ok").toBool());            // pas de service ouvert
        QVERIFY(m_studio->newService("Culte de décembre"));
        QCOMPARE(m_studio->addSection("Accueil"), 0);
        QCOMPARE(m_studio->addAnnouncement("Repas partagé", "Dimanche prochain à midi"), 1);
        QCOMPARE(m_studio->addSong(m_song), 2);
        QCOMPARE(m_studio->addTitle("lower-third", { { "name", "Awa Koné" }, { "role", "Accueil" } }), 3);

        // Une section, un chant : pas à garder (le chant est déjà dans la bibliothèque), et c'est dit.
        QVERIFY(!m_catalog->keepRundownItem(0).value("ok").toBool());
        QVERIFY(m_catalog->keepRundownItem(2).value("message").toString().contains("déjà"));
        QVERIFY(!m_catalog->keepRundownItem(99).value("ok").toBool());

        const QVariantMap kept = m_catalog->keepRundownItem(1);
        QVERIFY2(kept.value("ok").toBool(), qPrintable(kept.value("message").toString()));
        const QString keptId = kept.value("id").toString();
        QVERIFY(m_catalog->keepRundownItem(3).value("ok").toBool());
        QCOMPARE(count("item"), 2);
        QCOMPARE(notices.count(), 6);                                             // chaque geste a reçu sa réponse
        const QVariantMap entry = m_catalog->entry("item", keptId);
        QCOMPARE(entry.value("title").toString(), QString("Repas partagé"));
        QCOMPARE(entry.value("kindLabel").toString(), itemKindLabel("announcement"));
        QVERIFY(entry.value("kept").toBool());
        m_catalog->setQuery("midi");                                              // le texte de ses diapositives se cherche
        QCOMPARE(titles(), QStringList({ "Repas partagé" }));
        m_catalog->setQuery("");

        // Dans un autre service : une copie, avec ses propres identifiants.
        QVERIFY(m_studio->newService("Culte de janvier"));
        const QVariantMap added = m_catalog->addToRundown("item", keptId);
        QVERIFY(added.value("ok").toBool());
        const ServiceItem &copy = m_document->service().items.at(0);
        QCOMPARE(copy.kind, QString("announcement"));
        QCOMPARE(copy.title, QString("Repas partagé"));
        QVERIFY(copy.id != keptId && copy.slides.at(0).id != m_library->savedItem(keptId).item.slides.at(0).id);
        // Retoucher la copie ne change pas l'original gardé.
        QVERIFY(m_studio->setItemField(0, "title", "Repas annulé"));
        QCOMPARE(m_library->savedItem(keptId).item.title, QString("Repas partagé"));

        // Les autres contenus s'ajoutent du même geste ; un modèle demande d'abord ses textes.
        QCOMPARE(m_catalog->addToRundown("song", m_song).value("index").toInt(), 1);
        QCOMPARE(m_catalog->addToRundown("media", m_image).value("index").toInt(), 2);
        QVERIFY(!m_catalog->addToRundown("template", "bumper").value("ok").toBool());
        QVERIFY(!m_catalog->addToRundown("item", "inconnu").value("ok").toBool());

        // Retiré de la bibliothèque : ses repères partent avec lui, le service garde ses diapositives.
        m_catalog->setTags("item", keptId, "annonces");
        QVERIFY(m_catalog->removeKept(keptId));
        QCOMPARE(count("item"), 1);
        QVERIFY(m_library->marks().isEmpty());
        QCOMPARE(m_document->service().items.at(0).slides.size(), 1);
    }

    void marksAndKeptItemsSurviveARestart()
    {
        m_catalog->toggleFavorite("song", m_song);
        m_catalog->setTags("song", m_song, "louange, matin");
        QVERIFY(m_studio->newService("Culte"));
        QCOMPARE(m_studio->addAnnouncement("Chorale", "Répétition jeudi"), 0);
        const QString keptId = m_catalog->keepRundownItem(0).value("id").toString();
        QVERIFY(!keptId.isEmpty());

        // Comme au redémarrage du poste : une nouvelle bibliothèque sur le même dossier.
        m_catalog.reset();
        m_studio.reset();
        m_live.reset();
        m_document.reset();
        m_library.reset();
        m_library = std::make_unique<Library>();
        QVERIFY(m_library->open(m_dir->filePath("bibliotheque")));
        m_document = std::make_unique<ServiceDocument>(m_library.get());
        m_live = std::make_unique<LiveSession>(m_document.get(), m_library.get());
        m_studio = std::make_unique<StudioController>(m_library.get(), m_document.get(), m_live.get());
        m_catalog = std::make_unique<ContentCatalog>(m_library.get(), m_studio.get(), m_document.get(), m_live.get());

        QVERIFY(m_catalog->entry("song", m_song).value("favorite").toBool());
        QCOMPARE(m_catalog->entry("song", m_song).value("tagText").toString(), QString("louange, matin"));
        QCOMPARE(m_catalog->entry("item", keptId).value("title").toString(), QString("Chorale"));
        QCOMPARE(m_library->savedItem(keptId).item.slides.size(), 1);
        QCOMPARE(m_library->savedItems().size(), 1);
        QVERIFY(m_library->savedItem("inconnu").id.isEmpty());
    }

    void aDeletedSongOrMediaLeavesNoMarkBehind()
    {
        m_catalog->toggleFavorite("song", m_carol);
        m_catalog->setTags("media", m_image, "fonds");
        QCOMPARE(m_library->marks().size(), 2);
        QVERIFY(m_studio->deleteSong(m_carol));
        QVERIFY(m_library->deleteMedia(m_image));
        QVERIFY(m_library->marks().isEmpty());
        QCOMPARE(count("song"), 1);
        QCOMPARE(count("media"), 0);
        QVERIFY(m_catalog->tags().isEmpty());
        // Un repère sans contenu désigné est refusé.
        QVERIFY(!m_library->saveMark({ "", "x", true, {}, {}, {} }));
        QVERIFY(!m_library->saveMark({ "song", "", true, {}, {}, {} }));
    }
};

QTEST_MAIN(CatalogTest)
#include "tst_catalog.moc"
