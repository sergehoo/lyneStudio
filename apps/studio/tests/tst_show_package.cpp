// Archives ZIP et paquets .lyne-show : aller-retour, intégrité, refus des
// archives dangereuses ou endommagées, import sans écrasement.

#include "content/BuiltinThemes.h"
#include "content/SlideBuilder.h"
#include "core/ZipStore.h"
#include "data/Library.h"
#include "data/ShowPackage.h"

#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

void writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray pseudoRandom(int size, int seed)
{
    QByteArray bytes(size, Qt::Uninitialized);
    quint32 state = quint32(seed) * 2654435761u + 1;
    for (int i = 0; i < size; ++i) {
        state = state * 1664525u + 1013904223u;
        bytes[i] = char(state >> 24);
    }
    return bytes;
}

} // namespace

class ShowPackageTest : public QObject
{
    Q_OBJECT

private slots:
    // --- ZIP ------------------------------------------------------------------

    void crcMatchesKnownValues()
    {
        QCOMPARE(crc32(QByteArray()), quint32(0));
        QCOMPARE(crc32("123456789"), quint32(0xCBF43926));  // valeur de référence du CRC-32
        // Calcul par morceaux identique au calcul d'un seul bloc.
        const QByteArray data = pseudoRandom(100000, 7);
        QCOMPARE(crc32(data.mid(40000), crc32(data.left(40000))), crc32(data));
    }

    void archiveRoundTripsNamesAndContent()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("essai.zip");
        const QByteArray large = pseudoRandom(3 * 1024 * 1024 + 123, 42);  // plusieurs blocs de copie
        writeFile(dir.filePath("gros.bin"), large);

        ZipWriter writer;
        QVERIFY(writer.open(path));
        QVERIFY(writer.addData("manifest.json", "{\"a\":1}"));
        QVERIFY(writer.addData("vide.txt", QByteArray()));
        QVERIFY(writer.addData(QString::fromUtf8("médias/été à l'église.txt"), "accents"));
        QVERIFY(writer.addFile("media/gros.bin", dir.filePath("gros.bin")));
        QVERIFY2(writer.close(), qPrintable(writer.errorString()));

        ZipReader reader;
        QVERIFY2(reader.open(path), qPrintable(reader.errorString()));
        QCOMPARE(reader.names(), (QStringList { "manifest.json", "vide.txt", QString::fromUtf8("médias/été à l'église.txt"),
                                                "media/gros.bin" }));
        QCOMPARE(reader.data("manifest.json"), QByteArray("{\"a\":1}"));
        QCOMPARE(reader.data("vide.txt"), QByteArray());
        QCOMPARE(reader.data(QString::fromUtf8("médias/été à l'église.txt")), QByteArray("accents"));
        QCOMPARE(reader.size("media/gros.bin"), qint64(large.size()));
        QVERIFY(reader.data("media/gros.bin", 1024).isEmpty());  // limite mémoire respectée
        QVERIFY(reader.data("absent").isEmpty());

