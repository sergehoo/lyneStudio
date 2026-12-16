// Passerelle vidéo de Lyne Broadcast (MediaMTX) : la configuration n'ouvre que le nécessaire ; de bout en bout, un
// téléphone simulé (ffmpeg du système, publieur WHIP en https, avec son accès) publie, et Lyne le relit en SRT ; sans le bon
// accès, rien ne passe.

#include "control/BroadcastGateway.h"
#include "media/SrtReceiver.h"

#include <QProcess>
#include <csignal>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QUdpSocket>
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
        QVERIFY(yaml.contains("srtAddress: 127.0.0.1:8890"));                 // relecture en boucle locale seulement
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
};

QTEST_GUILESS_MAIN(BroadcastGatewayTest)
#include "tst_broadcast_gateway.moc"
