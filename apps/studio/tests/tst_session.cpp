// Document de service (édition, annulation, enregistrement), résolution des
// diapositives et session live (direct, suivant, répétition, reprise).

#include "content/BuiltinThemes.h"
#include "content/SlideBuilder.h"
#include "content/SongParser.h"
#include "data/Library.h"
#include "core/CameraDirectory.h"
#include "core/SceneClock.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

Song demoSong()
{
    return parseSongText("Titre: Chant d'essai\nAuteur: Équipe\n\nCouplet 1\na\nb\n\nRefrain\nc\nd\n\nCouplet 2\ne\nf\n\nRefrain").song;
}

QStringList titles(const Service &service)
{
    QStringList list;
    for (const ServiceItem &item : service.items)
        list << item.title;
    return list;
}

QVariantMap objectAt(const QVariantMap &resolved, int index)
{
    return resolved.value("objects").toList().value(index).toMap();
}

} // namespace


// Un annuaire de caméras simulé : la vraie caméra ne s'essaie que sur le matériel (autotest, avec l'accord de macOS).
class FakeCameras : public lyne::CameraDirectory
{
public:
    QList<Camera> cameras { { QStringLiteral("cam-1"), QStringLiteral("Caméra d'essai") } };
    bool allowed = true;
    QList<Camera> availableCameras() const override { return cameras; }
    QString cameraRefusal(const QString &id) const override
    {
        if (!allowed)
            return QStringLiteral("Accès aux caméras refusé (essai).");
        for (const Camera &camera : cameras) {
            if (camera.id == id)
                return {};
        }
        return QStringLiteral("Caméra absente (essai).");
    }
};

class SessionTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir *m_dir = nullptr;
    Library *m_library = nullptr;
    ServiceDocument *m_document = nullptr;
    LiveSession *m_live = nullptr;
    QString m_presentImage;

    // Déroulé d'essai :
    //   0 section « Louange »            (pas de diapositive)
    //   1 chant                          (4 diapositives)
    //   2 annonce masquée                (1)
    //   3 passage biblique               (2)
    //   4 image présente sur le disque   (1)
    //   5 vidéo dont le fichier manque   (1)
    //   6 compte à rebours               (1)
    void buildService()
    {
        MediaAsset image;
        image.name = "Fond présent";
        image.kind = "image";
        image.path = m_presentImage;
        QVERIFY(m_library->saveMedia(image));

        MediaAsset video;
        video.name = "Clip absent";
        video.kind = "video";
        video.path = m_dir->filePath("absent.mp4");
        QVERIFY(m_library->saveMedia(video));

        BibleTranslation translation;
        translation.id = "ex";
        translation.name = "Exemple";
        translation.abbreviation = "EX";
        translation.books = { { 43, "John", "Jean", 3 } };
        QList<BibleVerse> verses;
        for (int verse = 16; verse <= 18; ++verse)
            verses.append({ 43, 3, verse, QStringLiteral("Texte fictif %1").arg(verse) });

        QVERIFY(m_document->create("Culte d'essai", QDate(2026, 12, 13)));
        QVERIFY(m_document->addItem(SlideBuilder::sectionItem("Louange")) == 0);
        QVERIFY(m_document->addItem(SlideBuilder::songItem(demoSong())) == 1);
        ServiceItem hidden = SlideBuilder::announcementItem("Annonce masquée", "Ne doit pas passer toute seule");
        hidden.hidden = true;
        QVERIFY(m_document->addItem(hidden) == 2);
        QVERIFY(m_document->addItem(SlideBuilder::scriptureItem(translation, { 43, 3, 16, 18 }, verses)) == 3);
        QVERIFY(m_document->addItem(SlideBuilder::mediaItem(image)) == 4);
        QVERIFY(m_document->addItem(SlideBuilder::mediaItem(video)) == 5);
        QVERIFY(m_document->addItem(SlideBuilder::countdownItem(300, "Bientôt")) == 6);
    }

