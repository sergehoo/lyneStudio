// Serveur de contrôle local : jumelage, confirmation sur le poste, rôles,
// refus, commandes, révocation.

#include "content/SlideBuilder.h"
#include "control/LocalControlServer.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QtTest>

using namespace lyne;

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

    // Premier message d'un type donné reçu à partir d'une position.
    QJsonObject waitFor(const QString &type, qsizetype from = 0)
    {
        QJsonObject found;
        (void)QTest::qWaitFor([&] {
            for (qsizetype i = from; i < m_messages.size(); ++i) {
                if (m_messages.at(i).value("type").toString() == type) {
                    found = m_messages.at(i);
                    return true;
                }
            }
            return false;
        }, 4000);
        return found;
    }

    qsizetype messageCount() const { return m_messages.size(); }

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
        // Un vrai service de trois diapositives dans une bibliothèque temporaire.
        m_dir = new QTemporaryDir;
        m_library = new Library(this);
        QVERIFY(m_library->open(m_dir->path()));
        m_document = new ServiceDocument(m_library, this);
        m_live = new LiveSession(m_document, m_library, this);
        QVERIFY(m_document->create("Service de test"));
        ServiceItem item = SlideBuilder::freeItem("Annonces");
        item.slides = { SlideBuilder::textSlide("Un", "Un"), SlideBuilder::textSlide("Deux", "Deux"),
                        SlideBuilder::textSlide("Trois", "Trois") };
        QVERIFY(m_document->addItem(item) == 0);
        QVERIFY(m_live->start());

        m_server = new LocalControlServer(m_live, this);
        QVERIFY(m_server->start(0, false));
        QVERIFY(m_server->port() > 0);
    }

    void cleanup()
    {
        QCoreApplication::processEvents();
        delete m_server;
        delete m_live;
        delete m_document;
        delete m_library;
        delete m_dir;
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
        QCOMPARE(m_live->liveSlide(), 0);  // rien n'a bougé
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
        const QJsonObject paired = pairAs(first, "operator", "Tablette régie");
        QCOMPARE(paired.value("type").toString(), QString("paired"));
        QCOMPARE(paired.value("role").toString(), QString("operator"));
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

    void pairingWaitsForApprovalOnTheStation()
    {
        QSignalSpy requested(m_server, &LocalControlServer::approvalRequested);
        Client phone(m_server->address());
        QVERIFY(phone.waitHello());

        // Le bon code ne suffit pas : l'appareil attend la décision de l'opérateur.
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.pair(m_server->pairingCode(), "Téléphone de Marc").value("type").toString(), QString("pairing_pending"));
        QCOMPARE(m_server->sessionCount(), 0);
        QCOMPARE(requested.count(), 1);
        const QVariantList pending = m_server->pendingRequests();
        QCOMPARE(pending.size(), 1);
        QCOMPARE(pending.constFirst().toMap().value("name").toString(), QString("Téléphone de Marc"));
        const QString sessionId = pending.constFirst().toMap().value("sessionId").toString();
        QCOMPARE(requested.constFirst().at(0).toString(), sessionId);

        // En attente, aucune commande ne passe.
        QCOMPARE(errorCode(phone.command("slide.next")), QString("not_paired"));
        QCOMPARE(m_live->liveSlide(), 0);

        QVERIFY(!m_server->approve(sessionId, "administrateur"));  // rôle inconnu : rien n'est accordé
        QVERIFY(!m_server->approve("session-inconnue", "operator"));
        QCOMPARE(m_server->sessionCount(), 0);

        QVERIFY(m_server->approve(sessionId, "assistant"));
        const QJsonObject paired = phone.waitFor("paired", from);
        QCOMPARE(paired.value("role").toString(), QString("assistant"));
        QVERIFY(paired.value("token").toString().size() >= 32);
        QCOMPARE(m_server->sessionCount(), 1);
        QVERIFY(m_server->pendingRequests().isEmpty());
        QCOMPARE(m_server->sessions().constFirst().toMap().value("role").toString(), QString("assistant"));
        QVERIFY(!m_server->approve(sessionId, "operator"));  // une demande ne se confirme qu'une fois
        QCOMPARE(m_server->sessions().constFirst().toMap().value("role").toString(), QString("assistant"));
    }

    void refusedDeviceIsDisconnected()
    {
        Client stranger(m_server->address());
        QVERIFY(stranger.waitHello());
        const qsizetype from = stranger.messageCount();
        QCOMPARE(stranger.pair(m_server->pairingCode(), "Inconnu").value("type").toString(), QString("pairing_pending"));
        m_server->refuse(m_server->pendingRequests().constFirst().toMap().value("sessionId").toString());

        QCOMPARE(errorCode(stranger.waitFor("error", from)), QString("pairing_refused"));
        QVERIFY(stranger.waitClosed());
        QCOMPARE(m_server->sessionCount(), 0);
        QVERIFY(m_server->pendingRequests().isEmpty());
    }

    void unansweredRequestExpires()
    {
        m_server->setApprovalTimeout(1);
        Client phone(m_server->address());
        QVERIFY(phone.waitHello());
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.pair(m_server->pairingCode()).value("type").toString(), QString("pairing_pending"));

        QCOMPARE(errorCode(phone.waitFor("error", from)), QString("pairing_expired"));
        QVERIFY(phone.waitClosed());
        QCOMPARE(m_server->sessionCount(), 0);
    }

    void rolesLimitCommands()
    {
        Client assistant(m_server->address());
        Client viewer(m_server->address());
        QVERIFY(assistant.waitHello() && viewer.waitHello());
        const QString assistantToken = pairAs(assistant, "assistant").value("token").toString();
        QVERIFY(!assistantToken.isEmpty());
        QCOMPARE(pairAs(viewer, "viewer").value("role").toString(), QString("viewer"));

        // Assistant : avancer et reculer, rien d'autre.
        QVERIFY(assistant.command("slide.next").value("ok").toBool());
        QCOMPARE(m_live->liveSlide(), 1);
        QVERIFY(assistant.command("slide.previous").value("ok").toBool());
        QCOMPARE(m_live->liveSlide(), 0);
        for (const char *name : { "output.black", "output.safety", "output.clearText", "output.clearMedia", "output.clearAll",
                                  "service.start", "media.play", "media.stop" })
            QCOMPARE(errorCode(assistant.command(name)), QString("forbidden"));
        QCOMPARE(errorCode(assistant.command("slide.goto", { { "item", 0 }, { "slide", 2 } })), QString("forbidden"));
        QVERIFY(!m_live->isBlack() && !m_live->isSafety() && !m_live->isTextCleared());
        QCOMPARE(m_live->liveSlide(), 0);

        // Lecture seule : l'état, et rien qui change l'affichage.
        QVERIFY(viewer.command("state.get").value("ok").toBool());
        QCOMPARE(errorCode(viewer.command("slide.next")), QString("forbidden"));
        QCOMPARE(errorCode(viewer.command("output.black")), QString("forbidden"));
        QCOMPARE(m_live->liveSlide(), 0);
        QVERIFY(m_server->lastCommand().isEmpty() || !m_server->lastCommand().contains("output.black"));

        // Le rôle reste attaché au jeton : une reconnexion ne l'élargit pas.
        Client again(m_server->address());
        QVERIFY(again.waitHello());
        const QJsonObject auth = again.request({ { "type", "auth" }, { "token", assistantToken } });
        QCOMPARE(auth.value("type").toString(), QString("authenticated"));
        QCOMPARE(auth.value("role").toString(), QString("assistant"));
        QCOMPARE(errorCode(again.command("output.black")), QString("forbidden"));
        QVERIFY(again.command("slide.next").value("ok").toBool());
    }

    void approvalCanBeDisabledByTheOperator()
    {
        QVERIFY(m_server->isApprovalRequired());  // confirmation exigée par défaut
        m_server->setApprovalRequired(false);
        Client remote(m_server->address());
        QVERIFY(remote.waitHello());
        const QJsonObject paired = remote.pair(m_server->pairingCode());
        QCOMPARE(paired.value("type").toString(), QString("paired"));
        QCOMPARE(paired.value("role").toString(), QString("operator"));
        QVERIFY(remote.command("output.black", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isBlack());
    }

    void mediaCommandsWithoutMediaAreRefused()
    {
        Client remote(m_server->address());
        QVERIFY(remote.waitHello());
        const QJsonObject paired = pairAs(remote, "operator");
        QCOMPARE(paired.value("state").toObject().value("media").toObject().value("loaded").toBool(true), false);

        // Aucun média à l'antenne : la télécommande reçoit un refus, pas un faux succès.
        for (const char *name : { "media.play", "media.pause", "media.stop" })
            QCOMPARE(errorCode(remote.command(name)), QString("no_media"));
    }

    void revokesASingleSession()
    {
        Client first(m_server->address());
        Client second(m_server->address());
        QVERIFY(first.waitHello() && second.waitHello());
        const QJsonObject firstPaired = pairAs(first, "operator", "Premier");
        QCOMPARE(pairAs(second, "operator", "Second").value("type").toString(), QString("paired"));
        QCOMPARE(m_server->sessionCount(), 2);

        m_server->revokeSession(firstPaired.value("sessionId").toString());
        QVERIFY(first.waitClosed());
        QTRY_COMPARE(m_server->sessionCount(), 1);
        QVERIFY(second.command("slide.next").value("ok").toBool());  // l'autre session continue

        Client back(m_server->address());
        QVERIFY(back.waitHello());
        QCOMPARE(errorCode(back.request({ { "type", "auth" }, { "token", firstPaired.value("token").toString() } })),
                 QString("auth_failed"));
    }

    void executesCommandsAndBroadcastsState()
    {
        Client remote(m_server->address());
        Client observer(m_server->address());
        QVERIFY(remote.waitHello());
        QVERIFY(observer.waitHello());
        QCOMPARE(pairAs(remote, "operator").value("type").toString(), QString("paired"));
        QCOMPARE(pairAs(observer, "viewer").value("type").toString(), QString("paired"));

        const QJsonObject next = remote.command("slide.next");
        QVERIFY(next.value("ok").toBool());
        QCOMPARE(next.value("state").toObject().value("slideIndex").toInt(), 1);
        QCOMPARE(next.value("state").toObject().value("slideLabel").toString(), QString("Deux"));
        QCOMPARE(m_live->liveSlide(), 1);
        QTRY_VERIFY(observer.stateBroadcasts() >= 1);  // l'autre télécommande est resynchronisée

        QVERIFY(remote.command("output.black", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isBlack());
        QVERIFY(remote.command("output.black").value("ok").toBool());  // sans argument : bascule
        QVERIFY(!m_live->isBlack());

        QVERIFY(remote.command("output.safety", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isSafety());

        QVERIFY(remote.command("output.clearText", { { "on", true } }).value("ok").toBool());
        QVERIFY(m_live->isTextCleared());
        QVERIFY(remote.command("slide.goto", { { "item", 0 }, { "slide", 2 } }).value("ok").toBool());
        QCOMPARE(m_live->liveSlide(), 2);
        QVERIFY(remote.command("service.start").value("ok").toBool());
        QCOMPARE(m_live->liveSlide(), 0);
        QVERIFY(!m_server->lastCommand().isEmpty());
    }

    void reportsRefusalsInsteadOfFakeSuccess()
    {
        Client remote(m_server->address());
        QVERIFY(remote.waitHello());
        QCOMPARE(pairAs(remote, "operator").value("type").toString(), QString("paired"));

        QJsonObject reply = remote.command("slide.previous");
        QCOMPARE(reply.value("ok").toBool(true), false);
        QCOMPARE(errorCode(reply), QString("at_start"));

        QVERIFY(m_live->goTo(0, 2));
        reply = remote.command("slide.next");
        QCOMPARE(reply.value("ok").toBool(true), false);
        QCOMPARE(errorCode(reply), QString("at_end"));

        QCOMPARE(errorCode(remote.command("slide.goto", { { "item", 0 }, { "slide", 99 } })), QString("out_of_range"));
        QCOMPARE(errorCode(remote.command("slide.goto", { { "item", 7 } })), QString("out_of_range"));
        QCOMPARE(errorCode(remote.command("slide.goto")), QString("bad_arguments"));
        QCOMPARE(errorCode(remote.command("stream.start")), QString("unknown_command"));
        QCOMPARE(m_live->liveSlide(), 2);

        // Sans service ouvert, les commandes sont refusées, pas simulées.
        m_document->close();
        QCOMPARE(errorCode(remote.command("slide.next")), QString("no_service"));
        QVERIFY(remote.command("state.get").value("ok").toBool());
    }

    void reconnectsWithTokenUntilRevoked()
    {
        QString token;
        {
            Client first(m_server->address());
            QVERIFY(first.waitHello());
            token = pairAs(first, "operator", "Téléphone").value("token").toString();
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
        QCOMPARE(pairAs(remote, "operator").value("type").toString(), QString("paired"));
        QCOMPARE(m_server->sessionCount(), 1);

        m_server->stop();
        QVERIFY(remote.waitClosed());
        QVERIFY(!m_server->isListening());
        QCOMPARE(m_server->sessionCount(), 0);
        QVERIFY(m_server->pairingCode().isEmpty());
    }

private:
    // Jumelage complet : bon code, puis confirmation sur le poste avec un rôle.
    QJsonObject pairAs(Client &client, const QString &role, const QString &name = "Test")
    {
        const qsizetype from = client.messageCount();
        const QJsonObject pending = client.pair(m_server->pairingCode(), name);
        if (pending.value("type").toString() != "pairing_pending")
            return pending;
        const QVariantList requests = m_server->pendingRequests();
        if (requests.size() != 1 || !m_server->approve(requests.constFirst().toMap().value("sessionId").toString(), role))
            return {};
        return client.waitFor("paired", from);
    }

    QTemporaryDir *m_dir = nullptr;
    Library *m_library = nullptr;
    ServiceDocument *m_document = nullptr;
    LiveSession *m_live = nullptr;
    LocalControlServer *m_server = nullptr;
};

QTEST_GUILESS_MAIN(ControlServerTest)
#include "tst_control_server.moc"
