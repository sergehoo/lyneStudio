// Lyne Broadcast côté régie : un téléphone simulé (client WSS qui vérifie l'empreinte de la clé comme l'application)
// s'appaire par le QR, se reconnecte avec son jeton, envoie sa télémétrie, reçoit le tally et les ordres.

#include "control/BroadcastHub.h"
#include "core/QrCode.h"
#include "data/Library.h"

#include <QJsonDocument>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QWebSocket>
#include <QSignalSpy>
#include <QtTest>

using namespace lyne;

namespace {

class Phone : public QObject
{
public:
    QWebSocket socket;
    QList<QJsonObject> received;

    Phone()
    {
        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.setPeerVerifyMode(QSslSocket::VerifyNone);   // l'application épingle l'empreinte au lieu d'une autorité
        socket.setSslConfiguration(ssl);
        connect(&socket, &QWebSocket::textMessageReceived, this,
                [this](const QString &text) { received.append(QJsonDocument::fromJson(text.toUtf8()).object()); });
    }
    bool open(int port, const QString &path = QStringLiteral("/broadcast"))
    {
        socket.open(QUrl(QStringLiteral("wss://127.0.0.1:%1%2").arg(port).arg(path)));
        return QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::ConnectedState; }, 5000);
    }
    QByteArray peerFingerprint() const { return socket.sslConfiguration().peerCertificate().digest(QCryptographicHash::Sha256); }
    void send(const QJsonObject &message) { socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact))); }
    QJsonObject next(const QString &type, int timeout = 5000)
    {
        QJsonObject found;
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = 0; i < received.size(); ++i) {
                if (received.at(i).value(QStringLiteral("type")).toString() == type) {
                    found = received.takeAt(i);
                    return true;
                }
            }
            return false;
        }, timeout);
        return found;
    }
    bool closed(int timeout = 5000) { return QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, timeout); }
};

QJsonObject pairMessage(const QString &token)
{
    return { { "type", "pair" }, { "v", 1 }, { "pairing_token", token },
             { "device", QJsonObject { { "name", "iPhone" }, { "model", "iPhone15,2" }, { "os", "iOS 26.2" } } } };
}

} // namespace

class BroadcastHubTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    Library m_library;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QVERIFY(m_library.open(m_dir.path()));
    }

    void aPhonePairsOnceReconnectsAndIsControlled()
    {
        QDateTime clock = QDateTime::currentDateTimeUtc();
        BroadcastHub hub(&m_library);
        hub.setClock([&] { return clock; });
        QVERIFY2(hub.start(0, true), qPrintable(hub.errorText()));

        // Le QR : court (il tient dans le générateur de la régie), avec l'adresse, le jeton et l'empreinte de la clé.
        const QVariantMap made = hub.createInvite(QStringLiteral("Caméra 3"));
        QVERIFY(made.value("ok").toBool());
        const QString link = made.value("link").toString();
        QVERIFY2(link.toUtf8().size() <= QrCode::kMaxBytes, qPrintable(link));
        QVERIFY(QrCode::encode(link).isValid());
        const QUrlQuery query(QUrl(link).query());
        QVERIFY(link.startsWith("lynebroadcast://pair?"));
        QVERIFY(query.queryItemValue("h").endsWith(QStringLiteral(":%1").arg(hub.port())));
        const QString token = query.queryItemValue("t");
        QCOMPARE(QByteArray::fromBase64(query.queryItemValue("f").toLatin1(), QByteArray::Base64UrlEncoding), hub.fingerprint());
        QCOMPARE(hub.invite().value("slotLabel").toString(), QString("Caméra 3"));

        // Appairage : la clé présentée est bien celle du QR ; la régie donne le profil et les accès.
        Phone phone;
        QVERIFY(phone.open(hub.port()));
        QCOMPARE(phone.peerFingerprint(), hub.fingerprint());
        phone.send(pairMessage(token));
        const QJsonObject paired = phone.next("paired");
        QCOMPARE(paired.value("name").toString(), QString("Caméra 3"));
        const QString phoneId = paired.value("phone_id").toString();
        const QString controlToken = paired.value("control_token").toString();
        QVERIFY(phoneId.startsWith("ph_") && controlToken.size() >= 40);
        QVERIFY(paired.value("ingest_auth").toString().startsWith("Bearer " + phoneId + ":"));
        QCOMPARE(paired.value("ingest").toObject().value("protocol").toString(), QString("whip"));
        QCOMPARE(paired.value("video_profile").toObject().value("codec").toString(), QString("H264"));
        QVERIFY(hub.invite().isEmpty());                                        // le QR ne sert qu'une fois
        QCOMPARE(hub.phones().size(), 1);
        QVERIFY(hub.phones().first().toMap().value("connected").toBool());
        QCOMPARE(hub.phones().first().toMap().value("model").toString(), QString("iPhone15,2"));

        // Le même QR, une deuxième fois : refusé, la raison est dite.
        Phone intruder;
        QVERIFY(intruder.open(hub.port()));
        intruder.send(pairMessage(token));
        const QJsonObject refused = intruder.next("refused");
        QCOMPARE(refused.value("code").toInt(), 401);
        QVERIFY(refused.value("reason").toString().contains("expiré ou a déjà servi"));
        QVERIFY(intruder.closed());

        // Un QR expiré (10 minutes) : refusé.
        const QString late = QUrlQuery(QUrl(hub.createInvite("Caméra 4").value("link").toString()).query()).queryItemValue("t");
        clock = clock.addSecs(BroadcastHub::kInviteSeconds + 1);
        Phone tooLate;
        QVERIFY(tooLate.open(hub.port()));
        tooLate.send(pairMessage(late));
        QCOMPARE(tooLate.next("refused").value("code").toInt(), 401);

        // Télémétrie reçue, tally envoyé quand il change, ordres.
        phone.send({ { "type", "telemetry" }, { "state", "live" }, { "bitrate_kbps", 4210 }, { "fps", 29.8 }, { "battery", 77 }, { "thermal", "fair" } });
        QVERIFY(QTest::qWaitFor([&] { return hub.phones().first().toMap().value("battery").toInt() == 77; }, 3000));
        QCOMPARE(hub.phones().first().toMap().value("state").toString(), QString("live"));
        QString onAir = QStringLiteral("program");
        hub.setTallySource([&](const QString &source) { return source == BroadcastHub::sourceIdOf(phoneId) ? onAir : QStringLiteral("off"); });
        hub.refreshTally();
        QCOMPARE(phone.next("tally").value("state").toString(), QString("program"));
        hub.refreshTally();                                                     // inchangé : rien n'est renvoyé
        QVERIFY(phone.next("tally", 400).isEmpty());
        onAir = QStringLiteral("preview");
        hub.refreshTally();
        QCOMPARE(phone.next("tally").value("state").toString(), QString("preview"));
        QVERIFY(hub.sendCommand(phoneId, "stop"));
        QCOMPARE(phone.next("command").value("action").toString(), QString("stop"));
        QVERIFY(!hub.sendCommand(phoneId, "formater"));

        // Reconnexion avec son jeton (après coupure) ; un faux jeton est refusé ; une autre adresse est refusée.
        phone.socket.close();
        QVERIFY(phone.closed());
        Phone back;
        QVERIFY(back.open(hub.port()));
        back.send({ { "type", "hello" }, { "phone_id", phoneId }, { "control_token", controlToken } });
        const QJsonObject welcome = back.next("welcome");
        QCOMPARE(welcome.value("name").toString(), QString("Caméra 3"));
        QVERIFY(welcome.value("ingest_auth").toString().startsWith("Bearer "));
        QCOMPARE(back.next("tally").value("state").toString(), QString("preview"));   // l'état d'antenne tout de suite
        Phone forger;
        QVERIFY(forger.open(hub.port()));
        forger.send({ { "type", "hello" }, { "phone_id", phoneId }, { "control_token", "faux" } });
        QCOMPARE(forger.next("refused").value("code").toInt(), 401);
        Phone wrongPath;
        QVERIFY(wrongPath.open(hub.port(), "/ailleurs") ? wrongPath.closed() : true);

        // La régie redémarre : le téléphone est toujours appairé ; retiré, il ne l'est plus.
        hub.stop();
        BroadcastHub again(&m_library);
        QVERIFY(again.start(0, true));
        QCOMPARE(again.fingerprint(), hub.fingerprint());                       // même clé : le téléphone la reconnaît
        Phone restarted;
        QVERIFY(restarted.open(again.port()));
        restarted.send({ { "type", "hello" }, { "phone_id", phoneId }, { "control_token", controlToken } });
        QVERIFY(!restarted.next("welcome").isEmpty());
        QVERIFY(again.removePhone(phoneId));
        QVERIFY(restarted.closed());
        Phone removed;
        QVERIFY(removed.open(again.port()));
        removed.send({ { "type", "hello" }, { "phone_id", phoneId }, { "control_token", controlToken } });
        QVERIFY(removed.next("refused").value("reason").toString().contains("n'est plus appairé"));
    }

    // Un téléphone qui sait envoyer en SRT (Lyne Broadcast sur Android) reçoit une adresse SRT directe, son port et son
    // mot de passe (jamais en clair) ; le suivant un autre port ; tout est gardé d'une ouverture à l'autre.
    void aSrtPhoneGetsItsOwnPortAndPassphrase()
    {
        BroadcastHub hub(&m_library);
        QVERIFY2(hub.start(0, true), qPrintable(hub.errorText()));
        const auto pairSrt = [&](const QString &label) {
            const QString link = hub.createInvite(label).value("link").toString();
            const QString token = QUrlQuery(QUrl(link).query()).queryItemValue("t");
            auto *phone = new Phone;
            phone->setParent(this);
            if (!phone->open(hub.port()))
                return QJsonObject {};
            QJsonObject message = pairMessage(token);
            message.insert("capabilities", QJsonObject { { "protocols", QJsonArray { "srt", "whip" } } });
            phone->send(message);
            return phone->next("paired");
        };
        const QJsonObject first = pairSrt(QStringLiteral("Samsung"));
        const QJsonObject ingest = first.value("ingest").toObject();
        QCOMPARE(ingest.value("protocol").toString(), QString("srt"));
        QVERIFY2(ingest.value("srt_url").toString().endsWith(":9100"), qPrintable(ingest.value("srt_url").toString()));
        QVERIFY(ingest.value("passphrase").toString().size() >= 10 && ingest.value("passphrase").toString().size() <= 79);
        QCOMPARE(ingest.value("latency_ms").toInt(), BroadcastHub::kSrtLatencyMs);
        QVERIFY(!first.contains("ingest_auth"));   // pas d'accès à la passerelle : il n'y passe pas
        const QJsonObject second = pairSrt(QStringLiteral("Samsung 2"));
        QVERIFY(second.value("ingest").toObject().value("srt_url").toString().endsWith(":9101"));
        QVERIFY(second.value("ingest").toObject().value("passphrase") != ingest.value("passphrase"));
        hub.stop();
        BroadcastHub again(&m_library);
        bool kept = false;
        for (const BroadcastHub::Phone &phone : again.pairedPhones())
            kept = kept || (phone.transport == "srt" && phone.srtPort == 9100 && phone.srtPassphrase == ingest.value("passphrase").toString());
        QVERIFY(kept);
    }

    // Le diagnostic d'un téléphone appairé arrive au journal de la régie : sur une ligne, 300 caractères, 30 par minute.
    void aPhonesDiagnosticsReachTheJournalWithinLimits()
    {
        BroadcastHub hub(&m_library);
        QVERIFY2(hub.start(0, true), qPrintable(hub.errorText()));
        const QString token = QUrlQuery(QUrl(hub.createInvite(QStringLiteral("Diag")).value("link").toString()).query()).queryItemValue("t");
        Phone phone;
        QVERIFY(phone.open(hub.port()));
        phone.send(pairMessage(token));
        QVERIFY(!phone.next("paired").isEmpty());
        QSignalSpy logged(&hub, &BroadcastHub::phoneLogged);
        phone.send({ { "type", "log" }, { "message", QString("aperçu impossible :\nsurface absente ") + QString(400, QChar('x')) } });
        QTRY_COMPARE(logged.size(), 1);
        QCOMPARE(logged.first().at(0).toString(), QString("Diag"));
        const QString text = logged.first().at(1).toString();
        QVERIFY(!text.contains('\n') && text.size() == 300 && text.startsWith("aperçu impossible : surface absente"));
        for (int i = 0; i < 40; ++i)
            phone.send({ { "type", "log" }, { "message", QString("étape %1").arg(i) } });
        QTest::qWait(800);
        QCOMPARE(logged.size(), 30);   // le reste de la minute est ignoré
        hub.stop();
    }
};

QTEST_GUILESS_MAIN(BroadcastHubTest)
#include "tst_broadcast_hub.moc"