private slots:
    void init()
    {
        m_dir = new QTemporaryDir;
        m_presentImage = m_dir->filePath("fond.png");
        QFile file(m_presentImage);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("png");
        file.close();

        m_library = new Library(this);
        QVERIFY2(m_library->open(m_dir->filePath("bibliotheque")), qPrintable(m_library->lastError()));
        m_document = new ServiceDocument(m_library, this);
        m_live = new LiveSession(m_document, m_library, this);
    }

    void cleanup()
    {
        QCoreApplication::processEvents();  // écritures différées de la session
        delete m_live;
        delete m_document;
        delete m_library;
        delete m_dir;
    }

    // --- Document de service ------------------------------------------------------

    void everyEditIsSavedImmediately()
    {
        buildService();
        const QString id = m_document->service().id;

        // Une seconde bibliothèque ouverte sur les mêmes fichiers voit tout, sans « Enregistrer ».
        Library other;
        QVERIFY(other.open(m_library->directory()));
        const Service stored = other.service(id);
        QCOMPARE(stored.name, QString("Culte d'essai"));
        QCOMPARE(stored.items.size(), 7);
        QCOMPARE(stored.toJson(), m_document->service().toJson());
        QCOMPARE(stored.themeId, m_library->defaultThemeId());
    }

    void rundownEditsCanBeUndoneAndRedone()
    {
        buildService();
        const QStringList initial = titles(m_document->service());
        m_document->setStatus("live");

        QVERIFY(m_document->removeItem(1));
        QCOMPARE(m_document->service().items.size(), 6);
        QVERIFY(m_document->undoText().contains("supprimer"));

        QVERIFY(m_document->moveItem(0, 3));
        const int copy = m_document->duplicateItem(2);
        QCOMPARE(copy, 3);
        QVERIFY(m_document->service().items.at(2).id != m_document->service().items.at(3).id);
        QVERIFY(m_document->setItemHidden(0, true));
        QVERIFY(m_document->setName("Nouveau nom"));

        // On remonte tout l'historique : le déroulé initial revient à l'identique.
        while (m_document->canUndo() && titles(m_document->service()) != initial)
            QVERIFY(m_document->undo());
        QCOMPARE(titles(m_document->service()), initial);
        QCOMPARE(m_document->service().name, QString("Culte d'essai"));
        QCOMPARE(m_document->service().status, QString("live"));  // annuler ne sort pas du direct
        QCOMPARE(m_library->service(m_document->service().id).items.size(), 7);  // l'annulation est enregistrée aussi

        QVERIFY(m_document->canRedo());
        QVERIFY(m_document->redo());
        QCOMPARE(m_document->service().items.size(), 6);
        QVERIFY(m_document->undo());

        // Une nouvelle modification efface la pile « rétablir ».
        QVERIFY(m_document->setNotes("note"));
        QVERIFY(!m_document->canRedo());
    }

    void slideEditsAreUndoable()
    {
        buildService();
        const int song = 1;
        const QString firstId = m_document->service().items.at(song).slides.at(0).id;

        QCOMPARE(m_document->addSlide(song, SlideBuilder::textSlide("Diapositive ajoutée")), 4);
        QCOMPARE(m_document->duplicateSlide(song, 0), 1);
        QVERIFY(m_document->moveSlide(song, 0, 2));
        QVERIFY(m_document->removeSlide(song, 0));
        QCOMPARE(m_document->service().items.at(song).slides.size(), 5);

        Slide edited = m_document->service().items.at(song).slides.at(1);
        edited.notes = "Regarder le pasteur";
        QVERIFY(m_document->updateSlide(song, 1, edited));
        QCOMPARE(m_document->service().items.at(song).slides.at(1).id, firstId);  // identité conservée
        QCOMPARE(m_document->service().items.at(song).slides.at(1).notes, QString("Regarder le pasteur"));

        for (int i = 0; i < 5; ++i)
            QVERIFY(m_document->undo());
        QCOMPARE(m_document->service().items.at(song).slides.size(), 4);
        QCOMPARE(m_document->service().items.at(song).slides.at(0).id, firstId);

        // Modification sans effet : rien n'est empilé.
        const int depth = int(m_document->canUndo());
        QVERIFY(m_document->updateSlide(song, 0, m_document->service().items.at(song).slides.at(0)));
        QCOMPARE(int(m_document->canUndo()), depth);
    }

    void refusesInvalidOperations()
    {
        buildService();
        QVERIFY(!m_document->removeItem(99));
        QVERIFY(!m_document->moveItem(0, 99));
        QCOMPARE(m_document->duplicateItem(-1), -1);
        QCOMPARE(m_document->addSlide(0, SlideBuilder::blankSlide()), -1);  // une section n'a pas de diapositive
        QVERIFY(!m_document->removeSlide(1, 99));
        QVERIFY(!m_document->setName("   "));
        QVERIFY(!m_document->setStatus("inconnu"));
        QVERIFY(!m_document->lastError().isEmpty());
        QCOMPARE(m_document->service().items.size(), 7);

        ServiceDocument closed(m_library);
        QCOMPARE(closed.addItem(SlideBuilder::freeItem("x")), -1);
        QVERIFY(!closed.open("inconnu"));
        QVERIFY(!closed.create("  "));
    }

    void saveAsMakesAnIndependentCopy()
    {
        buildService();
        const Service original = m_document->service();
        QVERIFY(m_document->saveAs("Copie du culte"));

        const Service &copy = m_document->service();
        QVERIFY(copy.id != original.id);
        QCOMPARE(copy.name, QString("Copie du culte"));
        QCOMPARE(copy.items.size(), original.items.size());
        QVERIFY(copy.items.at(1).id != original.items.at(1).id);
        QVERIFY(copy.items.at(1).slides.at(0).id != original.items.at(1).slides.at(0).id);
        QCOMPARE(copy.status, QString("preparation"));
        QVERIFY(!m_document->canUndo());

        QVERIFY(m_document->removeItem(1));
        QCOMPARE(m_library->service(original.id).items.size(), 7);  // l'original n'est pas touché
        QCOMPARE(m_library->services().size(), 2);
    }

    void undoHistoryIsBounded()
    {
        QVERIFY(m_document->create("Historique"));
        for (int i = 0; i < ServiceDocument::kUndoLimit + 20; ++i)
            QVERIFY(m_document->setNotes(QString::number(i)));
        int undone = 0;
        while (m_document->undo())
            ++undone;
        QCOMPARE(undone, ServiceDocument::kUndoLimit);
    }

    // --- Résolution des diapositives ---------------------------------------------------

    void resolvesThemeStyleAndAutomaticLayout()
    {
        const Slide slide = SlideBuilder::announcementSlide("Titre", "Corps du texte");
        const QVariantMap night = SlideResolver::resolve(slide, m_library->theme(themes::kNight).style);

        QCOMPARE(night.value("layout").toString(), QString("announcement"));
        QCOMPARE(night.value("background").toMap().value("kind").toString(), QString("gradient"));
        QVERIFY(!night.value("band").toMap().value("present").toBool());
        QCOMPARE(night.value("plainText").toString(), QString("Titre\nCorps du texte"));
        QVERIFY(night.value("missingMedia").toStringList().isEmpty());

        const QVariantMap title = objectAt(night, 0);
        QCOMPARE(title.value("role").toString(), QString("title"));
        QCOMPARE(title.value("size").toInt(), 112);
        QCOMPARE(title.value("color").toString(), QString("#ffffff"));
        QVERIFY(title.value("autoPlaced").toBool());
        QVERIFY(title.value("y").toDouble() < objectAt(night, 1).value("y").toDouble());  // titre au-dessus du corps

        // Changer de thème restyle et remet en page sans toucher à la diapositive.
        const QVariantMap band = SlideResolver::resolve(slide, m_library->theme(themes::kLowerThird).style);
        const QVariantMap bandInfo = band.value("band").toMap();
        QVERIFY(bandInfo.value("present").toBool());
        for (int i = 0; i < 2; ++i) {
            const QVariantMap object = objectAt(band, i);
            QVERIFY(object.value("y").toDouble() >= bandInfo.value("y").toDouble());
            QVERIFY(object.value("y").toDouble() + object.value("h").toDouble()
                    <= bandInfo.value("y").toDouble() + bandInfo.value("height").toDouble() + 0.001);
            QCOMPARE(object.value("align").toString(), QString("left"));
        }

        // Thème vide ou inconnu : style de repli lisible.
        const QVariantMap fallback = SlideResolver::resolve(slide, {});
        QCOMPARE(objectAt(fallback, 1).value("color").toString(), QString("#ffffff"));
        QCOMPARE(fallback.value("background").toMap().value("kind").toString(), QString("gradient"));
    }

    void objectSettingsOverrideTheTheme()
    {
        Slide slide = SlideBuilder::textSlide("Texte");
        QJsonObject content = slide.content;
        QJsonArray objects = content.value("objects").toArray();
        QJsonObject object = objects.at(0).toObject();
        object.insert("size", 40);
        object.insert("color", "#ff0000");
        object.insert("x", 0.1);
        object.insert("y", 0.2);
        object.insert("w", 0.3);
        object.insert("h", 0.4);
        objects.replace(0, object);
        objects.append(QJsonObject { { "type", "shape" }, { "color", "#112233" }, { "radius", 12 } });
        content.insert("objects", objects);
        content.insert("background", QJsonObject { { "type", "color" }, { "color", "#101010" } });
        slide.content = content;

        const QVariantMap resolved = SlideResolver::resolve(slide, m_library->theme(themes::kNight).style);
        const QVariantMap text = objectAt(resolved, 0);
        QCOMPARE(text.value("size").toInt(), 40);
        QCOMPARE(text.value("color").toString(), QString("#ff0000"));
        QCOMPARE(text.value("weight").toInt(), 600);  // non précisé : vient du thème
        QCOMPARE(text.value("x").toDouble(), 0.1);
        QCOMPARE(text.value("h").toDouble(), 0.4);
        QVERIFY(!text.value("autoPlaced").toBool());
        QCOMPARE(objectAt(resolved, 1).value("type").toString(), QString("shape"));
        QCOMPARE(objectAt(resolved, 1).value("color").toString(), QString("#112233"));
        QCOMPARE(resolved.value("background").toMap().value("color").toString(), QString("#101010"));
    }

    void safetySlideNeverDependsOnMediaOrBand()
    {
        QJsonObject style = m_library->theme(themes::kLowerThird).style;
        style.insert("background", QJsonObject { { "type", "media" }, { "mediaId", "disparu" } });
        const QVariantMap safety = SlideResolver::safety("Un instant", "La présentation reprend", style);
        QVERIFY(!safety.value("band").toMap().value("present").toBool());
        QCOMPARE(safety.value("background").toMap().value("kind").toString(), QString("gradient"));
        QVERIFY(safety.value("missingMedia").toStringList().isEmpty());
        QCOMPARE(safety.value("objects").toList().size(), 2);
        QVERIFY(SlideResolver::empty().value("empty").toBool());
    }

    // --- Session live -------------------------------------------------------------------

    void startsOffAirThenGoesLiveOnFirstVisibleSlide()
    {
        buildService();
        QVERIFY(m_live->isServiceOpen());
        QVERIFY(!m_live->isOnAir());
        QVERIFY(m_live->programSlide().value("empty").toBool());
        QCOMPARE(m_live->liveItem(), -1);
        QVERIFY(m_live->hasNext());
        QVERIFY(!m_live->hasPrevious());
        QVERIFY(!m_live->previous());  // refus : rien avant
        QCOMPARE(m_live->serviceStatus(), QString("preparation"));

        QSignalSpy spy(m_live, &LiveSession::changed);
        QVERIFY(m_live->start());
        QVERIFY(spy.count() >= 1);
        QVERIFY(m_live->isOnAir());
        QCOMPARE(m_live->liveItem(), 1);  // la section est sautée
        QCOMPARE(m_live->liveSlide(), 0);
        QCOMPARE(m_live->liveItemTitle(), QString("Chant d'essai"));
        QCOMPARE(m_live->liveSlideLabel(), QString("Couplet 1"));
        QCOMPARE(m_live->programSlide().value("plainText").toString().section('\n', 0, 1), QString("a\nb"));
        QCOMPARE(m_live->currentSlide(), m_live->programSlide());
        QCOMPARE(m_live->nextLabel(), QString("Refrain"));
        QVERIFY(m_live->programSince() > 0);
        QCOMPARE(m_live->serviceStatus(), QString("live"));  // le service passe « En direct »
    }

    void walksTheRundownSkippingSectionsAndHiddenItems()
    {
        buildService();
        QVERIFY(m_live->start());

        QList<QPair<int, int>> visited { { m_live->liveItem(), m_live->liveSlide() } };
        while (m_live->next())
            visited.append({ m_live->liveItem(), m_live->liveSlide() });

        const QList<QPair<int, int>> expected { { 1, 0 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 3, 0 }, { 3, 1 },
                                                { 4, 0 }, { 5, 0 }, { 6, 0 } };
        QCOMPARE(visited, expected);
        QVERIFY(!m_live->hasNext());
        QVERIFY(!m_live->next());  // refus en fin de déroulé, la position ne bouge pas
        QCOMPARE(m_live->liveItem(), 6);

        // Retour arrière jusqu'au début, par le même chemin.
        for (int i = int(expected.size()) - 2; i >= 0; --i) {
            QVERIFY(m_live->previous());
            QCOMPARE(m_live->liveItem(), expected.at(i).first);
            QCOMPARE(m_live->liveSlide(), expected.at(i).second);
        }
        QVERIFY(!m_live->previous());
    }

    void hiddenItemCanBeSentExplicitlyAndNavigationContinues()
    {
        buildService();
        QVERIFY(m_live->goToItem(2));  // l'annonce masquée, envoyée volontairement
        QCOMPARE(m_live->liveItem(), 2);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->liveItem(), 3);
        QVERIFY(m_live->previous());
        QCOMPARE(m_live->liveItem(), 1);  // on ne retombe pas sur l'élément masqué
        QCOMPARE(m_live->liveSlide(), 3);

        QVERIFY(!m_live->goToItem(0));       // une section ne s'envoie pas
        QVERIFY(!m_live->goTo(1, 99));
        QVERIFY(!m_live->goTo(99, 0));
        QCOMPARE(m_live->liveItem(), 1);     // les refus ne déplacent rien
    }

    void safetiesNeverMoveThePosition()
    {
        buildService();
        QVERIFY(m_live->goTo(1, 2));
        const QVariantMap program = m_live->programSlide();

        m_live->toggleBlack();
        QVERIFY(m_live->isBlack());
        m_live->toggleSafety();
        QVERIFY(m_live->isSafety());
        m_live->setTextCleared(true);
        QCOMPARE(m_live->liveItem(), 1);
        QCOMPARE(m_live->liveSlide(), 2);
        QCOMPARE(m_live->programSlide(), program);  // le contenu reste intact dessous

        m_live->toggleBlack();
        m_live->toggleSafety();
        QVERIFY(!m_live->isBlack() && !m_live->isSafety());
        QVERIFY(m_live->isTextCleared());
        QVERIFY(m_live->next());
        QVERIFY(!m_live->isTextCleared());  // avancer réaffiche le texte

        m_live->setBlack(true);
        m_live->setSafety(true);
        m_live->clearAll();
        QVERIFY(m_live->isTextCleared() && m_live->isMediaCleared());
        QVERIFY(!m_live->isBlack() && !m_live->isSafety());
        QCOMPARE(m_live->liveSlide(), 3);
        QVERIFY(m_live->safetySlide().value("objects").toList().size() >= 1);
    }

    void announcementsPlayOverTheProgramWithoutChangingIt()
    {
        buildService();
        // Une annonce masquée ne passe pas : rien à lancer.
        QCOMPARE(m_live->announcementCount(), 0);
        QVERIFY(!m_live->startAnnouncements());
        QVERIFY(!m_live->isAnnouncementsOn());

        ServiceItem meal = SlideBuilder::announcementItem("Repas commun", "Après le culte, salle du bas");
        meal.durationSec = 3;
        QCOMPARE(m_document->addItem(meal), 7);
        QCOMPARE(m_document->addItem(SlideBuilder::announcementItem("Chorale", "Répétition jeudi")), 8);
        QCOMPARE(m_live->announcementCount(), 2);

        QVERIFY(m_live->goTo(1, 2));
        const QVariantMap program = m_live->programSlide();
        QVERIFY(m_live->startAnnouncements());
        QVERIFY(m_live->isAnnouncementsOn());
        QVERIFY(m_live->announcementSlide().value("plainText").toString().contains("Repas commun"));
        QCOMPARE(m_live->announcementLabel(), QString("Repas commun · 1/2"));
        // Le programme et le pointeur ne bougent pas.
        QCOMPARE(m_live->programSlide(), program);
        QCOMPARE(m_live->liveItem(), 1);
        QCOMPARE(m_live->liveSlide(), 2);
        QVERIFY(m_live->snapshot().value("announcements").toBool());

        // Chaque annonce reste la durée de son élément, puis la suivante vient, en boucle.
        QTRY_COMPARE_WITH_TIMEOUT(m_live->announcementLabel(), QString("Chorale · 2/2"), 4500);
        m_live->nextAnnouncement();
        QCOMPARE(m_live->announcementLabel(), QString("Repas commun · 1/2"));
        QVERIFY(m_live->startAnnouncements());                                  // déjà lancées : annonce suivante
        QCOMPARE(m_live->announcementLabel(), QString("Chorale · 2/2"));

        // Le programme continue dessous ; Noir et Sécurité restent indépendants.
        QVERIFY(m_live->next());
        QCOMPARE(m_live->liveSlide(), 3);
        QVERIFY(m_live->isAnnouncementsOn());
        m_live->setBlack(true);
        QVERIFY(m_live->isAnnouncementsOn());
        m_live->setBlack(false);

        // L'annonce affichée suit ses retouches ; masquée ou retirée, la boucle passe à la suivante.
        ServiceItem choir = m_document->service().items.at(8);
        choir.slides = SlideBuilder::announcementItem("Chorale", "Répétition vendredi").slides;
        QVERIFY(m_document->updateItem(8, choir));
        QVERIFY(m_live->announcementSlide().value("plainText").toString().contains("vendredi"));
        QVERIFY(m_document->setItemHidden(8, true));
        QCOMPARE(m_live->announcementLabel(), QString("Repas commun · 1/1"));
        QVERIFY(m_document->removeItem(7));
        QVERIFY(!m_live->isAnnouncementsOn());                                   // plus aucune annonce : calque retiré
        QVERIFY(m_live->announcementSlide().isEmpty());

        // « Effacer annonces » et « Effacer tout » rendent le programme tel qu'il était.
        QVERIFY(m_document->setItemHidden(7, false));
        QVERIFY(m_live->startAnnouncements());
        m_live->clearAnnouncements();
        QVERIFY(!m_live->isAnnouncementsOn());
        QVERIFY(m_live->startAnnouncements());
        m_live->clearAll();
        QVERIFY(!m_live->isAnnouncementsOn());
        QCOMPARE(m_live->liveSlide(), 3);
    }

    void rehearsalNeverReachesThePublicOutputs()
    {
        buildService();
        QVERIFY(m_live->goTo(1, 0));
        const QVariantMap program = m_live->programSlide();

        m_live->setRehearsal(true);
        QVERIFY(m_live->next());
        QVERIFY(m_live->next());
        QVERIFY(m_live->goTo(3, 1));
        QCOMPARE(m_live->liveItem(), 3);                 // le pointeur de l'opérateur avance…
        QCOMPARE(m_live->programSlide(), program);       // …les sorties publiques ne bougent pas
        QVERIFY(m_live->currentSlide() != program);      // le moniteur de régie montre la répétition
        QVERIFY(m_live->currentSlide().value("plainText").toString().contains("Texte fictif 18"));

        m_live->setRehearsal(false);
        QCOMPARE(m_live->liveItem(), 1);                 // retour à la position réellement à l'antenne
        QCOMPARE(m_live->liveSlide(), 0);
        QCOMPARE(m_live->currentSlide(), program);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->liveSlide(), 1);
        QVERIFY(m_live->programSlide() != program);      // hors répétition, le programme suit
    }

    void rehearsalBeforeGoingLiveLeavesOutputsEmpty()
    {
        buildService();
        m_live->setRehearsal(true);
        QVERIFY(m_live->start());
        QVERIFY(m_live->next());
        QVERIFY(!m_live->isOnAir());
        QVERIFY(m_live->programSlide().value("empty").toBool());
        QCOMPARE(m_live->serviceStatus(), QString("preparation"));  // répéter ne passe pas le service en direct
        m_live->setRehearsal(false);
        QCOMPARE(m_live->liveItem(), -1);
    }

    void liveSlideKeepsWhatWasSentUntilEditsAreAppliedAndSurvivesDeletion()
    {
        buildService();
        QVERIFY(m_live->goTo(1, 1));
        const QString sent = m_live->programSlide().value("plainText").toString();
        QVERIFY(!m_live->isProgramPending());
        QVERIFY(!m_live->applyProgramEdits());   // rien à appliquer

        // Corriger la diapositive au programme : la retouche reste hors antenne, et c'est signalé.
        Slide slide = m_document->service().items.at(1).slides.at(1);
        slide.content = SlideBuilder::textSlide("Texte corrigé").content;
        QVERIFY(m_document->updateSlide(1, 1, slide));
        QCOMPARE(m_live->programSlide().value("plainText").toString(), sent);
        QCOMPARE(m_live->currentSlide().value("plainText").toString(), sent);
        QVERIFY(m_live->isProgramPending());
        // Annuler la retouche : plus rien en attente.
        QVERIFY(m_document->undo());
        QVERIFY(!m_live->isProgramPending());
        QVERIFY(m_document->redo());
        QVERIFY(m_live->isProgramPending());
        // « Appliquer au direct » : la retouche passe à l'antenne, sans relancer la diapositive.
        const qint64 since = m_live->programSince();
        QVERIFY(m_live->applyProgramEdits());
        QCOMPARE(m_live->programSlide().value("plainText").toString(), QString("Texte corrigé"));
        QVERIFY(!m_live->isProgramPending());
        QCOMPARE(m_live->programSince(), since);
        // Un nouvel envoi applique aussi les retouches.
        slide.content = SlideBuilder::textSlide("Seconde correction").content;
        QVERIFY(m_document->updateSlide(1, 1, slide));
        QVERIFY(m_live->isProgramPending());
        QVERIFY(m_live->goTo(1, 1));
        QCOMPARE(m_live->programSlide().value("plainText").toString(), QString("Seconde correction"));
        QVERIFY(!m_live->isProgramPending());
        // Retoucher une autre diapositive ne met rien en attente.
        Slide other = m_document->service().items.at(1).slides.at(0);
        other.content = SlideBuilder::textSlide("Ailleurs").content;
        QVERIFY(m_document->updateSlide(1, 0, other));
        QVERIFY(!m_live->isProgramPending());

        // Réorganiser le déroulé ne perd pas la position.
        QVERIFY(m_document->moveItem(1, 4));
        QCOMPARE(m_live->liveItem(), 4);
        QCOMPARE(m_live->liveSlide(), 1);
        QVERIFY(m_document->undo());
        QCOMPARE(m_live->liveItem(), 1);

        // Supprimer l'élément à l'antenne : ce qui est affiché reste affiché…
        const QVariantMap program = m_live->programSlide();
        QVERIFY(m_document->removeItem(1));
        QCOMPARE(m_live->programSlide(), program);
        QVERIFY(m_live->isOnAir());
        QCOMPARE(m_live->liveItem(), -1);
        // …et « Suivant » repart de l'endroit où il se trouvait, pas du début.
        QVERIFY(m_live->next());
        QCOMPARE(m_live->liveItemTitle(), QString("Jean 3:16-18"));
        QCOMPARE(m_live->liveSlide(), 0);
    }

    void missingMediaGoesLiveWithAWarningInsteadOfCrashing()
    {
        buildService();
        QVERIFY(m_live->goToItem(4));  // image présente
        QVERIFY(m_live->programWarnings().isEmpty());
        QVariantMap background = m_live->programSlide().value("background").toMap();
        QCOMPARE(background.value("kind").toString(), QString("image"));
        QVERIFY(background.value("source").toString().startsWith("file://"));
        QVERIFY(!background.value("missing").toBool());

        QVERIFY(m_live->goToItem(5));  // vidéo dont le fichier a disparu
        QCOMPARE(m_live->programWarnings(), QStringList { "Clip absent" });
        background = m_live->programSlide().value("background").toMap();
        QVERIFY(background.value("missing").toBool());
        QVERIFY(background.value("source").toString().isEmpty());
        QCOMPARE(SlideResolver::playableMediaId(m_live->programSlide()), background.value("mediaId").toString());

        // Le déroulé signale l'élément concerné.
        QVERIFY(m_live->rundown()->get(5).value("warning").toString().contains("manquant"));
        QVERIFY(m_live->rundown()->get(4).value("warning").toString().isEmpty());
        QVERIFY(m_live->next());  // et la régie continue
    }

    void selectionIsIndependentFromTheLiveOutput()
    {
        buildService();
        QVERIFY(m_live->goTo(1, 0));
        m_live->selectItem(3);
        QCOMPARE(m_live->selectedItem(), 3);
        QCOMPARE(m_live->selectedItemKind(), QString("bible"));
        QCOMPARE(m_live->liveItem(), 1);  // regarder un autre élément n'envoie rien
        QCOMPARE(m_live->slides()->count(), 2);

        m_live->selectSlide(3, 1);
        QCOMPARE(m_live->selectedSlide(), 1);
        QVERIFY(m_live->slides()->get(1).value("selected").toBool());
        QVERIFY(!m_live->slides()->get(1).value("live").toBool());

        QVERIFY(m_live->sendSelectionLive());  // « Envoyer en direct »
        QCOMPARE(m_live->liveItem(), 3);
        QCOMPARE(m_live->liveSlide(), 1);
        QVERIFY(m_live->slides()->get(1).value("live").toBool());
        QVERIFY(m_live->resolvedSlide(3, 0).value("plainText").toString().contains("Texte fictif 16"));
        QVERIFY(m_live->resolvedSlide(99, 0).value("empty").toBool());
    }

    void modelsFlagLiveNextAndSelectedRows()
    {
        buildService();
        QCOMPARE(m_live->rundown()->count(), 7);
        QVERIFY(m_live->goTo(1, 3));  // dernière diapositive du chant

        const QVariantMap song = m_live->rundown()->get(1);
        QVERIFY(song.value("live").toBool());
        QVERIFY(song.value("selected").toBool());
        QCOMPARE(song.value("slideCount").toInt(), 4);
        QCOMPARE(song.value("kindLabel").toString(), QString("Chant"));
        QVERIFY(m_live->rundown()->get(2).value("hidden").toBool());
        QVERIFY(!m_live->rundown()->get(2).value("next").toBool());  // l'élément masqué n'est pas « suivant »
        QVERIFY(m_live->rundown()->get(3).value("next").toBool());
        QCOMPARE(m_live->rundown()->indexOfKey(m_document->service().items.at(6).id), 6);

        // Les vignettes portent la diapositive prête à dessiner.
        QCOMPARE(m_live->slides()->count(), 4);
        QVERIFY(m_live->slides()->get(3).value("live").toBool());
        QVERIFY(!m_live->slides()->get(3).value("slide").toMap().value("objects").toList().isEmpty());
    }

    void resumeIsOfferedAfterAnUnexpectedStop()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_live->goTo(3, 1));
        QCoreApplication::processEvents();  // la position est enregistrée juste après l'affichage

        // Simulation d'un arrêt brutal : nouvelle session sur la même bibliothèque.
        ServiceDocument document(m_library);
        LiveSession live(&document, m_library);
        QVERIFY(document.open(serviceId));
        QVERIFY(!live.isOnAir());             // rien n'est renvoyé à l'antenne sans l'opérateur
        QVERIFY(live.isResumeAvailable());
        QCOMPARE(live.resumeLabel(), QString("Jean 3:16-18 — Jean 3:18"));

        QVERIFY(live.resume());
        QCOMPARE(live.liveItem(), 3);
        QCOMPARE(live.liveSlide(), 1);
        QVERIFY(!live.isResumeAvailable());

        // L'opérateur peut aussi décliner.
        ServiceDocument other(m_library);
        LiveSession declined(&other, m_library);
        QCoreApplication::processEvents();
        QVERIFY(other.open(serviceId));
        QVERIFY(declined.isResumeAvailable());
        declined.dismissResume();
        QVERIFY(!declined.isResumeAvailable());
        QVERIFY(!declined.resume());
    }

    void channelsMoveAloneAndComeBackWithAResume()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_live->goTo(3, 0));
        // Chaque canal par son nom, les autres ne bougent pas.
        QVERIFY(m_live->setChannelShown("black", true));
        QVERIFY(m_live->isBlack() && !m_live->isSafety() && !m_live->isTextCleared());
        QVERIFY(m_live->setChannelShown("content", false));
        QVERIFY(m_live->isTextCleared() && m_live->isBlack());
        QVERIFY(!m_live->setChannelShown("inconnu", true));
        QVERIFY(!m_live->setChannelShown("announcements", true));             // aucune annonce au déroulé : rien ne s'affiche
        const QVariantMap mix = m_live->mixMap();
        QVERIFY(mix.value("black").toBool());
        QVERIFY(!mix.value("shown").toMap().value("content").toBool());
        QVERIFY(mix.value("shown").toMap().value("background").toBool());
        QCOMPARE(mix.value("background").toMap().value("mode").toString(), QString("slide"));
        // Une autre diapositive réaffiche le texte, le noir reste.
        QVERIFY(m_live->goTo(3, 1));
        QVERIFY(!m_live->isTextCleared() && m_live->isBlack());
        QVERIFY(m_live->setChannelShown("content", false));
        QCoreApplication::processEvents();                                     // l'état est enregistré juste après

        // Arrêt brutal : la reprise rend la position ET les canaux (le noir reste noir, le texte reste effacé).
        ServiceDocument document(m_library);
        LiveSession live(&document, m_library);
        QVERIFY(document.open(serviceId));
        QVERIFY(!live.isOnAir() && !live.isBlack());                           // rien avant le geste de l'opérateur
        QVERIFY(live.resume());
        QCOMPARE(live.liveSlide(), 1);
        QVERIFY(live.isBlack() && live.isTextCleared() && !live.isSafety() && !live.isMediaCleared());
        // Un autre service repart de zéro.
        QVERIFY(m_live->setChannelShown("safety", true));
        QVERIFY(m_document->create("Autre service"));
        QVERIFY(!m_live->isBlack() && !m_live->isSafety() && !m_live->isTextCleared());
    }

    void aPinnedBackgroundStaysUnderTheSlidesAndComesBackWithAResume()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QString imageId;
        QString missingVideoId;
        for (const MediaAsset &asset : m_library->media()) {
            if (asset.name == "Fond présent")
                imageId = asset.id;
            if (asset.name == "Clip absent")
                missingVideoId = asset.id;
        }
        QVERIFY(m_live->goTo(3, 0));
        QVERIFY(!m_live->pinBackground("inconnu"));
        QVERIFY(!m_live->pinBackground(missingVideoId));                     // fichier introuvable : refusé, et dit
        QVERIFY(m_live->pinnedBackground().isEmpty());
        QVERIFY(m_live->pinBackground(imageId));
        QCOMPARE(m_live->pinnedBackground().value("kind").toString(), QString("image"));
        QCOMPARE(m_live->pinnedBackgroundName(), QString("Fond présent"));
        QCOMPARE(m_live->mixMap().value("background").toMap().value("mode").toString(), QString("pinned"));
        // Les diapositives changent, le fond reste.
        QVERIFY(m_live->goTo(3, 1));
        QVERIFY(m_live->goTo(1, 0));
        QCOMPARE(m_live->pinnedBackground().value("kind").toString(), QString("image"));
        QCoreApplication::processEvents();

        // Arrêt brutal : la reprise rend aussi le fond épinglé.
        ServiceDocument document(m_library);
        LiveSession live(&document, m_library);
        QVERIFY(document.open(serviceId));
        QVERIFY(live.pinnedBackground().isEmpty());                          // rien avant le geste de l'opérateur
        QVERIFY(live.resume());
        QCOMPARE(live.pinnedBackgroundName(), QString("Fond présent"));
        // Détacher rend à chaque diapositive son propre fond.
        m_live->unpinBackground();
        QVERIFY(m_live->pinnedBackground().isEmpty());
        QCOMPARE(m_live->mixMap().value("background").toMap().value("mode").toString(), QString("slide"));
    }

    void theTickerRunsOverTheSlidesWithoutAJumpAndComesBackWithAResume()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_live->goTo(3, 0));
        QVERIFY(!m_live->setTickerShown(true));                                // aucun message : refusé
        m_live->setTickerMessages("Bienvenue à toutes et à tous\n\n  Repas partagé dimanche  ");
        QCOMPARE(m_live->tickerMap().value("messages").toStringList(), QStringList({ "Bienvenue à toutes et à tous", "Repas partagé dimanche" }));
        QVERIFY(m_live->setTickerShown(true));
        QVERIFY(m_live->mixMap().value("shown").toMap().value("ticker").toBool());
        // Une seconde plus tard (à 120 px/s), le premier message est entré de 120 px par la droite.
        const double now = SceneClock::nowMs();
        QVariantList layout = m_live->tickerLayout(now + 1000);
        QVERIFY(!layout.isEmpty());
        QVERIFY(qAbs(layout.at(0).toMap().value("x").toDouble() - (1920 - 120)) < 2.0);
        QCOMPARE(layout.at(0).toMap().value("text").toString(), QString("Bienvenue à toutes et à tous"));
        // Changer de vitesse ne fait pas sauter la bande à l'instant du changement.
        const double before = m_live->tickerLayout(SceneClock::nowMs()).value(0).toMap().value("x").toDouble();
        QVERIFY(m_live->setTickerOption("speed", 300));
        const double after = m_live->tickerLayout(SceneClock::nowMs()).value(0).toMap().value("x").toDouble();
        QVERIFY2(qAbs(before - after) < 3.0, qPrintable(QString("%1 → %2").arg(before).arg(after)));
        QVERIFY(!m_live->setTickerOption("position", "milieu"));
        QVERIFY(!m_live->setTickerOption("color", "rouge"));
        QVERIFY(m_live->setTickerOption("position", "top"));
        // Les diapositives changent, la bande ne repart pas.
        const qint64 started = SceneClock::nowMs();
        QVERIFY(m_live->goTo(3, 1));
        QVERIFY(m_live->tickerMap().value("shown").toBool());
        QVERIFY(m_live->tickerLayout(started + 2000).size() >= 1);
        // Une nouvelle liste n'interrompt pas le passage en cours.
        const QVariantList running = m_live->tickerLayout(SceneClock::nowMs());
        m_live->setTickerMessages("Nouvelle annonce");
        const QVariantList afterChange = m_live->tickerLayout(SceneClock::nowMs());
        QCOMPARE(afterChange.value(0).toMap().value("text"), running.value(0).toMap().value("text"));
        QCoreApplication::processEvents();

        // Arrêt brutal : la reprise rend la bande (repartie de la droite), avec ses messages et réglages.
        ServiceDocument document(m_library);
        LiveSession live(&document, m_library);
        QVERIFY(document.open(serviceId));
        QVERIFY(!live.tickerMap().value("shown").toBool());
        QVERIFY(live.resume());
        QVERIFY(live.tickerMap().value("shown").toBool());
        QCOMPARE(live.tickerMap().value("messages").toStringList(), QStringList({ "Nouvelle annonce" }));
        QCOMPARE(live.tickerMap().value("position").toString(), QString("top"));
        // « Effacer tout » la retire ; ses messages restent pour la relancer.
        m_live->clearAll();
        QVERIFY(!m_live->tickerMap().value("shown").toBool());
        QVERIFY(m_live->setChannelShown("ticker", true));
    }

    // Régie à deux pistes : préparer ne touche pas l'antenne, le direct ne touche pas la préparation, « Suivant » et
    // la prise passent PREVIEW à l'antenne avec la transition choisie, et une reprise rend LIVE seulement.
    void thePreviewAndTheLiveSceneMoveApart()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_document->service().items.at(1).slides.size() >= 4);
        auto base = [](int item, int slide) {
            return QVariantMap { { "track", "base" }, { "item", item }, { "slide", slide } };
        };
        QVERIFY(m_live->goTo(1, 0));
        QVERIFY(!m_live->isPreviewPrepared());
        QCOMPARE(m_live->previewScene().base.slide, 1);                       // sans préparation : la suivante
        const QString onAir = m_live->programSlide().value("id").toString();

        // Préparer une diapositive et la bande défilante : rien ne bouge à l'antenne.
        QVERIFY(m_live->sendToPreview(base(1, 2)));
        m_live->setTickerMessages("Bienvenue");
        QVERIFY(m_live->sendToPreview({ { "track", "overlay" }, { "id", "defilant" }, { "on", true } }));
        QVERIFY(m_live->isPreviewPrepared());
        QCOMPARE(m_live->previewScene().base.slide, 2);
        QVERIFY(m_live->previewScene().overlay(Scenes::kTickerId)->on);
        QCOMPARE(m_live->liveScene().base.slide, 0);
        QCOMPARE(m_live->programSlide().value("id").toString(), onAir);
        QVERIFY(!m_live->tickerMap().value("shown").toBool());
        QCOMPARE(m_live->nextSlide().value("id"), m_live->resolvedSlide(1, 2).value("id"));   // SUIVANT montre PREVIEW
        QCOMPARE(m_live->previewSceneMap().value("prepared").toBool(), true);

        // Direct : l'antenne change, la préparation reste.
        QVERIFY(m_live->sendDirectToLive(base(1, 1)));
        QCOMPARE(m_live->liveScene().base.slide, 1);
        QCOMPARE(m_live->previewScene().base.slide, 2);
        QVERIFY(m_live->previewScene().overlay(Scenes::kTickerId)->on);

        // Prise en Cut : l'antenne devient PREVIEW, la préparation repart sur la suivante.
        m_live->setTakeTransition("cut");
        m_live->setTakeTransition("rideau");                                    // inconnue : ignorée
        QCOMPARE(m_live->takeTransition(), QString("cut"));
        QVERIFY(m_live->takePreviewToLive());
        QCOMPARE(m_live->liveScene().base.slide, 2);
        QVERIFY(m_live->tickerMap().value("shown").toBool());
        QCOMPARE(m_live->programSlide().value("transition").toMap().value("type").toString(), QString("cut"));
        QVERIFY(!m_live->isPreviewPrepared());
        QCOMPARE(m_live->previewScene().base.slide, 3);

        // « Suivant » prend la préparation ; le Fondu dure une demi-seconde.
        m_live->setTakeTransition("fade");
        QVERIFY(m_live->sendToPreview(base(1, 0)));
        QVERIFY(m_live->next());
        QCOMPARE(m_live->liveScene().base.slide, 0);
        QCOMPARE(m_live->programSlide().value("transition").toMap().value("durationMs").toInt(), 500);
        // Un autre geste qui envoie la diapositive préparée l'a fait passer : PREVIEW repart sur la suivante.
        QVERIFY(m_live->sendToPreview(base(1, 2)));
        QVERIFY(m_live->goTo(1, 2));
        QVERIFY(!m_live->isPreviewPrepared());

        // Effacer un calque à la fois.
        QVERIFY(m_live->clearLayer("text"));
        QVERIFY(m_live->isTextCleared());
        QVERIFY(m_live->liveScene().textCleared);
        QVERIFY(m_live->clearLayer("defilant"));
        QVERIFY(!m_live->tickerMap().value("shown").toBool());
        QVERIFY(!m_live->clearLayer("hologramme"));

        // Refus, dits au journal ; la préparation ne bouge pas.
        QVERIFY(!m_live->sendToPreview({ { "track", "base" }, { "kind", "camera" }, { "deviceId", "x" } }));
        QVERIFY(!m_live->sendToPreview({ { "track", "base" }, { "kind", "media" }, { "mediaId", "x" } }));
        QVERIFY(!m_live->sendToPreview(base(0, 0)));                            // une section
        QVERIFY(!m_live->sendToPreview(base(1, 99)));
        QVERIFY(!m_live->sendDirectToLive({ { "track", "overlay" }, { "id", "pip" }, { "kind", "pip" }, { "on", true } }));
        QVERIFY(!m_live->sendToPreview({ { "track", "ailleurs" } }));
        m_live->setTickerMessages(QString());
        QVERIFY(!m_live->sendDirectToLive({ { "track", "overlay" }, { "id", "defilant" }, { "on", true } }));
        QVERIFY(!m_live->isPreviewPrepared());

        // Une reprise rend LIVE, pas la préparation.
        QVERIFY(m_live->sendToPreview(base(1, 3)));
        QCoreApplication::processEvents();
        ServiceDocument document(m_library);
        LiveSession live(&document, m_library);
        QVERIFY(document.open(serviceId));
        QVERIFY(live.resume());
        QCOMPARE(live.liveScene().base.slide, 2);
        QVERIFY(live.liveScene().textCleared);
        QVERIFY(!live.isPreviewPrepared());
        m_live->clearPreview();
        QVERIFY(!m_live->isPreviewPrepared());
    }

    // Le bandeau : une diapositive du déroulé par-dessus la base, qui ne bouge pas ; « Effacer texte » ne le touche
    // pas, « Effacer tout » le retire, une reprise le rend, la régie le prépare et l'envoie.
    void aBandShowsASlideOverTheBaseWithoutMovingIt()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_live->goTo(4, 0));                                            // base : le média
        QVERIFY(m_live->bandSlide().isEmpty());
        QVERIFY(!m_live->showBand(0, 0));                                       // une section
        QVERIFY(!m_live->showBand(3, 99));
        QVERIFY(!m_live->setChannelShown("band", true));                        // aucun bandeau encore montré
        QVERIFY(m_live->showBand(3, 0));
        QCOMPARE(m_live->liveItem(), 4);
        const QVariantMap band = m_live->bandSlide();
        QVERIFY(band.value("id").toString().startsWith("bandeau-"));
        QCOMPARE(band.value("background").toMap().value("kind").toString(), QString("transparent"));
        QVERIFY(band.value("band").toMap().value("present").toBool());
        QVERIFY(m_live->mixMap().value("shown").toMap().value("band").toBool());
        QVERIFY(m_live->liveScene().overlay(Scenes::kBandId)->on);
        QCOMPARE(Scenes::stack(m_live->liveScene()).last().id, Scenes::kBandId);
        m_live->setTextCleared(true);
        QVERIFY(!m_live->bandSlide().isEmpty());
        m_live->setTextCleared(false);
        QVERIFY(m_live->goTo(1, 0));                                             // la base change, le bandeau reste
        QCOMPARE(m_live->bandItem(), 3);
        QCoreApplication::processEvents();

        // Arrêt brutal : la reprise rend le bandeau.
        {
            ServiceDocument document(m_library);
            LiveSession live(&document, m_library);
            QVERIFY(document.open(serviceId));
            QVERIFY(live.resume());
            QCOMPARE(live.bandItem(), 3);
        }
        // Retiré puis rendu par son canal ; « Effacer tout » le retire.
        m_live->hideBand();
        QVERIFY(m_live->bandSlide().isEmpty());
        QVERIFY(m_live->setChannelShown("band", true));
        QCOMPARE(m_live->bandItem(), 3);
        m_live->clearAll();
        QCOMPARE(m_live->bandItem(), -1);
        // Par la régie : préparé sans toucher l'antenne, puis pris ; effacé comme un calque.
        QVERIFY(m_live->sendToPreview({ { "track", "overlay" }, { "kind", "band" }, { "params", QVariantMap { { "item", 3 }, { "slide", 0 } } } }));
        QCOMPARE(m_live->bandItem(), -1);
        QVERIFY(m_live->previewScene().overlay(Scenes::kBandId)->on);
        // Ce que reçoit le moniteur PREVIEW : le bandeau résolu, nommé.
        QVERIFY(m_live->previewSceneMap().value("bandSlide").toMap().value("id").toString().startsWith("bandeau-"));
        QVERIFY(!m_live->previewSceneMap().value("bandLabel").toString().isEmpty());
        QVERIFY(m_live->hasNext());
        QVERIFY(m_live->takePreviewToLive());
        QCOMPARE(m_live->bandItem(), 3);
        QVERIFY(m_live->clearLayer(Scenes::kBandId));
        QCOMPARE(m_live->bandItem(), -1);
        QVERIFY(!m_live->sendDirectToLive({ { "track", "overlay" }, { "kind", "band" }, { "params", QVariantMap { { "item", 0 } } } }));
        QVERIFY(m_live->sendDirectToLive({ { "track", "overlay" }, { "id", "bandeau" }, { "params", QVariantMap { { "item", 3 }, { "slide", 0 } } } }));
        QCOMPARE(m_live->bandItem(), 3);
    }

    // L'incrustation : une image de la bibliothèque dans un cadre, au-dessus du fond de la base et sous son texte ;
    // refus en clair, cadre gardé dans l'image, reprise, « Effacer tout », gestes de la régie.
    void aPipShowsAPictureOverTheBaseAndUnderItsText()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QString image;
        QString missing;
        for (const MediaAsset &asset : m_library->media()) {
            if (asset.name == "Fond présent")
                image = asset.id;
            if (asset.name == "Clip absent")
                missing = asset.id;
        }
        QVERIFY(!image.isEmpty() && !missing.isEmpty());
        QVERIFY(m_live->goTo(1, 0));
        QVERIFY(m_live->pipMap().isEmpty());
        QVERIFY(!m_live->showPip(QString()));
        QVERIFY(!m_live->showPip("inconnu"));
        QVERIFY(!m_live->showPip(missing));                                      // fichier introuvable
        QCOMPARE(m_live->pipChoices().size(), 1);                               // l'image présente seulement
        QVERIFY(!m_live->setChannelShown("pip", true));                         // aucun média choisi encore
        QVERIFY(m_live->showPip(image));
        QVariantMap pip = m_live->pipMap();
        QCOMPARE(pip.value("kind").toString(), QString("image"));
        QVERIFY(pip.value("source").toString().startsWith("file:"));
        QCOMPARE(m_live->pipSourceLabel(), QString("Fond présent"));
        QCOMPARE(m_live->liveItem(), 1);                                         // la base ne bouge pas
        // Le cadre reste dans l'image, d'une taille lisible.
        QVERIFY(m_live->setPipRect(0.9, -1, 0.5, 0.01));
        pip = m_live->pipMap();
        QCOMPARE(pip.value("x").toDouble(), 0.5);
        QCOMPARE(pip.value("y").toDouble(), 0.0);
        QCOMPARE(pip.value("h").toDouble(), 0.05);
        // Sous le texte de la base.
        const QList<Layer> layers = Scenes::stack(m_live->liveScene());
        int pipAt = -1;
        int textAt = -1;
        for (int i = 0; i < layers.size(); ++i) {
            if (layers.at(i).id == Scenes::kPipId)
                pipAt = i;
            if (layers.at(i).id == QLatin1String("base-text"))
                textAt = i;
        }
        QVERIFY(pipAt >= 0 && textAt > pipAt);
        // « Effacer média » ne la retire pas ; une reprise la rend ; « Effacer tout » la retire.
        m_live->setMediaCleared(true);
        QVERIFY(!m_live->pipMap().isEmpty());
        m_live->setMediaCleared(false);
        QCoreApplication::processEvents();
        {
            ServiceDocument document(m_library);
            LiveSession live(&document, m_library);
            QVERIFY(document.open(serviceId));
            QVERIFY(live.resume());
            QCOMPARE(live.pipMap().value("mediaId").toString(), image);
            QCOMPARE(live.pipMap().value("x").toDouble(), 0.5);
        }
        m_live->clearAll();
        QVERIFY(m_live->pipMap().isEmpty());
        QVERIFY(m_live->setChannelShown("pip", true));
        QVERIFY(!m_live->pipMap().isEmpty());
        m_live->hidePip();

        // Par la régie : préparée avec son cadre (l'antenne ne bouge pas), éteinte puis rallumée en PREVIEW, prise.
        const QVariantMap rect { { "x", 0.02 }, { "y", 0.7 }, { "w", 0.22 }, { "h", 0.22 } };
        QVERIFY(m_live->sendToPreview({ { "track", "overlay" }, { "kind", "pip" }, { "params", QVariantMap { { "mediaId", image }, { "rect", rect } } } }));
        QVERIFY(m_live->pipMap().isEmpty());
        QCOMPARE(m_live->previewSceneMap().value("pip").toMap().value("x").toDouble(), 0.02);
        QVERIFY(m_live->sendToPreview({ { "track", "overlay" }, { "id", "pip" }, { "on", false } }));
        QVERIFY(!m_live->previewScene().overlay(Scenes::kPipId)->on);
        QVERIFY(m_live->sendToPreview({ { "track", "overlay" }, { "id", "pip" }, { "on", true } }));
        QVERIFY(m_live->takePreviewToLive());
        pip = m_live->pipMap();
        QCOMPARE(pip.value("x").toDouble(), 0.02);
        QCOMPARE(pip.value("w").toDouble(), 0.22);
        QVERIFY(m_live->clearLayer("pip"));
        QVERIFY(m_live->pipMap().isEmpty());
        QVERIFY(!m_live->sendDirectToLive({ { "track", "overlay" }, { "kind", "pip" },
                                            { "params", QVariantMap { { "source", QVariantMap { { "kind", "camera" }, { "deviceId", "x" } } } } } }));
        QVERIFY(!m_live->sendDirectToLive({ { "track", "overlay" }, { "kind", "pip" }, { "params", QVariantMap { { "mediaId", missing } } } }));
        QVERIFY(m_live->pipMap().isEmpty());
    }

    // Une caméra en base remplace la diapositive (son texte masqué, son média arrêté) ; en incrustation, elle passe sous
    // le texte ; une diapositive envoyée la remplace ; la régie la prépare et l'envoie ; refus en clair.
    void aCameraBecomesTheBaseOrAPipAndASlideReplacesIt()
    {
        buildService();
        const QString serviceId = m_document->service().id;
        QVERIFY(m_live->goTo(1, 0));
        QVERIFY(!m_live->showCameraBase("cam-1"));                              // aucun annuaire : aucune caméra
        FakeCameras cameras;
        m_live->setCameraDirectory(&cameras);
        QVERIFY(!m_live->showCameraBase("autre"));
        QVERIFY(m_live->showCameraBase("cam-1"));
        const QVariantMap base = m_live->cameraBaseMap();
        QCOMPARE(base.value("source").toString(), QString("camera:cam-1"));
        QCOMPARE(base.value("name").toString(), QString("Caméra d'essai"));
        QCOMPARE(base.value("w").toDouble(), 1.0);
        QCOMPARE(m_live->liveScene().base.kind, SceneBase::Kind::Camera);
        QVERIFY(!Scenes::stack(m_live->liveScene()).contains(Layer { "base-text", "slide", LayerClass::BaseText }));
        // Ce qui passe par-dessus reste : un bandeau au-dessus de la caméra.
        QVERIFY(m_live->showBand(3, 0));
        QCOMPARE(Scenes::stack(m_live->liveScene()).last().id, Scenes::kBandId);
        // « Effacer média » la masque ; « Média » la rend.
        m_live->setMediaCleared(true);
        QVERIFY(m_live->cameraBaseMap().isEmpty());
        m_live->setMediaCleared(false);
        QVERIFY(!m_live->cameraBaseMap().isEmpty());
        QCoreApplication::processEvents();
        {
            // Reprise : la caméra revient en base si elle est encore là.
            ServiceDocument document(m_library);
            LiveSession live(&document, m_library);
            live.setCameraDirectory(&cameras);
            QVERIFY(document.open(serviceId));
            QVERIFY(live.resume());
            QCOMPARE(live.cameraBaseMap().value("cameraId").toString(), QString("cam-1"));
        }
        // Une diapositive envoyée remplace la caméra.
        QVERIFY(m_live->goTo(1, 1));
        QVERIFY(m_live->cameraBaseMap().isEmpty());
        QCOMPARE(m_live->liveScene().base.kind, SceneBase::Kind::Slide);

        // Par la régie : préparée (PREVIEW la montre, l'antenne ne bouge pas), puis prise.
        QVERIFY(m_live->sendToPreview({ { "track", "base" }, { "kind", "camera" }, { "deviceId", "cam-1" } }));
        QVERIFY(m_live->cameraBaseMap().isEmpty());
        QCOMPARE(m_live->previewSceneMap().value("baseSource").toMap().value("cameraId").toString(), QString("cam-1"));
        QCOMPARE(m_live->nextLabel(), QString("Caméra d'essai"));
        QVERIFY(m_live->hasNext());
        QVERIFY(m_live->takePreviewToLive());
        QCOMPARE(m_live->cameraBaseMap().value("cameraId").toString(), QString("cam-1"));
        QVERIFY(!m_live->isPreviewPrepared());

        // En incrustation : sous le texte ; la liste des incrustations la propose.
        bool listed = false;
        for (const QVariant &choice : m_live->pipChoices())
            listed = listed || (choice.toMap().value("kind") == "camera" && choice.toMap().value("id") == "cam-1");
        QVERIFY(listed);
        QVERIFY(m_live->goTo(1, 0));
        QVERIFY(m_live->sendDirectToLive({ { "track", "overlay" }, { "kind", "pip" },
                                           { "params", QVariantMap { { "source", QVariantMap { { "kind", "camera" }, { "deviceId", "cam-1" } } } } } }));
        QCOMPARE(m_live->pipMap().value("kind").toString(), QString("camera"));
        QCOMPARE(m_live->pipSourceLabel(), QString("Caméra d'essai"));
        const QList<Layer> layers = Scenes::stack(m_live->liveScene());
        QVERIFY(layers.indexOf(Layer { Scenes::kPipId, "pip", LayerClass::Picture }) < layers.indexOf(Layer { "base-text", "slide", LayerClass::BaseText }));
        // Accès refusé : plus rien ne passe, et la raison est dite.
        cameras.allowed = false;
        QVERIFY(m_live->pipMap().isEmpty());
        QVERIFY(!m_live->showCameraBase("cam-1"));
        QVERIFY(!m_live->sendToPreview({ { "track", "base" }, { "kind", "camera" }, { "deviceId", "cam-1" } }));
        m_live->setCameraDirectory(nullptr);
    }

    void snapshotDescribesTheSessionForRemotes()
    {
        QCOMPARE(m_live->snapshot().value("serviceOpen").toBool(), false);
        buildService();
        QVERIFY(m_live->goTo(1, 0));
        m_live->setBlack(true);

        const QJsonObject snapshot = m_live->snapshot();
        QVERIFY(snapshot.value("serviceOpen").toBool());
        QCOMPARE(snapshot.value("serviceName").toString(), QString("Culte d'essai"));
        QCOMPARE(snapshot.value("serviceStatus").toString(), QString("live"));
        QCOMPARE(snapshot.value("itemIndex").toInt(), 1);
        QCOMPARE(snapshot.value("slideIndex").toInt(), 0);
        QCOMPARE(snapshot.value("slideLabel").toString(), QString("Couplet 1"));
        QVERIFY(snapshot.value("slideText").toString().startsWith("a\nb"));
        QCOMPARE(snapshot.value("nextLabel").toString(), QString("Refrain"));
        QVERIFY(snapshot.value("black").toBool());
        QVERIFY(snapshot.value("hasNext").toBool());
        QVERIFY(!snapshot.value("hasPrevious").toBool());
        QCOMPARE(snapshot.value("rundown").toArray().size(), 7);
    }

    void closingTheServiceClearsTheProgram()
    {
        buildService();
        QVERIFY(m_live->start());
        m_document->close();
        QVERIFY(!m_live->isServiceOpen());
        QVERIFY(!m_live->isOnAir());
        QVERIFY(m_live->programSlide().value("empty").toBool());
        QCOMPARE(m_live->rundown()->count(), 0);
        QVERIFY(!m_live->next());
    }
};

QTEST_MAIN(SessionTest)
#include "tst_session.moc"
