// Test de décodage : un média n'est déclaré lisible qu'après décodage réel,
// et un fichier absent, vide ou corrompu est refusé sans faire tomber l'appli.

#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaProbe.h"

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
};

QTEST_MAIN(MediaProbeTest)
#include "tst_media_probe.moc"
