// Réception SRT de bout en bout, sur la machine elle-même : un téléphone simulé (la commande ffmpeg du système,
// outil externe, mire encodée en H.264, SRT chiffré) appelle Lyne, qui écoute. Images reçues, coupure franche
// (image figée puis perdue, écoute rouverte), reprise, mauvais mot de passe, port déjà pris.

#include "media/SourcePool.h"
#include "media/SrtReceiver.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QNetworkDatagram>
#include <QRandomGenerator>
#include <QProcess>
#include <QStandardPaths>
#include <QUdpSocket>
#include <QVideoSink>
#include <QTemporaryDir>
#include <QFile>
#include <QtTest>

extern "C" {
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
}

using namespace lyne;

namespace {
const QString kPassphrase = QStringLiteral("essai-lyne-srt-2026");

int freePort()
{
    QUdpSocket socket;
    socket.bind(QHostAddress::LocalHost, 0);
    return socket.localPort();
}
}


// Un Wi-Fi qui perd des paquets : relais UDP entre le téléphone et Lyne, qui en jette une part, dans les deux sens.
class LossyRelay : public QObject
{
public:
    LossyRelay(int target, double loss)
        : m_target(target)
        , m_loss(loss)
    {
        m_front.bind(QHostAddress::LocalHost, 0);
        m_back.bind(QHostAddress::LocalHost, 0);
        connect(&m_front, &QUdpSocket::readyRead, this, [this] {
            while (m_front.hasPendingDatagrams()) {
                const QNetworkDatagram datagram = m_front.receiveDatagram();
                m_caller = datagram.senderAddress();
                m_callerPort = datagram.senderPort();
                if (!drop())
                    m_back.writeDatagram(datagram.data(), QHostAddress::LocalHost, quint16(m_target));
            }
        });
        connect(&m_back, &QUdpSocket::readyRead, this, [this] {
            while (m_back.hasPendingDatagrams()) {
                const QNetworkDatagram datagram = m_back.receiveDatagram();
                if (m_callerPort && !drop())
                    m_front.writeDatagram(datagram.data(), m_caller, m_callerPort);
            }
        });
    }
    int port() const { return m_front.localPort(); }
    int dropped = 0;
    int passed = 0;

private:
    bool drop()
    {
        const bool lost = QRandomGenerator::global()->generateDouble() < m_loss;
        ++(lost ? dropped : passed);
        return lost;
    }
    QUdpSocket m_front;
    QUdpSocket m_back;
    int m_target;
    double m_loss;
    QHostAddress m_caller;
    quint16 m_callerPort = 0;
};

class SrtReceiverTest : public QObject
{
    Q_OBJECT

    QString m_ffmpeg;
    QString m_relay;
    QProcess m_encoder;
    int m_udpPort = 0;

    // Le téléphone simulé : l'encodeur (ffmpeg du système) envoie la mire en MPEG-TS sur UDP, sur la machine ; le
    // relais de libsrt (srt-live-transmit) l'appelle en SRT chiffré. Couper le téléphone, c'est arrêter le relais.
    void startEncoder()
    {
        m_udpPort = freePort();
        m_encoder.setProgram(m_ffmpeg);
        m_encoder.setArguments({ "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30",
                                 "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-g", "15", "-pix_fmt", "yuv420p",
                                 "-f", "mpegts", QStringLiteral("udp://127.0.0.1:%1?pkt_size=1316").arg(m_udpPort) });
        m_encoder.start();
        QVERIFY(m_encoder.waitForStarted(3000));
    }

    void startPhone(QProcess &relay, int port, const QString &passphrase)
    {
        relay.setProgram(m_relay);
        relay.setArguments({ QStringLiteral("udp://:%1").arg(m_udpPort),
                             QStringLiteral("srt://127.0.0.1:%1?mode=caller&latency=120&pbkeylen=16&passphrase=%2").arg(port).arg(passphrase) });
        relay.start();
        QVERIFY(relay.waitForStarted(3000));
    }

private slots:
    void initTestCase()
    {
        if (!SrtReceiver::available())
            QSKIP("Réception SRT absente de cette construction (tools/build-media-deps.sh).");
        m_ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
        m_relay = QStringLiteral(LYNE_SRT_TOOLS "/srt-live-transmit");
        if (m_ffmpeg.isEmpty() || !QFileInfo::exists(m_relay))
            QSKIP("Pas de quoi simuler un téléphone (ffmpeg du système, srt-live-transmit de tools/build-media-deps.sh).");
        startEncoder();
    }

