// Serveur de contrôle local : jumelage, refus, commandes, révocation.

#include "control/LocalControlServer.h"
#include "presentation/LiveState.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QWebSocket>
#include <QtTest>

using lyne::LiveState;
using lyne::LocalControlServer;

namespace {

// Petit client de test : garde tous les messages reçus et sait attendre la
// réponse à une requête (en ignorant les diffusions d'état).
class Client
{
public:
    explicit Client(const QString &url, const QString &origin = {})
        : m_socket(origin)
    {
        QObject::connect(&m_socket, &QWebSocket::textMessageReceived, &m_socket, [this](const QString &text) {
            m_messages.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        m_socket.open(QUrl(url));
    }

    bool waitHello()
    {
        return QTest::qWaitFor([this] { return !m_messages.isEmpty(); }, 3000)
            && m_messages.constFirst().value("type").toString() == "hello";
    }

    QJsonObject request(const QJsonObject &message)
    {
        const qsizetype from = m_messages.size();
        m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
        QJsonObject reply;
        // Sans réponse dans le délai, `reply` reste vide et les assertions échouent.
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = from; i < m_messages.size(); ++i) {
                if (m_messages.at(i).value("type").toString() != "state") {
                    reply = m_messages.at(i);
                    return true;
                }
            }
            return false;
        }, 3000);
        return reply;
    }

    QJsonObject pair(const QString &code, const QString &name = "Test")
    {
        return request({ { "type", "pair" }, { "code", code }, { "name", name } });
    }

    QJsonObject command(const QString &name, const QJsonObject &args = {})
    {
        return request({ { "type", "command" }, { "id", QString::number(++m_nextId) }, { "name", name }, { "args", args } });
    }

    int stateBroadcasts() const
    {
        int count = 0;
        for (const QJsonObject &message : m_messages) {
            if (message.value("type").toString() == "state")
                ++count;
        }
        return count;
    }

    bool waitClosed() { return QTest::qWaitFor([this] { return m_socket.state() == QAbstractSocket::UnconnectedState; }, 3000); }
    bool isOpen() const { return m_socket.state() == QAbstractSocket::ConnectedState; }

private:
    QWebSocket m_socket;
    QList<QJsonObject> m_messages;
    int m_nextId = 0;
};

QString errorCode(const QJsonObject &reply)
{
    return reply.value("error").toObject().value("code").toString();
}

QString wrongCodeFor(const QString &code)
{
    return code == "000000" ? QStringLiteral("111111") : QStringLiteral("000000");
}

} // namespace

class ControlServerTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_live = new LiveState(this);
        m_server = new LocalControlServer(m_live, this);
        QVERIFY(m_server->start(0, false));
        QVERIFY(m_server->port() > 0);
    }

    void cleanup()
    {
        delete m_server;
        delete m_live;
    }

    void listensOnLoopbackByDefault()
    {
        QVERIFY(m_server->isListening());
        QVERIFY(!m_server->isLanEnabled());
        QVERIFY(m_server->address().startsWith("ws://127.0.0.1:"));
        QCOMPARE(m_server->pairingCode().size(), 6);
        QVERIFY(m_server->pairingSecondsLeft() > 100);
    }

    void greetsNewConnections()
    {
        Client client(m_server->address());
        QVERIFY(client.waitHello());
    }

    void refusesCommandsBeforePairing()
    {
        Client client(m_server->address());
        QVERIFY(client.waitHello());
        const QJsonObject reply = client.command("slide.next");
        QCOMPARE(reply.value("ok").toBool(true), false);
        QCOMPARE(errorCode(reply), QString("not_paired"));
        QCOMPARE(m_live->slideIndex(), 0);  // rien n'a bougé
    }

    void refusesWrongCodeThenClosesAfterRepeatedFailures()
    {
        Client client(m_server->address());
        QVERIFY(client.waitHello());
        const QString wrong = wrongCodeFor(m_server->pairingCode());
        for (int i = 0; i < LocalControlServer::kMaxPairingFailuresPerSocket; ++i)
            QCOMPARE(errorCode(client.pair(wrong)), QString("pairing_failed"));
        QVERIFY(client.waitClosed());
        QCOMPARE(m_server->sessionCount(), 0);
    }

    void pairsWithValidCodeWhichIsSingleUse()
    {
        const QString code = m_server->pairingCode();
        Client first(m_server->address());
        QVERIFY(first.waitHello());
        const QJsonObject paired = first.pair(code, "Tablette régie");
        QCOMPARE(paired.value("type").toString(), QString("paired"));
        QVERIFY(paired.value("token").toString().size() >= 32);
        QCOMPARE(paired.value("state").toObject().value("slideIndex").toInt(), 0);
        QCOMPARE(m_server->sessionCount(), 1);

        // Le code a été renouvelé : l'ancien ne vaut plus rien.
        QVERIFY(m_server->pairingCode() != code);
        Client second(m_server->address());
        QVERIFY(second.waitHello());
        QCOMPARE(errorCode(second.pair(code)), QString("pairing_failed"));
        QCOMPARE(m_server->sessionCount(), 1);
    }

    void executesCommandsAndBroadcastsState()
    {
        Client remote(m_server->address());
        Client observer(m_server->address());
        QVERIFY(remote.waitHello());
        QVERIFY(observer.waitHello());
        QCOMPARE(remote.pair(m_server->pairingCode()).value("type").toString(), QString("paired"));
        QCOMPARE(observer.pair(m_server->pairingCode()).value("type").toString(), QString("paired"));

        const QJsonObject next = remote.command("slide.next");
        QVERIFY(next.value("ok").toBool());
        QCOMPARE(next.value("state").toObject().value("slideIndex").toInt(), 1);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_VERIFY(observer.stateBroadcasts() >= 1);  // l'autre télécommande est resynchronisée

        QVERIFY(remote.command("output.black", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isBlack());
        QVERIFY(remote.command("output.black").value("ok").toBool());  // sans argument : bascule
        QVERIFY(!m_live->isBlack());

        QVERIFY(remote.command("output.safety", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isSafety());

        QVERIFY(remote.command("slide.goto", { { "index", 2 } }).value("ok").toBool());
        QCOMPARE(m_live->slideIndex(), 2);
        QVERIFY(!m_server->lastCommand().isEmpty());
    }

    void reportsRefusalsInsteadOfFakeSuccess()
    {
        Client remote(m_server->address());
        QVERIFY(remote.waitHello());
        remote.pair(m_server->pairingCode());

        QJsonObject reply = remote.command("slide.previous");
        QCOMPARE(reply.value("ok").toBool(true), false);
        QCOMPARE(errorCode(reply), QString("at_start"));

        m_live->goTo(m_live->slideCount() - 1);
        reply = remote.command("slide.next");
        QCOMPARE(reply.value("ok").toBool(true), false);
        QCOMPARE(errorCode(reply), QString("at_end"));

        QCOMPARE(errorCode(remote.command("slide.goto", { { "index", 99 } })), QString("out_of_range"));
        QCOMPARE(errorCode(remote.command("slide.goto")), QString("bad_arguments"));
        QCOMPARE(errorCode(remote.command("stream.start")), QString("unknown_command"));
        QCOMPARE(m_live->slideIndex(), m_live->slideCount() - 1);
    }

    void reconnectsWithTokenUntilRevoked()
    {
        QString token;
        {
            Client first(m_server->address());
            QVERIFY(first.waitHello());
            token = first.pair(m_server->pairingCode(), "Téléphone").value("token").toString();
            QVERIFY(!token.isEmpty());
        }
        QTRY_COMPARE(m_server->sessionCount(), 0);  // la première connexion est fermée

        Client again(m_server->address());
        QVERIFY(again.waitHello());
        const QJsonObject auth = again.request({ { "type", "auth" }, { "token", token } });
        QCOMPARE(auth.value("type").toString(), QString("authenticated"));
        QVERIFY(again.command("slide.next").value("ok").toBool());

        m_server->revokeAll();
        QVERIFY(again.waitClosed());

        Client afterRevoke(m_server->address());
        QVERIFY(afterRevoke.waitHello());
        QCOMPARE(errorCode(afterRevoke.request({ { "type", "auth" }, { "token", token } })), QString("auth_failed"));
    }

    void locksPairingAfterTooManyFailures()
    {
        const QString wrong = wrongCodeFor(m_server->pairingCode());
        // Dix échecs répartis sur plusieurs connexions (4 par connexion pour
        // rester sous la limite par connexion).
        Client a(m_server->address()), b(m_server->address()), c(m_server->address());
        QVERIFY(a.waitHello() && b.waitHello() && c.waitHello());
        for (int i = 0; i < 4; ++i)
            a.pair(wrong);
        for (int i = 0; i < 4; ++i)
            b.pair(wrong);
        c.pair(wrong);
        c.pair(wrong);

        QVERIFY(m_server->pairingCode().isEmpty());  // jumelage suspendu
        Client d(m_server->address());
        QVERIFY(d.waitHello());
        QCOMPARE(errorCode(d.pair("123456")), QString("pairing_locked"));
    }

    void refusesForeignBrowserOrigins()
    {
        Client foreign(m_server->address(), "https://site-inconnu.example");
        QVERIFY(foreign.waitClosed() || !foreign.isOpen());
        QCOMPARE(m_server->sessionCount(), 0);

        Client local(m_server->address(), "http://localhost:5173");
        QVERIFY(local.waitHello());
    }

    void ignoresMalformedMessages()
    {
        Client client(m_server->address());
        QVERIFY(client.waitHello());
        QCOMPARE(errorCode(client.request({ { "type", "danse" } })), QString("unknown_type"));
        QVERIFY(client.isOpen());
        QVERIFY(m_server->isListening());
    }

    void stoppingRevokesEverything()
    {
        Client remote(m_server->address());
        QVERIFY(remote.waitHello());
        remote.pair(m_server->pairingCode());
        QCOMPARE(m_server->sessionCount(), 1);

        m_server->stop();
        QVERIFY(remote.waitClosed());
        QVERIFY(!m_server->isListening());
        QCOMPARE(m_server->sessionCount(), 0);
        QVERIFY(m_server->pairingCode().isEmpty());
    }

private:
    LiveState *m_live = nullptr;
    LocalControlServer *m_server = nullptr;
};

QTEST_GUILESS_MAIN(ControlServerTest)
#include "tst_control_server.moc"