        const QString extracted = dir.filePath("extrait.bin");
        QVERIFY2(reader.extract("media/gros.bin", extracted), qPrintable(reader.errorString()));
        QCOMPARE(readFile(extracted), large);
        QVERIFY(!reader.extract("media/gros.bin", extracted));  // rien n'est écrasé
    }

    void archiveIsReadableByStandardTools()
    {
        const QString unzip = QStandardPaths::findExecutable("unzip");
        if (unzip.isEmpty())
            QSKIP("outil unzip absent de ce poste");

        QTemporaryDir dir;
        const QString path = dir.filePath("standard.zip");
        ZipWriter writer;
        QVERIFY(writer.open(path));
        QVERIFY(writer.addData("service.json", pseudoRandom(5000, 1)));
        QVERIFY(writer.addData("media/clip.bin", pseudoRandom(70000, 2)));
        QVERIFY(writer.close());

        // « unzip -t » relit chaque entrée et vérifie sa somme de contrôle.
        QProcess process;
        process.start(unzip, { "-t", path });
        QVERIFY(process.waitForFinished(20000));
        const QString output = QString::fromUtf8(process.readAllStandardOutput() + process.readAllStandardError());
        QVERIFY2(process.exitCode() == 0, qPrintable(output));
        QVERIFY2(output.contains("No errors detected"), qPrintable(output));
    }

    void damagedArchivesAreRejected()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("bon.zip");
        ZipWriter writer;
        QVERIFY(writer.open(path));
        QVERIFY(writer.addData("a.txt", QByteArray(2000, 'a')));
        QVERIFY(writer.close());
        QByteArray bytes = readFile(path);

        // Un octet du contenu modifié : la somme de contrôle le détecte.
        QByteArray corrupted = bytes;
        corrupted[100] = 'b';
        writeFile(dir.filePath("corrompu.zip"), corrupted);
        ZipReader reader;
        QVERIFY(reader.open(dir.filePath("corrompu.zip")));
        QVERIFY(reader.data("a.txt").isEmpty());
        QVERIFY(reader.errorString().contains("endommagé"));
        QVERIFY(!reader.extract("a.txt", dir.filePath("sortie.txt")));
        QVERIFY(!QFile::exists(dir.filePath("sortie.txt")));  // pas de fichier corrompu laissé derrière

        // Archive tronquée, fichier quelconque, fichier vide.
        writeFile(dir.filePath("tronque.zip"), bytes.left(bytes.size() / 2));
        QVERIFY(!reader.open(dir.filePath("tronque.zip")));
        writeFile(dir.filePath("texte.zip"), "ceci n'est pas une archive");
        QVERIFY(!reader.open(dir.filePath("texte.zip")));
        writeFile(dir.filePath("vide.zip"), QByteArray());
        QVERIFY(!reader.open(dir.filePath("vide.zip")));
        QVERIFY(!reader.open(dir.filePath("absent.zip")));
    }

    void unsafeEntryNamesAreRefused()
    {
        QVERIFY(ZipReader::isSafeName("media/clip.mp4"));
        QVERIFY(ZipReader::isSafeName("manifest.json"));
        for (const QString &name : { "../evasion.txt", "media/../../etc/passwd", "/absolu.txt", "C:\\windows.txt",
                                     "dossier//double", "a/./b", "", "c:relatif" })
            QVERIFY2(!ZipReader::isSafeName(name), qPrintable(name));

        QTemporaryDir dir;
        ZipWriter writer;
        QVERIFY(writer.open(dir.filePath("x.zip")));
        QVERIFY(!writer.addData("../evasion.txt", "x"));
        writer.abort();
        QVERIFY(!QFile::exists(dir.filePath("x.zip")));  // l'abandon ne laisse pas d'archive partielle
    }

    // --- Paquets .lyne-show --------------------------------------------------------

    void aThemeImageTravelsWithItsTheme()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("photo.png"), pseudoRandom(20000, 21));
        Library source;
        QVERIFY(source.open(dir.filePath("poste-a")));
        MediaAsset photo;
        photo.name = "Photo du thème";
        photo.kind = "image";
        photo.path = dir.filePath("photo.png");
        QVERIFY(source.saveMedia(photo));
        Theme custom;
        custom.name = "Thème photo";
        custom.style = source.theme(themes::kNight).style;
        custom.style.insert("layers", QJsonArray { QJsonObject { { "id", "fond" }, { "type", "image" }, { "mediaId", photo.id }, { "fit", "cover" } } });
        QVERIFY(source.saveTheme(custom));
        Service service;
        service.name = "Culte au thème photo";
        service.themeId = custom.id;
        service.items = { SlideBuilder::announcementItem("Annonce", "Texte") };   // l'image n'est utilisée que par le thème
        QVERIFY(source.saveService(service));

        const ShowPackage::ExportResult exported = ShowPackage::exportShow(source, service, dir.filePath("photo.lyne-show"));
        QVERIFY2(exported.ok, qPrintable(exported.error));
        QCOMPARE(exported.mediaCount, 1);
        Library target;
        QVERIFY(target.open(dir.filePath("poste-b")));
        const ShowPackage::ImportResult imported = ShowPackage::importShow(target, dir.filePath("photo.lyne-show"));
        QVERIFY2(imported.ok, qPrintable(imported.error));
        QCOMPARE(imported.mediaAdded, 1);
        QVERIFY(target.mediaAsset(photo.id).exists());
        QCOMPARE(target.theme(custom.id).style.value("layers").toArray().at(0).toObject().value("mediaId").toString(), photo.id);
    }

    void showTravelsBetweenTwoLibraries()
    {
        QTemporaryDir dir;
        const QByteArray imageBytes = pseudoRandom(30000, 11);
        const QByteArray videoBytes = pseudoRandom(250000, 12);
        writeFile(dir.filePath("fond.png"), imageBytes);
        writeFile(dir.filePath("clip été.mp4"), videoBytes);

        Library source;
        QVERIFY(source.open(dir.filePath("poste-a")));

        MediaAsset image;
        image.name = "Fond d'accueil";
        image.kind = "image";
        image.path = dir.filePath("fond.png");
        image.width = 1920;
        image.height = 1080;
        image.provenance = { "photo de l'équipe", "usage interne", "owned" };
        QVERIFY(source.saveMedia(image));
        MediaAsset video;
        video.name = "Clip d'été";
        video.kind = "video";
        video.path = dir.filePath("clip été.mp4");
        video.durationMs = 12000;
        video.videoCodec = "H.264 (avc1)";
        QVERIFY(source.saveMedia(video));
        MediaAsset gone;
        gone.name = "Fichier disparu";
        gone.kind = "image";
        gone.path = dir.filePath("absent.png");
        QVERIFY(source.saveMedia(gone));

        Theme custom;
        custom.name = "Thème de l'église";
        custom.style = source.theme(themes::kNight).style;
        QVERIFY(source.saveTheme(custom));

        Service service;
        service.name = "Culte à emporter";
        service.date = QDate(2026, 12, 20);
        service.themeId = custom.id;
        service.status = "live";
        service.items = { SlideBuilder::sectionItem("Accueil"), SlideBuilder::mediaItem(image), SlideBuilder::mediaItem(video),
                          SlideBuilder::mediaItem(gone), SlideBuilder::announcementItem("Annonce", "Texte") };
        QVERIFY(source.saveService(service));

        const QString package = dir.filePath("culte.lyne-show");
        const ShowPackage::ExportResult exported = ShowPackage::exportShow(source, service, package);
        QVERIFY2(exported.ok, qPrintable(exported.error));
        QCOMPARE(exported.mediaCount, 2);
        QCOMPARE(exported.warnings.size(), 1);  // le fichier disparu est signalé, pas inventé
        QVERIFY(exported.warnings.constFirst().contains("Fichier disparu"));
        QCOMPARE(exported.bytes, QFileInfo(package).size());

        // Contenu du paquet : uniquement ce qui est attendu, rien de secret.
        ZipReader reader;
        QVERIFY(reader.open(package));
        QStringList names = reader.names();
        names.sort();
        QCOMPARE(names.size(), 5);
        QVERIFY(names.contains("manifest.json") && names.contains("service.json") && names.contains("themes.json"));
        QCOMPARE(names.filter("media/").size(), 2);
        const QJsonObject manifest = QJsonDocument::fromJson(reader.data("manifest.json")).object();
        QCOMPARE(manifest.value("format").toString(), QString("lyne-show"));
        QCOMPARE(manifest.value("version").toInt(), ShowPackage::kFormatVersion);
        QCOMPARE(manifest.value("media").toArray().size(), 2);
        const QByteArray everything = reader.data("manifest.json") + reader.data("service.json") + reader.data("themes.json");
        for (const char *forbidden : { "password", "token", "streamKey", "secret" })
            QVERIFY2(!everything.contains(forbidden), forbidden);

        // --- Import sur un autre poste --------------------------------------------------
        Library target;
        QVERIFY(target.open(dir.filePath("poste-b")));
        const ShowPackage::ImportResult imported = ShowPackage::importShow(target, package);
        QVERIFY2(imported.ok, qPrintable(imported.error));
        QCOMPARE(imported.mediaAdded, 2);
        QCOMPARE(imported.mediaReused, 0);
        QCOMPARE(imported.themesAdded, 1);
        QCOMPARE(imported.serviceId, service.id);

        const Service arrived = target.service(service.id);
        QCOMPARE(arrived.name, QString("Culte à emporter"));
        QCOMPARE(arrived.status, QString("preparation"));  // un service importé n'arrive pas « en direct »
        Service expected = service;
        expected.status = "preparation";
        QCOMPARE(arrived.toJson(), expected.toJson());  // ordre, diapositives, identifiants
        QCOMPARE(target.theme(custom.id).name, QString("Thème de l'église"));

        // Les médias sont copiés dans la bibliothèque du poste, à l'identique.
        const MediaAsset arrivedVideo = target.mediaAsset(video.id);
        QVERIFY(arrivedVideo.managed && arrivedVideo.exists());
        QVERIFY(arrivedVideo.path.startsWith(target.mediaDirectory()));
        QCOMPARE(readFile(arrivedVideo.path), videoBytes);
        QCOMPARE(arrivedVideo.videoCodec, QString("H.264 (avc1)"));
        QCOMPARE(arrivedVideo.durationMs, qint64(12000));
        const MediaAsset arrivedImage = target.mediaAsset(image.id);
        QCOMPARE(readFile(arrivedImage.path), imageBytes);
        QCOMPARE(arrivedImage.provenance.rightsStatus, QString("owned"));  // les droits déclarés voyagent avec le média
        QVERIFY(target.mediaAsset(gone.id).id.isEmpty());

        // --- Second import : rien n'est écrasé -----------------------------------------------
        Service edited = arrived;
        edited.notes = "Modifié sur le poste B";
        QVERIFY(target.saveService(edited));
        const ShowPackage::ImportResult again = ShowPackage::importShow(target, package);
        QVERIFY(again.ok);
        QCOMPARE(again.mediaAdded, 0);
        QCOMPARE(again.mediaReused, 2);
        QVERIFY(again.serviceId != service.id);
        QVERIFY(again.serviceName.contains("importé"));
        QCOMPARE(again.warnings.size(), 1);
        QCOMPARE(target.services().size(), 2);
        QCOMPARE(target.service(service.id).notes, QString("Modifié sur le poste B"));  // la version locale est intacte
        QCOMPARE(QDir(target.mediaDirectory()).entryList(QDir::Files).size(), 2);
    }

    void invalidPackagesAreRefusedCleanly()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));

        QVERIFY(!ShowPackage::importShow(library, dir.filePath("absent.lyne-show")).ok);

        writeFile(dir.filePath("texte.lyne-show"), "pas une archive");
        QVERIFY(!ShowPackage::importShow(library, dir.filePath("texte.lyne-show")).ok);

        // Archive valide mais qui n'est pas un paquet Lyne.
        ZipWriter other;
        QVERIFY(other.open(dir.filePath("autre.lyne-show")));
        QVERIFY(other.addData("lisez-moi.txt", "bonjour"));
        QVERIFY(other.close());
        QVERIFY(ShowPackage::importShow(library, dir.filePath("autre.lyne-show")).error.contains("lyne-show"));

        // Version de format inconnue.
        ZipWriter future;
        QVERIFY(future.open(dir.filePath("futur.lyne-show")));
        QVERIFY(future.addData("manifest.json", "{\"format\":\"lyne-show\",\"version\":99}"));
        QVERIFY(future.addData("service.json", "{\"name\":\"x\"}"));
        QVERIFY(future.close());
        QVERIFY(ShowPackage::importShow(library, dir.filePath("futur.lyne-show")).error.contains("version 99"));

        // Manifeste qui tente d'écrire hors du dossier des médias.
        ZipWriter evil;
        QVERIFY(evil.open(dir.filePath("piege.lyne-show")));
        QVERIFY(evil.addData("manifest.json",
                             "{\"format\":\"lyne-show\",\"version\":1,\"media\":[{\"id\":\"m\",\"name\":\"piège\","
                             "\"path\":\"../../evasion.txt\"}]}"));
        QVERIFY(evil.addData("service.json", "{\"name\":\"Piège\"}"));
        QVERIFY(evil.close());
        const ShowPackage::ImportResult trapped = ShowPackage::importShow(library, dir.filePath("piege.lyne-show"));
        QVERIFY(!trapped.ok);
        QVERIFY(trapped.error.contains("invalide"));

        // Média dont le contenu ne correspond pas à la somme annoncée.
        ZipWriter mismatch;
        QVERIFY(mismatch.open(dir.filePath("faux.lyne-show")));
        QVERIFY(mismatch.addData("manifest.json",
                                 "{\"format\":\"lyne-show\",\"version\":1,\"media\":[{\"id\":\"m1\",\"name\":\"clip\","
                                 "\"kind\":\"video\",\"path\":\"media/m1.mp4\",\"fileName\":\"clip.mp4\",\"sha256\":\"00ff\"}]}"));
        QVERIFY(mismatch.addData("service.json", "{\"name\":\"Faux\"}"));
        QVERIFY(mismatch.addData("media/m1.mp4", "contenu"));
        QVERIFY(mismatch.close());
        const ShowPackage::ImportResult wrong = ShowPackage::importShow(library, dir.filePath("faux.lyne-show"));
        QVERIFY(!wrong.ok);
        QVERIFY(wrong.error.contains("somme de contrôle"));

        // Aucun de ces refus n'a laissé de trace dans la bibliothèque.
        QCOMPARE(library.services().size(), 0);
        QCOMPARE(library.media().size(), 0);
        QCOMPARE(QDir(library.mediaDirectory()).entryList(QDir::Files).size(), 0);
        QVERIFY(!QFile::exists(dir.filePath("evasion.txt")));
    }

    void exportRefusesAnEmptyServiceAndUnwritableTarget()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        QVERIFY(!ShowPackage::exportShow(library, Service(), dir.filePath("vide.lyne-show")).ok);

        Service service;
        service.name = "Service";
        QVERIFY(library.saveService(service));
        const ShowPackage::ExportResult result =
            ShowPackage::exportShow(library, service, dir.filePath("dossier-absent/x.lyne-show"));
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ShowPackageTest)
#include "tst_show_package.moc"