    void aPhoneIsReceivedCutThenRecovered()
    {
        const int port = freePort();
        QVideoSink sink;
        int frames = 0;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&] { ++frames; });
        SrtReceiver receiver({ port, 120, kPassphrase }, &sink);
        receiver.start();
        QTRY_COMPARE_WITH_TIMEOUT(receiver.stateName(), QString("waiting"), 3000);

        QProcess phone;
        QElapsedTimer timer;
        timer.start();
        startPhone(phone, port, kPassphrase);
        QVERIFY2(QTest::qWaitFor([&] { return frames > 30; }, 12000),
                 qPrintable(receiver.stateLabel() + QStringLiteral(" | téléphone : ") + QString::fromUtf8(phone.readAllStandardError()).right(400)
                            + QStringLiteral(" | fini=%1").arg(phone.state() == QProcess::NotRunning)));
        const qint64 firstSecond = timer.elapsed();
        QCOMPARE(receiver.stateName(), QString("live"));
        QVERIFY(receiver.visible());
        QVERIFY(!receiver.decoder().isEmpty());
        qInfo().noquote() << "30 images reçues en" << firstSecond << "ms, décodage" << receiver.decoder();

        // Coupure franche : image figée, puis perdue (plus montrée) ; l'écoute se rouvre.
        phone.kill();
        phone.waitForFinished(3000);
        QVERIFY(QTest::qWaitFor([&] { return receiver.stateName() == QLatin1String("stalled") || receiver.stateName() == QLatin1String("lost")
                                         || receiver.stateName() == QLatin1String("reconnecting"); }, 3000));
        QVERIFY(QTest::qWaitFor([&] { return !receiver.visible(); }, 5000));
        QVERIFY2(QTest::qWaitFor([&] { return receiver.stateName() == QLatin1String("waiting"); }, 15000), qPrintable(receiver.stateLabel()));

        // Le téléphone revient : en direct de nouveau.
        const int before = frames;
        timer.restart();
        QProcess again;
        startPhone(again, port, kPassphrase);
        QVERIFY2(QTest::qWaitFor([&] { return frames > before + 30; }, 15000), qPrintable(receiver.stateLabel()));
        QCOMPARE(receiver.stateName(), QString("live"));
        qInfo().noquote() << "repris en" << timer.elapsed() << "ms";
        again.kill();
        again.waitForFinished(3000);
        QVERIFY(QTest::qWaitFor([&] { return receiver.stateName() == QLatin1String("waiting"); }, 15000));

        // Mauvais mot de passe : aucune image ne passe.
        const int locked = frames;
        QProcess intruder;
        startPhone(intruder, port, QStringLiteral("pas-le-bon-mot-de-passe"));
        QTest::qWait(4000);
        QCOMPARE(frames, locked);
        QVERIFY(receiver.stateName() != QLatin1String("live"));
        intruder.kill();
        intruder.waitForFinished(3000);

        receiver.stop();
        QCOMPARE(receiver.stateName(), QString("stopped"));
    }

    void cleanupTestCase()
    {
        m_encoder.kill();
        m_encoder.waitForFinished(3000);
    }

    // 3 % des paquets perdus dans chaque sens : SRT les redemande dans sa marge de latence, le flux continue.
    void aLossyWifiStillDeliversTheStream()
    {
        const int port = freePort();
        QVideoSink sink;
        int frames = 0;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&] { ++frames; });
        SrtReceiver receiver({ port, 300, kPassphrase }, &sink);   // marge plus haute, comme sur un Wi-Fi chargé
        receiver.start();
        QTRY_COMPARE_WITH_TIMEOUT(receiver.stateName(), QString("waiting"), 3000);
        LossyRelay wifi(port, 0.03);
        QProcess phone;
        startPhone(phone, wifi.port(), kPassphrase);
        QVERIFY2(QTest::qWaitFor([&] { return frames > 30; }, 15000), qPrintable(receiver.stateLabel()));
        const int start = frames;
        QTest::qWait(4000);
        const int received = frames - start;
        qInfo().noquote() << "3 % de paquets perdus :" << received << "images en 4 s ;" << wifi.dropped << "paquets jetés sur" << wifi.dropped + wifi.passed;
        // Ce qui est établi : le flux continue (l'image bouge encore) et la réception reste « en direct » ; pas la pleine
        // cadence. Mesuré sur ce poste, 3 % de pertes au hasard donnent de 23 à 120 images en 4 s selon les passages. Le
        // relais qui perd les paquets tourne sur le fil de l'essai, celui qui compte les images : il peut lui-même
        // retarder le flux. Question ouverte, à mesurer sur un vrai Wi-Fi avant toute promesse de cadence.
        QVERIFY2(received > 0, qPrintable(QString::number(received)));
        QVERIFY(wifi.dropped > 0);
        QCOMPARE(receiver.stateName(), QString("live"));
        phone.kill();
        phone.waitForFinished(3000);
        receiver.stop();
    }

    void aTakenPortIsSaidPlainly()
    {
        QUdpSocket holder;
        QVERIFY(holder.bind(QHostAddress::Any, 0));
        QVideoSink sink;
        SrtReceiver receiver({ holder.localPort(), 120, QString() }, &sink);
        receiver.start();
        QVERIFY2(QTest::qWaitFor([&] { return receiver.stateLabel().contains(QLatin1String("port")); }, 6000), qPrintable(receiver.stateLabel()));
        receiver.stop();
    }

    // Un téléphone Lyne Broadcast en SRT direct, par le pool des sources (comme la régie) : avec son mot de passe, ses
    // images arrivent ; avec un autre, rien ne passe.
    void aLyneBroadcastPhoneThroughThePool()
    {
        const int port = freePort();
        SourcePool pool;
        pool.setBroadcastSources({ { QStringLiteral("lb-ph_essai"), QStringLiteral("Samsung"), QStringLiteral("srt://0.0.0.0:%1").arg(port), kPassphrase } });
        const QUrl source(QStringLiteral("srtc:lb-ph_essai"));
        QCOMPARE(pool.sourceFor(QStringLiteral("lb-ph_essai")), source.toString());
        QVideoSink sink;
        int frames = 0;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&] { ++frames; });
        pool.attach(source, &sink);
        QTRY_COMPARE_WITH_TIMEOUT(pool.stateOf(source).value(QStringLiteral("state")).toString(), QString("waiting"), 3000);

        QProcess intruder;
        startPhone(intruder, port, QStringLiteral("pas-le-bon-mot-de-passe"));
        QTest::qWait(3000);
        QCOMPARE(frames, 0);
        intruder.kill();
        intruder.waitForFinished(3000);

        QProcess phone;
        startPhone(phone, port, kPassphrase);
        QVERIFY2(QTest::qWaitFor([&] { return frames > 30; }, 15000), qPrintable(pool.stateOf(source).value(QStringLiteral("label")).toString()));
        QCOMPARE(pool.deliveringOf(source), 1);
        phone.kill();
        phone.waitForFinished(3000);
        pool.detach(source, &sink);
        pool.setBroadcastSources({});
    }

    // Un téléphone qui se connecte avant que son codeur ait produit une image (Lyne Broadcast sur Android, essai réel du
    // 16 décembre 2026) : la liaison tient, les images arrivent quand elles viennent. L'envoyeur est un appelant SRT
    // (FFmpeg) qui se relie tout de suite, se tait 1,5 s, puis envoie — srt-live-transmit, lui, attend d'avoir des données.
    void aPhoneThatConnectsBeforeItsFirstImageIsKept()
    {
        QTemporaryDir work;
        const QString clip = work.filePath(QStringLiteral("mire.ts"));
        QProcess make;
        make.start(m_ffmpeg, { "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30", "-t", "4",
                               "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-g", "15", "-pix_fmt", "yuv420p",
                               "-f", "mpegts", clip });
        QVERIFY(make.waitForFinished(30000) && make.exitCode() == 0);
        QFile ts(clip);
        QVERIFY(ts.open(QIODevice::ReadOnly));
        const QByteArray data = ts.readAll();

        const int port = freePort();
        QVideoSink sink;
        int frames = 0;
        connect(&sink, &QVideoSink::videoFrameChanged, this, [&] { ++frames; });
        SrtReceiver receiver({ port, 200, kPassphrase }, &sink);
        receiver.start();
        QTRY_COMPARE_WITH_TIMEOUT(receiver.stateName(), QString("waiting"), 3000);

        AVIOContext *phone = nullptr;
        AVDictionary *options = nullptr;
        av_dict_set(&options, "passphrase", kPassphrase.toUtf8().constData(), 0);
        av_dict_set(&options, "pbkeylen", "16", 0);
        av_dict_set_int(&options, "latency", 200000, 0);
        const QByteArray url = QStringLiteral("srt://127.0.0.1:%1?mode=caller").arg(port).toUtf8();
        bool connected = false;
        for (int attempt = 0; attempt < 20 && !connected; ++attempt) {   // l'écoute de Lyne se rouvre chaque seconde
            AVDictionary *copy = nullptr;
            av_dict_copy(&copy, options, 0);
            connected = avio_open2(&phone, url.constData(), AVIO_FLAG_WRITE, nullptr, &copy) >= 0;
            av_dict_free(&copy);
            if (!connected)
                QTest::qWait(150);
        }
        av_dict_free(&options);
        QVERIFY(connected);
        QTest::qWait(1500);   // relié, mais pas encore d'image
        bool broken = false;
        for (qsizetype offset = 0; offset < data.size() && !broken; offset += 1316) {
            avio_write(phone, reinterpret_cast<const unsigned char *>(data.constData() + offset), int(qMin<qsizetype>(1316, data.size() - offset)));
            avio_flush(phone);
            broken = phone->error < 0;
            QTest::qWait(8);
        }
        QVERIFY2(!broken, "la liaison a été coupée par la régie");
        QVERIFY2(QTest::qWaitFor([&] { return frames > 30; }, 8000), qPrintable(receiver.stateLabel()));
        avio_closep(&phone);
        receiver.stop();
    }
};

QTEST_GUILESS_MAIN(SrtReceiverTest)
#include "tst_srt_receiver.moc"
