// Passerelle vidéo de Lyne Broadcast (MediaMTX) : la configuration n'ouvre que le nécessaire ; de bout en bout, un
// téléphone simulé (ffmpeg du système, publieur WHIP en https, avec son accès) publie, et Lyne le relit en SRT ; sans le bon
// accès, rien ne passe.

#include "control/BroadcastGateway.h"
#include "media/SrtReceiver.h"

#include <QProcess>
#include <algorithm>
#include <QImage>
#include <QDateTime>
#include <csignal>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtTest>

using namespace lyne;

namespace {
int freeTcpPort()
{
    QTcpServer server;
    server.listen(QHostAddress::LocalHost, 0);
    return server.serverPort();
}
int freeUdpPort()
{
    QUdpSocket socket;
    socket.bind(QHostAddress::LocalHost, 0);
    return socket.localPort();
}
BroadcastHub::Phone phone(const QString &id, const QString &pass)
{
    BroadcastHub::Phone p;
    p.id = id;
    p.name = QStringLiteral("Caméra d'essai");
    p.publishUser = id;
    p.publishPass = pass;
    return p;
}
}

class BroadcastGatewayTest : public QObject
{
    Q_OBJECT

private slots:
    void theConfigurationOpensOnlyWhatIsNeeded()
    {
        BroadcastGateway gateway(QStringLiteral("/tmp"));
        gateway.setTls(QStringLiteral("/lib/cert.pem"), QStringLiteral("/lib/key.pem"));
        const QByteArray yaml = gateway.configuration({ phone("ph_a1", "secret-a"), phone("ph_b2", "secret-b") });
        for (const char *off : { "rtsp: false", "rtmp: false", "hls: false", "moq: false", "api: false", "metrics: false", "pprof: false", "playback: false" })
            QVERIFY2(yaml.contains(off), off);
        QVERIFY(yaml.contains("srtAddress: 127.0.0.1:8890\nsrtMinLatency: 40ms"));                 // relecture en boucle locale seulement
        QVERIFY(yaml.contains("webrtcAddress: :8889"));
        QVERIFY(yaml.contains("webrtcEncryption: true\nwebrtcServerKey: \"/lib/key.pem\"\nwebrtcServerCert: \"/lib/cert.pem\""));
        QVERIFY(yaml.contains("- user: \"ph_a1\"\n    pass: \"secret-a\""));   // un accès par téléphone…
        QVERIFY(yaml.contains("      - action: publish\n        path: \"ph_a1\""));   // …limité à son chemin
        QVERIFY(yaml.contains("ips: [\"127.0.0.1\", \"::1\"]\n    permissions:\n      - action: read"));
        QVERIFY(yaml.contains("paths:\n  \"ph_a1\": {}\n  \"ph_b2\": {}\n"));
        QVERIFY(!yaml.contains("all_others"));                                 // pas de chemin ouvert à tous
        QCOMPARE(gateway.ingestFor("ph_a1", "10.20.1.46").value("whip_url").toString(), QString("https://10.20.1.46:8889/ph_a1/whip"));
        QCOMPARE(gateway.readUrl("ph_a1"), QString("srt://127.0.0.1:8890?streamid=read:ph_a1"));
    }

