// Test de décodage : un média n'est déclaré lisible qu'après décodage réel,
// et un fichier absent, vide ou corrompu est refusé sans faire tomber l'appli.

#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaPoster.h"
#include "media/MediaProbe.h"
#include "media/NativeMediaInspector.h"

#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

#ifndef LYNE_SAMPLES_DIR
#define LYNE_SAMPLES_DIR ""
#endif

using lyne::MediaEngine;
using lyne::MediaProbe;
using lyne::MediaProbeResult;

class MediaProbeTest : public QObject
{
    Q_OBJECT

private:
    static QString sample(const QString &name)
    {
        return QDir(QStringLiteral(LYNE_SAMPLES_DIR)).filePath(name);
    }

private slots:
    void backendDeclaresSomething()
    {
        const lyne::MediaCapabilities capabilities;
        QVERIFY2(!capabilities.containers().isEmpty(), "aucun conteneur déclaré par le backend multimédia");
        QVERIFY(!capabilities.videoCodecs().isEmpty());
    }

    void missingFileIsRefused()
    {
        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile("/chemin/inexistant/absent.mp4"));
        QVERIFY(!result.ok);
        QVERIFY2(result.error.contains("introuvable"), qPrintable(result.error));
    }

    void emptyFileIsRefused()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("vide.mp4"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile(file.fileName()));
        QVERIFY(!result.ok);
        QVERIFY2(result.error.contains("vide"), qPrintable(result.error));
    }

    void corruptFileIsRefusedWithoutCrash()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("corrompu.mp4"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QByteArray noise(64 * 1024, Qt::Uninitialized);
        for (qsizetype i = 0; i < noise.size(); ++i)
            noise[i] = char((i * 131 + 17) % 251);
        file.write(noise);
        file.close();

        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile(file.fileName()), 6000);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    void imageIsDecoded()
    {
        QTemporaryDir dir;
        QImage image(320, 180, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        const QString path = dir.filePath("image.png");
        QVERIFY(image.save(path));

        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile(path));
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.kind, QString("image"));
        QCOMPARE(result.resolution, QSize(320, 180));
    }

    void standardVideoIsDecoded()
    {
        const QString path = sample("lyne-mire-h264-aac.mp4");
        if (!QFile::exists(path))
            QSKIP("Échantillon absent : lancer tools/make-samples.sh");

        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile(path), 10000);
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.kind, QString("video"));
        QVERIFY(result.hasVideo);
        QVERIFY(result.hasAudio);
        QCOMPARE(result.resolution, QSize(1280, 720));
        QVERIFY(result.framesDecoded >= 1);
        QVERIFY(result.durationMs > 1000);
    }

    void audioOnlyFileIsDecoded()
    {
        const QString path = sample("lyne-la-440.m4a");
        if (!QFile::exists(path))
            QSKIP("Échantillon absent : lancer tools/make-samples.sh");

        const MediaProbeResult result = MediaProbe::probeBlocking(QUrl::fromLocalFile(path), 10000);
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.kind, QString("audio"));
        QVERIFY(!result.hasVideo);
    }

    void engineReportsMissingMediaAndKeepsRunning()
    {
        MediaEngine engine;
        engine.load(QUrl::fromLocalFile("/chemin/inexistant/absent.mp4"));
        QVERIFY(!engine.error().isEmpty());
        QVERIFY(!engine.isLoaded());
        QVERIFY(!engine.play());  // lecture refusée, pas de faux succès

        engine.unload();
        QVERIFY(engine.error().isEmpty());
    }

    void engineLoopsAVideoUntilToldOtherwise()
    {
        // Ce que fait un fond vidéo « en boucle » : arrivé à la fin, il repart du début sans s'arrêter.
        const QString path = sample("lyne-mire-h264-aac.mp4");
        if (!QFile::exists(path))
            QSKIP("Échantillon absent : lancer tools/make-samples.sh");

        MediaEngine engine;
        engine.setMuted(true);
        engine.setLooping(true);
        engine.load(QUrl::fromLocalFile(path));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        QVERIFY(engine.play());
        QTRY_VERIFY_WITH_TIMEOUT(engine.duration() > 0, 8000);
        const qint64 duration = engine.duration();
        engine.seek(qMax<qint64>(0, duration - 1200));
        QTRY_VERIFY_WITH_TIMEOUT(engine.position() > duration - 1100, 5000);
        // La fin est franchie : la lecture est repartie du début, toujours en cours, et les images continuent d'arriver.
        QTRY_VERIFY_WITH_TIMEOUT(engine.position() < duration / 2, 6000);
        QVERIFY(engine.isPlaying());
        const qint64 frames = engine.framesDelivered();
        QTRY_VERIFY_WITH_TIMEOUT(engine.framesDelivered() >= frames + 5, 5000);
        QVERIFY(engine.error().isEmpty());
    }

    void enginePlaysStandardVideo()
    {
        const QString path = sample("lyne-mire-h264-aac.mp4");
        if (!QFile::exists(path))
            QSKIP("Échantillon absent : lancer tools/make-samples.sh");

        MediaEngine engine;
        engine.setMuted(true);
        engine.load(QUrl::fromLocalFile(path));
        QTRY_VERIFY_WITH_TIMEOUT(engine.isLoaded(), 8000);
        QVERIFY(engine.error().isEmpty());
        QVERIFY(engine.play());
        QTRY_VERIFY_WITH_TIMEOUT(engine.framesDelivered() >= 5, 8000);
        engine.pause();
        QTRY_COMPARE(engine.stateName(), QString("paused"));
        engine.stop();
        QTRY_COMPARE(engine.stateName(), QString("stopped"));
    }

    // --- Vignettes des vidéos ------------------------------------------------------------

    void aVideoGivesARealPictureForItsThumbnails()
    {
        const QString video = sample("lyne-mire-h264-aac.mp4");
        if (!QFileInfo::exists(video))
            QSKIP("Fichier d'essai samples/media/lyne-mire-h264-aac.mp4 absent : non vérifié ici.");
        const QImage poster = lyne::native::posterFrame(video, 640);
        if (poster.isNull())
            QSKIP("Ce poste ne sait pas tirer une image d'une vidéo (pas d'extraction native) : non vérifié ici.");
        // Une vraie image de la mire : au bon format, pas plus large que demandé, et pas un cadre noir.
        QVERIFY(poster.width() > 100 && poster.width() <= 640);
        QVERIFY(qAbs(double(poster.width()) / poster.height() - 16.0 / 9.0) < 0.05);
        QSet<QRgb> colours;
        int bright = 0;
        for (int x = poster.width() / 16; x < poster.width(); x += poster.width() / 8) {
            const QColor pixel = poster.pixelColor(x, poster.height() / 4);
            colours.insert(qRgb(pixel.red() / 64, pixel.green() / 64, pixel.blue() / 64));
            bright += pixel.lightness() > 40 ? 1 : 0;
        }
        QVERIFY2(colours.size() >= 4, "les barres de couleur de la mire devraient être visibles");
        QVERIFY(bright >= 4);
    }

    void aThumbnailIsMadeOnceThenReusedUntilTheFileChanges()
    {
        const QString video = sample("lyne-mire-h264-aac.mp4");
        if (!QFileInfo::exists(video) || lyne::native::posterFrame(video, 64).isNull())
            QSKIP("Pas de vidéo d'essai ou pas d'extraction native sur ce poste : non vérifié ici.");
        QTemporaryDir dir;
        const QString copy = dir.filePath("vidéo d'essai.mp4");
        QVERIFY(QFile::copy(video, copy));
        const QString cache = dir.filePath("vignettes");

        const QString file = lyne::MediaPosterProvider::cacheFileFor(copy, cache);
        QVERIFY(!QFileInfo::exists(file));
        const QImage first = lyne::MediaPosterProvider::posterFor(copy, cache);
        QVERIFY(!first.isNull());
        QVERIFY(QFileInfo::exists(file));                              // rangée à côté de la bibliothèque
        const QDateTime made = QFileInfo(file).lastModified();
        const QImage again = lyne::MediaPosterProvider::posterFor(copy, cache);
        QCOMPARE(again.size(), first.size());
        QCOMPARE(QFileInfo(file).lastModified(), made);                // pas refaite
        QCOMPARE(QDir(cache).entryList(QDir::Files).size(), 1);

        // Le fichier change : une autre vignette, sous un autre nom.
        QFile changed(copy);
        QVERIFY(changed.open(QIODevice::Append));
        changed.write("x");
        changed.close();
        QVERIFY(lyne::MediaPosterProvider::cacheFileFor(copy, cache) != file);

        // L'adresse reçue de l'interface (file://, accents et espaces encodés) désigne bien le fichier.
        const QString id = QString::fromLatin1(QUrl::toPercentEncoding(QUrl::fromLocalFile(copy).toString()));
        QCOMPARE(lyne::MediaPosterProvider::pathFromId(id), copy);
    }

    void nothingIsInventedForAFileWithoutPicture()
    {
        QTemporaryDir dir;
        const QString cache = dir.filePath("vignettes");
        QVERIFY(lyne::MediaPosterProvider::posterFor(dir.filePath("absent.mp4"), cache).isNull());
        QFile fake(dir.filePath("faux.mp4"));
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write(QByteArray(4096, 'z'));
        fake.close();
        QVERIFY(lyne::MediaPosterProvider::posterFor(fake.fileName(), cache).isNull());
        QVERIFY(QDir(cache).entryList(QDir::Files).isEmpty());         // rien n'est rangé pour un fichier illisible
        if (QFileInfo::exists(sample("lyne-la-440.m4a")))
            QVERIFY(lyne::MediaPosterProvider::posterFor(sample("lyne-la-440.m4a"), cache).isNull());
    }
};

QTEST_MAIN(MediaProbeTest)
#include "tst_media_probe.moc"
