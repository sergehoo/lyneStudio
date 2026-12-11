// Bibliothèque locale : schéma, réglages, thèmes, chants, médias, Bible et
// services — avec fermeture et réouverture réelles de la base.

#include "content/BuiltinThemes.h"
#include "content/SlideBuilder.h"
#include "data/Library.h"

#include <QJsonDocument>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

Song sampleSong()
{
    Song song;
    song.title = QStringLiteral("Chant d'essai — Éclat du matin");
    song.author = QStringLiteral("Équipe Lyne");
    song.copyright = QStringLiteral("Texte d'exemple, libre de droits");
    song.provenance = { QStringLiteral("saisie manuelle"), QStringLiteral("créé pour les tests"), QStringLiteral("owned") };
    song.sections = {
        { QStringLiteral("s1"), QStringLiteral("verse"), QStringLiteral("Couplet 1"), QStringLiteral("Première ligne\nDeuxième ligne") },
        { QStringLiteral("s2"), QStringLiteral("chorus"), QStringLiteral("Refrain"), QStringLiteral("Ligne du refrain\nEncore le refrain") },
    };
    song.sequence = { QStringLiteral("s1"), QStringLiteral("s2"), QStringLiteral("s1"), QStringLiteral("s2") };
    return song;
}

BibleTranslation sampleTranslation(QList<BibleVerse> *verses)
{
    BibleTranslation translation;
    translation.id = QStringLiteral("exemple");
    translation.name = QStringLiteral("Traduction d'exemple");
    translation.abbreviation = QStringLiteral("EX");
    translation.language = QStringLiteral("fr");
    translation.provenance = { QStringLiteral("test"), QStringLiteral("texte fictif"), QStringLiteral("owned") };
    translation.books = { { 43, QStringLiteral("John"), QStringLiteral("Jean"), 3 } };
    for (int chapter = 1; chapter <= 3; ++chapter) {
        for (int verse = 1; verse <= 20; ++verse)
            verses->append({ 43, chapter, verse, QStringLiteral("Texte fictif Jean %1:%2 lumière").arg(chapter).arg(verse) });
    }
    return translation;
}

} // namespace

class LibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void createsSchemaAndBuiltinThemes()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY2(library.open(dir.path()), qPrintable(library.lastError()));
        QCOMPARE(library.database().schemaVersion(), Database::kSchemaVersion);
        QVERIFY(QFile::exists(dir.filePath("lyne-studio.sqlite")));
        QVERIFY(QDir(library.mediaDirectory()).exists());

        const QList<Theme> themes = library.themes();
        QCOMPARE(themes.size(), builtinThemes().size());
        QVERIFY(!library.theme(library.defaultThemeId()).id.isEmpty());
        QVERIFY(library.theme(themes::kLowerThird).style.contains("band"));
    }

    void settingsSurviveReopen()
    {
        QTemporaryDir dir;
        {
            Library library;
            QVERIFY(library.open(dir.path()));
            QCOMPARE(library.setting("absent", "repli"), QString("repli"));
            QVERIFY(library.setSetting("session.lastService", "abc"));
            QVERIFY(library.setSetting("session.lastService", "def"));  // remplacement
            QVERIFY(library.setSettingObject("screens", { { "led", "assemblee" } }));
        }
        Library library;
        QVERIFY(library.open(dir.path()));
        QCOMPARE(library.setting("session.lastService"), QString("def"));
        QCOMPARE(library.settingObject("screens").value("led").toString(), QString("assemblee"));
    }

    void builtinThemesAreProtectedCustomThemesAreNot()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));

        QVERIFY(!library.deleteTheme(themes::kNight));
        Theme builtin = library.theme(themes::kNight);
        builtin.name = "Modifié";
        QVERIFY(!library.saveTheme(builtin));
        QCOMPARE(library.theme(themes::kNight).name, builtinThemes().constFirst().name);

        // Dupliquer pour personnaliser.
        Theme custom;
        custom.name = "Mon thème";
        custom.style = library.theme(themes::kNight).style;
        QSignalSpy spy(&library, &Library::themesChanged);
        QVERIFY(library.saveTheme(custom));
        QVERIFY(!custom.id.isEmpty());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(library.themes().size(), builtinThemes().size() + 1);
        QVERIFY(!library.theme(custom.id).builtin);

        QVERIFY(library.deleteTheme(custom.id));
        QVERIFY(library.theme(custom.id).id.isEmpty());

        Theme unnamed;
        QVERIFY(!library.saveTheme(unnamed));
    }

    void songsRoundTripAndAccentInsensitiveSearch()
    {
        QTemporaryDir dir;
        Song saved = sampleSong();
        {
            Library library;
            QVERIFY(library.open(dir.path()));
            QVERIFY2(library.saveSong(saved), qPrintable(library.lastError()));
            Song other;
            other.title = "Autre chant";
            other.sections = { { QString(), "verse", "Couplet 1", "Paroles différentes" } };
            QVERIFY2(library.saveSong(other), qPrintable(library.lastError()));
            QVERIFY(!other.sections.constFirst().id.isEmpty());  // identifiant attribué
        }

        Library library;
        QVERIFY(library.open(dir.path()));
        QCOMPARE(library.songs().size(), 2);

        const Song loaded = library.song(saved.id);
        QCOMPARE(loaded.title, saved.title);
        QCOMPARE(loaded.author, saved.author);
        QCOMPARE(loaded.sections, saved.sections);
        QCOMPARE(loaded.sequence, saved.sequence);
        QCOMPARE(loaded.provenance, saved.provenance);
        QCOMPARE(loaded.orderedSections().size(), 4);

        // Recherche sans accents ni casse, dans le titre comme dans les paroles.
        QCOMPARE(library.songs("eclat").size(), 1);
        QCOMPARE(library.songs("ÉCLAT DU MATIN").size(), 1);
        QCOMPARE(library.songs("refrain").size(), 1);
        QCOMPARE(library.songs("differentes").size(), 1);
        QCOMPARE(library.songs("introuvable").size(), 0);
        QCOMPARE(library.songs("100%").size(), 0);  // caractères spéciaux de LIKE neutralisés

        QVERIFY(library.deleteSong(saved.id));
        QVERIFY(library.song(saved.id).id.isEmpty());

        Song untitled;
        QVERIFY(!library.saveSong(untitled));
    }

    void mediaFoldersAndPlaylistsAreKeptAndTidy()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));
        QStringList ids;
        for (const char *name : { "a.png", "b.mp4", "c.mp4" }) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
            file.close();
            MediaAsset asset;
            asset.name = QString::fromLatin1(name);
            asset.kind = QString::fromLatin1(name).endsWith(".png") ? "image" : "video";
            asset.path = dir.filePath(name);
            QVERIFY(library.saveMedia(asset));
            ids << asset.id;
        }
        // Dossiers : rangés, listés, et jamais écrasés par une mise à jour de la fiche (synchronisation, relink…).
        QVERIFY(library.setMediaFolder(ids.at(1), "Annonces"));
        QVERIFY(library.setMediaFolder(ids.at(2), "Fonds"));
        QCOMPARE(library.mediaFolders(), QStringList({ "Annonces", "Fonds" }));
        MediaAsset updated = library.mediaAsset(ids.at(1));
        QCOMPARE(updated.folder, QString("Annonces"));
        updated.name = "b renommé";
        updated.folder.clear();
        QVERIFY(library.saveMedia(updated));
        QCOMPARE(library.mediaAsset(ids.at(1)).folder, QString("Annonces"));
        QVERIFY(!library.setMediaFolder("inconnu", "X"));

        // Listes de lecture : ordre gardé ; un média retiré de la bibliothèque en sort aussi.
        Playlist list;
        list.name = "Avant le culte";
        list.mediaIds = { ids.at(1), ids.at(0), ids.at(2) };
        QVERIFY(library.savePlaylist(list));
        QCOMPARE(library.playlists().size(), 1);
        QCOMPARE(library.playlist(list.id).mediaIds, QStringList({ ids.at(1), ids.at(0), ids.at(2) }));
        QVERIFY(library.deleteMedia(ids.at(0)));
        QCOMPARE(library.playlist(list.id).mediaIds, QStringList({ ids.at(1), ids.at(2) }));
        Playlist unnamed;
        QVERIFY(!library.savePlaylist(unnamed));
        QVERIFY(library.deletePlaylist(list.id));
        QVERIFY(library.playlists().isEmpty());
        QVERIFY(QFile::exists(dir.filePath("b.mp4")));   // aucun fichier n'est jamais supprimé
    }

    void mediaRoundTripAndMissingFileDetection()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));

        const QString present = dir.filePath("present.png");
        QFile file(present);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
        file.close();

        MediaAsset asset;
        asset.name = "Image d'essai";
        asset.kind = "image";
        asset.path = present;
        asset.width = 1280;
        asset.height = 720;
        asset.provenance.rightsStatus = "owned";
        QVERIFY2(library.saveMedia(asset), qPrintable(library.lastError()));

        MediaAsset loaded = library.mediaAsset(asset.id);
        QCOMPARE(loaded.name, asset.name);
        QCOMPARE(loaded.width, 1280);
        QVERIFY(loaded.exists());
        QVERIFY(loaded.importedAt.isValid());

        // Le fichier disparaît : la fiche reste et le signale.
        QVERIFY(QFile::remove(present));
        QVERIFY(!library.mediaAsset(asset.id).exists());

        // Relier à un nouvel emplacement.
        const QString moved = dir.filePath("deplace.png");
        QFile movedFile(moved);
        QVERIFY(movedFile.open(QIODevice::WriteOnly));
        movedFile.close();
        loaded.path = moved;
        QVERIFY(library.saveMedia(loaded));
        QVERIFY(library.mediaAsset(asset.id).exists());
        QCOMPARE(library.media().size(), 1);
        QCOMPARE(library.media("essai").size(), 1);
        QCOMPARE(library.media("absent").size(), 0);

        QVERIFY(library.deleteMedia(asset.id));
        QVERIFY(QFile::exists(moved));  // supprimer la fiche ne touche jamais au fichier
    }

    void bibleImportLookupSearchAndReplace()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));

        QList<BibleVerse> verses;
        BibleTranslation translation = sampleTranslation(&verses);
        QVERIFY2(library.importTranslation(translation, verses), qPrintable(library.lastError()));
        QCOMPARE(library.translations().size(), 1);

        const BibleTranslation loaded = library.translation("exemple");
        QCOMPARE(loaded.verseCount, 60);
        QCOMPARE(loaded.books.size(), 1);
        QCOMPARE(loaded.book(43)->name, QString("Jean"));
        QCOMPARE(loaded.provenance.rightsStatus, QString("owned"));

        const QList<BibleVerse> range = library.verses("exemple", 43, 3, 16, 18);
        QCOMPARE(range.size(), 3);
        QCOMPARE(range.constFirst().verse, 16);
        QVERIFY(range.constLast().text.contains("3:18"));
        QCOMPARE(library.verseCount("exemple", 43, 3), 20);
        QCOMPARE(library.verses("exemple", 43, 9, 1, 5).size(), 0);  // chapitre absent

        QCOMPARE(library.searchVerses("exemple", "Jean 2:1", 100).size(), 11);  // 2:1 et 2:10 à 2:19
        QCOMPARE(library.searchVerses("exemple", "lumière", 5).size(), 5);       // limite respectée
        QCOMPARE(library.searchVerses("exemple", "x").size(), 0);                // terme trop court

        // Réimporter la même traduction la remplace entièrement.
        QList<BibleVerse> fewer { { 43, 1, 1, "Unique verset" } };
        QVERIFY(library.importTranslation(translation, fewer));
        QCOMPARE(library.translation("exemple").verseCount, 1);
        QCOMPARE(library.verses("exemple", 43, 3, 1, 99).size(), 0);

        QVERIFY(!library.importTranslation(translation, {}));  // rien à importer : refus
        QCOMPARE(library.translation("exemple").verseCount, 1);  // l'existant est intact

        QVERIFY(library.deleteTranslation("exemple"));
        QCOMPARE(library.verses("exemple", 43, 1, 1, 1).size(), 0);  // versets supprimés en cascade
    }

    void serviceKeepsOrderAndContentAcrossReopen()
    {
        QTemporaryDir dir;
        QString serviceId;
        QJsonObject savedDocument;

        {
            Library library;
            QVERIFY(library.open(dir.path()));

            QList<BibleVerse> verses;
            BibleTranslation translation = sampleTranslation(&verses);
            MediaAsset image;
            image.id = "media-image";
            image.name = "Fond";
            image.kind = "image";
            image.path = "/chemin/fond.png";
            MediaAsset video = image;
            video.id = "media-video";
            video.name = "Clip";
            video.kind = "video";
            video.durationMs = 42000;

            Service service;
            service.name = "Culte du dimanche";
            service.date = QDate(2026, 12, 13);
            service.themeId = themes::kNight;
            service.notes = "Répétition à 9 h";
            service.items = {
                SlideBuilder::sectionItem("Louange"),
                SlideBuilder::songItem(sampleSong()),
                SlideBuilder::scriptureItem(translation, { 43, 3, 16, 18 }, verses.mid(55, 3)),
                SlideBuilder::mediaItem(image),
                SlideBuilder::mediaItem(video),
                SlideBuilder::announcementItem("Repas partagé", "Dimanche prochain à midi"),
                SlideBuilder::countdownItem(300, "Le culte commence bientôt"),
            };
            service.items[1].notes = "Tonalité de sol";
            service.items[5].hidden = true;

            QSignalSpy spy(&library, &Library::servicesChanged);
            QVERIFY2(library.saveService(service), qPrintable(library.lastError()));
            QCOMPARE(spy.count(), 1);
            QCOMPARE(service.revision, 1);
            serviceId = service.id;
            savedDocument = service.toJson();

            const QList<ServiceSummary> list = library.services();
            QCOMPARE(list.size(), 1);
            QCOMPARE(list.constFirst().itemCount, 7);
            QCOMPARE(list.constFirst().date, QDate(2026, 12, 13));
        }

        // Fermeture complète puis réouverture : rien ne doit avoir bougé.
        Library library;
        QVERIFY(library.open(dir.path()));
        QVERIFY(library.hasService(serviceId));
        Service loaded = library.service(serviceId);
        QCOMPARE(loaded.name, QString("Culte du dimanche"));
        QCOMPARE(loaded.items.size(), 7);
        QCOMPARE(loaded.toJson(), savedDocument);  // ordre, contenus, notes, identifiants

        const QStringList kinds { "section", "song", "bible", "media", "media", "announcement", "countdown" };
        for (int i = 0; i < kinds.size(); ++i)
            QCOMPARE(loaded.items.at(i).kind, kinds.at(i));
        QCOMPARE(loaded.items.at(1).slides.size(), 4);
        QCOMPARE(loaded.items.at(1).notes, QString("Tonalité de sol"));
        QVERIFY(loaded.items.at(5).hidden);
        QCOMPARE(loaded.items.at(4).durationSec, 42);
        QCOMPARE(loaded.totalSlides(), 4 + 2 + 1 + 1 + 1 + 1);

        // Réordonner, enregistrer : la révision avance et l'ordre tient.
        loaded.items.move(1, 6);
        QVERIFY(library.saveService(loaded));
        QCOMPARE(loaded.revision, 2);
        QCOMPARE(library.service(serviceId).items.constLast().kind, QString("song"));
        QCOMPARE(library.services().size(), 1);

        QVERIFY(library.service("inconnu").id.isEmpty());
        QVERIFY(library.deleteService(serviceId));
        QVERIFY(!library.hasService(serviceId));

        Service unnamed;
        QVERIFY(!library.saveService(unnamed));
    }

    void refusesDatabaseFromNewerVersionWithoutTouchingIt()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("lyne-studio.sqlite");
        {
            Library library;
            QVERIFY(library.open(dir.path()));
            QVERIFY(library.setSetting("temoin", "intact"));
            QSqlQuery query(library.database().handle());
            QVERIFY(query.exec("PRAGMA user_version = 99"));
        }

        Library library;
        QVERIFY(!library.open(dir.path()));
        QVERIFY2(library.lastError().contains("plus récente"), qPrintable(library.lastError()));

        // La base n'a pas été modifiée.
        Database raw;
        QVERIFY(!raw.open(path));
        {
            const QString name = "verification";
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
                db.setDatabaseName(path);
                QVERIFY(db.open());
                QSqlQuery query(db);
                QVERIFY(query.exec("PRAGMA user_version") && query.next());
                QCOMPARE(query.value(0).toInt(), 99);
                QVERIFY(query.exec("SELECT value FROM settings WHERE key = 'temoin'") && query.next());
                QCOMPARE(query.value(0).toString(), QString("intact"));
                db.close();
            }
            QSqlDatabase::removeDatabase(name);
        }
    }

    void refusesFileThatIsNotADatabase()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("lyne-studio.sqlite"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(4096, 'z'));
        file.close();

        Library library;
        QVERIFY(!library.open(dir.path()));
        QVERIFY(!library.lastError().isEmpty());
    }

    void backupIsAConsistentCopy()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));
        Song song = sampleSong();
        QVERIFY(library.saveSong(song));

        const QString backupDir = dir.filePath("copie");
        QVERIFY(QDir().mkpath(backupDir));
        QVERIFY2(library.database().backupTo(backupDir + "/lyne-studio.sqlite"), qPrintable(library.database().lastError()));

        // La copie s'ouvre comme une bibliothèque à part entière.
        Library copy;
        QVERIFY2(copy.open(backupDir), qPrintable(copy.lastError()));
        QCOMPARE(copy.song(song.id).title, song.title);

        // Elle est indépendante de l'original.
        QVERIFY(library.deleteSong(song.id));
        QCOMPARE(copy.songs().size(), 1);
    }
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "tst_library.moc"