    void aSimulatedPhonePublishesAndLyneReadsIt()
    {
        BroadcastGateway gateway { QString() };
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
        if (!gateway.isAvailable() || !SrtReceiver::available() || ffmpeg.isEmpty())
            QSKIP("MediaMTX (tools/fetch-mediamtx.sh), la réception SRT ou la commande ffmpeg manquent.");
        QTemporaryDir work;
        BroadcastGateway real(work.path());
        // Sans clé, la passerelle refuse de démarrer en clair.
        QVERIFY(!real.apply({ phone("ph_test", "acces-du-telephone-2f9a") }));
        QVERIFY(!real.isRunning());
        // Une clé d'essai, comme celle que crée Lyne Broadcast.
        const QString certificate = work.filePath(QStringLiteral("cert.pem"));
        const QString privateKey = work.filePath(QStringLiteral("key.pem"));
        QProcess openssl;
        openssl.start(QStandardPaths::findExecutable(QStringLiteral("openssl"), { QStringLiteral("/usr/bin") }),
                      { "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=Lyne essai", "-keyout", privateKey, "-out", certificate });
        QVERIFY(openssl.waitForFinished(30000) && openssl.exitCode() == 0);
        real.setTls(certificate, privateKey);
        BroadcastGateway::Ports ports;
        ports.webrtc = freeTcpPort();
        ports.iceUdp = freeUdpPort();
        ports.srt = freeUdpPort();
        real.setPorts(ports);
        QVERIFY2(real.apply({ phone("ph_test", "acces-du-telephone-2f9a") }), qPrintable(real.errorText()));
        QVERIFY(real.isRunning());
        QTest::qWait(800);   // MediaMTX ouvre ses ports

        // Ce qui est réellement ouvert, quelle que soit la version de MediaMTX (un service nouveau, comme MoQ en v1.22,
        // serait pris ici) : le WHIP en TCP, l'ICE en UDP, et la relecture SRT sur 127.0.0.1 seulement.
        QProcess lsof;
        lsof.start(QStringLiteral("/usr/sbin/lsof"), { "-nP", "-a", "-p", QString::number(real.processId()), "-i" });
        QVERIFY(lsof.waitForFinished(10000));
        QStringList opened;
        for (const QString &line : QString::fromUtf8(lsof.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts).mid(1)) {
            const QStringList fields = line.simplified().split(QLatin1Char(' '));
            if (fields.size() >= 9)
                opened << fields.at(7) + QLatin1Char(' ') + fields.at(8) + (fields.size() > 9 ? QLatin1Char(' ') + fields.at(9) : QString());
        }
        opened.removeDuplicates();
        const QStringList expected { QStringLiteral("TCP *:%1 (LISTEN)").arg(ports.webrtc), QStringLiteral("UDP *:%1").arg(ports.iceUdp),
                                     QStringLiteral("UDP 127.0.0.1:%1").arg(ports.srt) };
        QStringList unexpected;
        for (const QString &entry : std::as_const(opened)) {
            if (!expected.contains(entry))
                unexpected << entry;
        }
        QVERIFY2(unexpected.isEmpty(), qPrintable(QStringLiteral("ports ouverts en plus : ") + unexpected.join(QStringLiteral(" | "))));

        // Lyne relit le chemin du téléphone en SRT (mode « caller ») : en attente tant qu'il ne publie pas.
        const QUrl read(real.readUrl("ph_test"));
        SrtReceiver::Settings settings;
        settings.port = read.port();
        settings.latencyMs = 120;
        settings.host = read.host();
        settings.streamId = QStringLiteral("read:ph_test");
        QVideoSink sink;
        int frames = 0;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&] { ++frames; });
        SrtReceiver receiver(settings, &sink);
        receiver.start();
        QTest::qWait(1500);
        QCOMPARE(frames, 0);
        QCOMPARE(receiver.stateName(), QString("waiting"));

        // Un téléphone sans le bon accès : refusé, rien ne passe.
        const QString whip = QStringLiteral("https://127.0.0.1:%1/ph_test/whip").arg(ports.webrtc);
        const auto publish = [&](QProcess &process, const QString &token) {
            process.start(ffmpeg, { "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30",
                                    "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "baseline", "-bf", "0",
                                    "-g", "30", "-pix_fmt", "yuv420p", "-f", "whip", "-authorization", token, whip });
        };
        QProcess intruder;
        publish(intruder, QStringLiteral("ph_test:pas-le-bon"));
        QVERIFY(intruder.waitForFinished(15000));
        QVERIFY(intruder.exitCode() != 0);
        QCOMPARE(frames, 0);

        // Le téléphone avec son accès : Lyne reçoit ses images.
        QProcess phoneProcess;
        publish(phoneProcess, QStringLiteral("ph_test:acces-du-telephone-2f9a"));
        QVERIFY2(QTest::qWaitFor([&] { return frames > 30; }, 20000),
                 qPrintable(receiver.stateLabel() + " | " + QString::fromUtf8(phoneProcess.readAllStandardError()).right(300)));
        QCOMPARE(receiver.stateName(), QString("live"));
        qInfo().noquote() << "téléphone simulé relu par Lyne, décodage" << receiver.decoder();
        phoneProcess.kill();
        phoneProcess.waitForFinished(3000);
        receiver.stop();

        // Un deuxième téléphone appairé pendant que la passerelle tourne : elle relit sa configuration, sans redémarrer.
        QVERIFY(real.apply({ phone("ph_test", "acces-du-telephone-2f9a"), phone("ph_deux", "second-acces-71c0") }));
        QVERIFY(real.isRunning());
        QTest::qWait(1500);
        settings.streamId = QStringLiteral("read:ph_deux");
        int secondFrames = 0;
        QVideoSink secondSink;
        connect(&secondSink, &QVideoSink::videoFrameChanged, this, [&] { ++secondFrames; });
        SrtReceiver second(settings, &secondSink);
        second.start();
        QProcess secondPhone;
        secondPhone.start(ffmpeg, { "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30",
                                    "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "baseline", "-bf", "0",
                                    "-g", "30", "-pix_fmt", "yuv420p", "-f", "whip", "-authorization", "ph_deux:second-acces-71c0",
                                    QStringLiteral("https://127.0.0.1:%1/ph_deux/whip").arg(ports.webrtc) });
        QVERIFY2(QTest::qWaitFor([&] { return secondFrames > 30; }, 20000),
                 qPrintable(second.stateLabel() + " | " + QString::fromUtf8(secondPhone.readAllStandardError()).right(300)));
        secondPhone.kill();
        secondPhone.waitForFinished(3000);
        second.stop();

        real.stop();
        QVERIFY(!QFile::exists(work.filePath(QStringLiteral("mediamtx.pid"))));   // arrêt normal : rien ne reste

        // Lyne arrêtée brutalement : sa passerelle reste (détachée) et garde ses ports. La suivante la retrouve par son
        // fichier de processus et l'arrête avant de démarrer.
        qint64 leftover = 0;
        QVERIFY(QProcess::startDetached(BroadcastGateway::defaultBinary(), { work.filePath(QStringLiteral("mediamtx.yml")) }, work.path(), &leftover));
        QVERIFY(leftover > 0);
        {
            QFile pidFile(work.filePath(QStringLiteral("mediamtx.pid")));
            QVERIFY(pidFile.open(QIODevice::WriteOnly));
            pidFile.write(QByteArray::number(leftover));
        }
        QTest::qWait(800);
        QCOMPARE(::kill(pid_t(leftover), 0), 0);   // elle tourne, ports pris
        BroadcastGateway next(work.path());
        next.setPorts(ports);
        next.setTls(certificate, privateKey);
        QVERIFY2(next.apply({ phone("ph_test", "acces-du-telephone-2f9a") }), qPrintable(next.errorText()));
        QVERIFY2(QTest::qWaitFor([&] { return ::kill(pid_t(leftover), 0) != 0; }, 5000), "l'ancienne passerelle tourne encore");
        QTest::qWait(1000);
        QVERIFY2(next.isRunning(), qPrintable(next.errorText()));   // la nouvelle a pu prendre les ports
        next.stop();

        QVERIFY(!real.isRunning());
    }

    // Retard mesuré de la partie régie : l'envoyeur écrit son heure (en millisecondes, 16 bits) dans chaque image, en
    // 16 bandes noires ou blanches ; Lyne la relit sur chaque image reçue et la compare à la sienne. Comprend le codeur
    // de l'envoyeur, WebRTC, la passerelle, SRT, le décodage et la file d'affichage ; pas la caméra ni le Wi-Fi du
    // téléphone.
    void theRegieDelayIsMeasured()
    {
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
        BroadcastGateway probe { QString() };
        if (!probe.isAvailable() || !SrtReceiver::available() || ffmpeg.isEmpty())
            QSKIP("MediaMTX, la réception SRT ou la commande ffmpeg manquent.");
        QTemporaryDir work;
        const QString certificate = work.filePath(QStringLiteral("cert.pem"));
        const QString privateKey = work.filePath(QStringLiteral("key.pem"));
        QProcess openssl;
        openssl.start(QStandardPaths::findExecutable(QStringLiteral("openssl"), { QStringLiteral("/usr/bin") }),
                      { "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=Lyne essai", "-keyout", privateKey, "-out", certificate });
        QVERIFY(openssl.waitForFinished(30000) && openssl.exitCode() == 0);
        BroadcastGateway gateway(work.path());
        BroadcastGateway::Ports ports;
        ports.webrtc = freeTcpPort();
        ports.iceUdp = freeUdpPort();
        ports.srt = freeUdpPort();
        gateway.setPorts(ports);
        gateway.setTls(certificate, privateKey);
        QVERIFY(gateway.apply({ phone("ph_mesure", "acces-de-mesure-55aa") }));
        QTest::qWait(800);

        SrtReceiver::Settings settings;
        settings.port = ports.srt;
        settings.latencyMs = BroadcastGateway::kReadLatencyMs;   // comme la régie pour un téléphone Lyne Broadcast
        settings.host = QStringLiteral("127.0.0.1");
        settings.streamId = QStringLiteral("read:ph_mesure");
        QVideoSink sink;
        QList<qint64> delays;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&](const QVideoFrame &frame) {
            const QImage image = frame.toImage();
            if (image.isNull())
                return;
            qint64 stamp = 0;
            for (int bit = 0; bit < 16; ++bit) {
                const int x = int((bit + 0.5) * image.width() / 16.0);
                if (qGray(image.pixel(x, image.height() / 2)) > 128)
                    stamp |= qint64(1) << bit;
            }
            const qint64 now = QDateTime::currentMSecsSinceEpoch() % 65536;
            delays << (now - stamp + 65536) % 65536;
        });
        SrtReceiver receiver(settings, &sink);
        receiver.start();

        QStringList bars;
        for (int bit = 0; bit < 16; ++bit)
            bars << QStringLiteral("drawbox=x=%1:y=0:w=40:h=360:color=white:t=fill:enable='gte(mod(floor(t*1000),%2),%3)'")
                        .arg(bit * 40).arg(qint64(2) << bit).arg(qint64(1) << bit);
        const QString filter = QStringLiteral("setpts=RTCTIME/(TB*1000000),") + bars.join(QLatin1Char(',')) + QStringLiteral(",setpts=PTS-STARTPTS");
        QProcess publisher;
        publisher.start(ffmpeg, { "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "color=c=black:s=640x360:r=30",
                                  "-vf", filter, "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "baseline",
                                  "-bf", "0", "-g", "30", "-b:v", "1500k", "-pix_fmt", "yuv420p", "-f", "whip", "-authorization",
                                  "ph_mesure:acces-de-mesure-55aa", QStringLiteral("https://127.0.0.1:%1/ph_mesure/whip").arg(ports.webrtc) });
        QVERIFY2(QTest::qWaitFor([&] { return delays.size() > 30; }, 20000),
                 qPrintable(receiver.stateLabel() + " | " + QString::fromUtf8(publisher.readAllStandardError()).right(300)));
        delays.clear();
        QTest::qWait(6000);   // régime établi
        QList<qint64> measured = delays;
        publisher.kill();
        publisher.waitForFinished(3000);
        receiver.stop();
        gateway.stop();
        QVERIFY(measured.size() > 100);
        std::sort(measured.begin(), measured.end());
        const qint64 median = measured.at(measured.size() / 2);
        const qint64 high = measured.at(measured.size() * 95 / 100);
        qInfo().noquote() << "retard de la partie régie :" << median << "ms (médiane)," << high << "ms (95 %) sur" << measured.size() << "images";
        QVERIFY2(median < 1000, qPrintable(QString::number(median)));
    }
};

QTEST_GUILESS_MAIN(BroadcastGatewayTest)
#include "tst_broadcast_gateway.moc"
