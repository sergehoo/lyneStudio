// Serveur HTTP de la télécommande Lyne Remote : fichiers servis, refus des
// chemins qui sortent du dossier, et couplage avec le serveur de contrôle.

#include "content/SlideBuilder.h"
#include "control/LocalControlServer.h"
#include "control/RemoteHttpServer.h"
#include "control/TlsIdentity.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "support/TestPki.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QtTest>

using namespace lyne;

namespace {

struct Reply {
    int status = 0;
    QHash<QByteArray, QByteArray> headers;  // noms en minuscules
    QByteArray body;
    bool closed = false;
};

// Client HTTP minimal : envoie les octets tels quels et lit jusqu'à la fermeture.
Reply rawRequest(int port, const QByteArray &request)
{
    Reply reply;
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, quint16(port));
    if (!socket.waitForConnected(3000))
        return reply;
    socket.write(request);

    QByteArray data;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        data += socket.readAll();
        if (socket.state() == QAbstractSocket::UnconnectedState) {
            data += socket.readAll();
            reply.closed = true;
            break;
        }
    }

    const qsizetype split = data.indexOf("\r\n\r\n");
    if (split < 0)
        return reply;
    const QList<QByteArray> lines = data.left(split).split('\n');
    reply.status = lines.constFirst().split(' ').value(1).toInt();
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype colon = lines.at(i).indexOf(':');
        if (colon > 0)
            reply.headers.insert(lines.at(i).left(colon).trimmed().toLower(), lines.at(i).mid(colon + 1).trimmed());
    }
    reply.body = data.mid(split + 4);
    return reply;
}

Reply get(int port, const QByteArray &path, const QByteArray &method = "GET")
{
    return rawRequest(port, method + ' ' + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(port) + "\r\n\r\n");
}

void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

const QByteArray kIndex = "<!doctype html><title>Lyne Remote</title><script type=module src=/assets/app.js></script>";
const QByteArray kScript = "console.log('télécommande');";

} // namespace

class RemoteHttpTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = new QTemporaryDir;
        m_root = m_dir->filePath("remote");
        writeFile(m_root + "/index.html", kIndex);
        writeFile(m_root + "/assets/app.js", kScript);
        writeFile(m_root + "/assets/style.css", "body{margin:0}");
        writeFile(m_root + "/manifest.webmanifest", "{\"name\":\"Lyne Remote\"}");
        writeFile(m_root + "/icon.png", QByteArray("\x89PNG\r\n\x1a\n", 8));
        writeFile(m_root + "/.secret", "caché");
        writeFile(m_dir->filePath("dehors.txt"), "hors du dossier servi");
        QVERIFY(QFile::link(m_dir->filePath("dehors.txt"), m_root + "/lien.txt"));

        m_http = new RemoteHttpServer(this);
        m_http->setRootDirectory(m_root);
    }

    void cleanup()
    {
        delete m_http;
        delete m_dir;
    }

    void refusesToStartWithoutContent()
    {
        QTemporaryDir empty;
        RemoteHttpServer server;
        QVERIFY(!server.hasContent());
        QVERIFY(!server.start(0));
        QVERIFY(!server.errorText().isEmpty());
        server.setRootDirectory(empty.path());
        QVERIFY(!server.start(0));
        QVERIFY(!server.isListening());
        QCOMPARE(server.port(), 0);
    }

    void servesIndexAndAssets()
    {
        QVERIFY(m_http->hasContent());
        QVERIFY(m_http->start(0));
        const int port = m_http->port();
        QVERIFY(port > 0);

        Reply reply = get(port, "/");
        QCOMPARE(reply.status, 200);
        QCOMPARE(reply.body, kIndex);
        QCOMPARE(reply.headers.value("content-type"), QByteArray("text/html; charset=utf-8"));
        QCOMPARE(reply.headers.value("content-length").toInt(), int(kIndex.size()));
        QCOMPARE(reply.headers.value("x-content-type-options"), QByteArray("nosniff"));
        QCOMPARE(reply.headers.value("cache-control"), QByteArray("no-cache"));
        QVERIFY(reply.headers.value("content-security-policy").contains("default-src 'self'"));
        QVERIFY(reply.closed);  // une requête par connexion

        QCOMPARE(get(port, "/index.html").body, kIndex);
        QCOMPARE(get(port, "/index.html?v=2").status, 200);  // ce qui suit « ? » est ignoré

        reply = get(port, "/assets/app.js");
        QCOMPARE(reply.status, 200);
        QCOMPARE(reply.body, kScript);
        QCOMPARE(reply.headers.value("content-type"), QByteArray("text/javascript; charset=utf-8"));

        QCOMPARE(get(port, "/assets/style.css").headers.value("content-type"), QByteArray("text/css; charset=utf-8"));
        QCOMPARE(get(port, "/manifest.webmanifest").headers.value("content-type"),
                 QByteArray("application/manifest+json; charset=utf-8"));
        QCOMPARE(get(port, "/icon.png").headers.value("content-type"), QByteArray("image/png"));
    }

    void headReturnsHeadersOnly()
    {
        QVERIFY(m_http->start(0));
        const Reply reply = get(m_http->port(), "/assets/app.js", "HEAD");
        QCOMPARE(reply.status, 200);
        QCOMPARE(reply.headers.value("content-length").toInt(), int(kScript.size()));
        QVERIFY(reply.body.isEmpty());
    }

    void configDescribesTheControlServer()
    {
        m_http->setConfig({ { "wsPort", 48620 }, { "station", "Régie" } });
        QVERIFY(m_http->start(0));
        const Reply reply = get(m_http->port(), "/config.json");
        QCOMPARE(reply.status, 200);
        const QJsonObject config = QJsonDocument::fromJson(reply.body).object();
        QCOMPARE(config.value("wsPort").toInt(), 48620);
        QCOMPARE(config.value("station").toString(), QString("Régie"));
    }

    void refusesPathsOutsideTheServedFolder()
    {
        QVERIFY(m_http->start(0));
        const int port = m_http->port();
        for (const char *path : { "/../dehors.txt", "/%2e%2e/dehors.txt", "/assets/../../dehors.txt", "/assets/%2e%2e/%2e%2e/dehors.txt",
                                  "/..%2fdehors.txt", "/.secret", "/lien.txt", "/absent.js", "/assets", "/assets/", "//etc/passwd",
                                  "/assets\\app.js", "dehors.txt" }) {
            const Reply reply = get(port, path);
            QVERIFY2(reply.status == 404, path);
            QVERIFY2(!reply.body.contains("hors du dossier") && !reply.body.contains("caché"), path);
        }
        QCOMPARE(get(port, "/index.html").status, 200);  // le serveur répond toujours
    }

    void refusesOtherMethodsAndMalformedRequests()
    {
        QVERIFY(m_http->start(0));
        const int port = m_http->port();

        const Reply post = rawRequest(port, "POST /index.html HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n");
        QCOMPARE(post.status, 405);
        QCOMPARE(post.headers.value("allow"), QByteArray("GET, HEAD"));
        QCOMPARE(get(port, "/index.html", "DELETE").status, 405);

        QCOMPARE(rawRequest(port, "n'importe quoi\r\n\r\n").status, 400);
        QCOMPARE(rawRequest(port, "GET /index.html\r\n\r\n").status, 400);

        // En-têtes démesurés : refusés sans attendre la fin.
        const QByteArray huge = "GET / HTTP/1.1\r\nX-Remplissage: " + QByteArray(2 * RemoteHttpServer::kMaxHeaderBytes, 'a');
        QCOMPARE(rawRequest(port, huge).status, 431);

        QCOMPARE(get(port, "/").status, 200);
    }

    void stopsCleanly()
    {
        QVERIFY(m_http->start(0));
        const int port = m_http->port();
        m_http->stop();
        QVERIFY(!m_http->isListening());
        QCOMPARE(get(port, "/").status, 0);  // plus personne n'écoute
    }

    void hostHeaderMustNameThisStation()
    {
        QVERIFY(m_http->start(0));
        const int port = m_http->port();
        m_http->setAllowedHosts({ QString("127.0.0.1:%1").arg(port), QString("LocalHost:%1").arg(port) });

        const auto withHost = [&](const QByteArray &host) {
            return rawRequest(port, "GET /index.html HTTP/1.1\r\nHost: " + host + "\r\n\r\n");
        };
        QCOMPARE(withHost("127.0.0.1:" + QByteArray::number(port)).status, 200);
        QCOMPARE(withHost("localhost:" + QByteArray::number(port)).status, 200);   // casse indifférente
        // Autre nom pointant vers ce poste, port absent ou différent, en-tête absent : refusé.
        QCOMPARE(withHost("regie.attaquant.example:" + QByteArray::number(port)).status, 421);
        QCOMPARE(withHost("127.0.0.1").status, 421);
        QCOMPARE(withHost("127.0.0.1:1").status, 421);
        QCOMPARE(rawRequest(port, "GET /index.html HTTP/1.1\r\n\r\n").status, 421);
        QVERIFY(!withHost("regie.attaquant.example").body.contains("Lyne Remote"));
    }

    void pageMayOnlyReachTheControlServer()
    {
        m_http->setControlOrigin("wss://regie.exemple.test:48620");
        QVERIFY(m_http->start(0));
        const QByteArray policy = get(m_http->port(), "/").headers.value("content-security-policy");
        QVERIFY2(policy.contains("connect-src 'self' wss://regie.exemple.test:48620;"), policy.constData());
        QVERIFY(!policy.contains(" ws:") && !policy.contains(" wss:;") && !policy.contains("*"));
        QVERIFY(policy.contains("frame-ancestors 'none'"));
    }

    // --- HTTPS sur le réseau local ---------------------------------------------------------

    void servesOverHttpsWithFullVerification()
    {
        if (!QSslSocket::supportsSsl())
            QSKIP("Qt n'a pas de prise en charge TLS sur ce poste.");
        lynetest::TestPki pki;
        if (!pki.ok())
            QSKIP(qPrintable("Autorité de test impossible à créer : " + pki.error));
        const TlsIdentity identity = Tls::loadIdentity(pki.path("server.pem"), pki.path("server.key"), "localhost").identity;
        QVERIFY(identity.isValid());

        // Une identité invalide ne fait pas basculer en clair : rien n'est servi.
        const TlsIdentity none;
        QVERIFY(!m_http->start(0, &none));
        QVERIFY(!m_http->isListening());

        QVERIFY(m_http->start(0, &identity));
        QVERIFY(m_http->isSecure());
        const int port = m_http->port();
        m_http->setAllowedHosts({ QString("localhost:%1").arg(port) });

        const auto fetch = [&](const QList<QSslCertificate> &anchors, const QString &verifyName, QByteArray *answer,
                               const QByteArray &hostHeader = {}) {
            QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
            configuration.setCaCertificates(anchors);
            QSslSocket socket;
            socket.setSslConfiguration(configuration);
            socket.setPeerVerifyName(verifyName);
            socket.connectToHostEncrypted("127.0.0.1", quint16(port), verifyName);
            if (!QTest::qWaitFor([&] { return socket.isEncrypted() || socket.state() == QAbstractSocket::UnconnectedState; }, 5000)
                || !socket.isEncrypted())
                return false;
            socket.write("GET /index.html HTTP/1.1\r\nHost: "
                         + (hostHeader.isEmpty() ? "localhost:" + QByteArray::number(port) : hostHeader) + "\r\n\r\n");
            (void)QTest::qWaitFor([&] {
                *answer += socket.readAll();
                return socket.state() == QAbstractSocket::UnconnectedState;
            }, 5000);
            *answer += socket.readAll();
            return true;
        };

        // Client qui vérifie tout et connaît l'autorité : la page arrive, chiffrée.
        QByteArray answer;
        QVERIFY(fetch(pki.anchors(), "localhost", &answer));
        QVERIFY2(answer.startsWith("HTTP/1.1 200"), answer.left(60).constData());
        QVERIFY(answer.contains(kIndex));
        QVERIFY(answer.contains("Strict-Transport-Security: max-age="));

        // Même en liaison chiffrée valide, un en-tête Host qui ne désigne pas ce poste n'obtient pas la page.
        QByteArray misdirected;
        QVERIFY(fetch(pki.anchors(), "localhost", &misdirected, "regie.attaquant.example"));
        QVERIFY2(misdirected.startsWith("HTTP/1.1 421"), misdirected.left(60).constData());
        QVERIFY(!misdirected.contains(kIndex));

        // Autorité inconnue du client, ou autre nom : la poignée de main échoue, rien n'est lu.
        QByteArray nothing;
        QVERIFY(!fetch(QSslConfiguration::systemCaCertificates(), "localhost", &nothing));
        QVERIFY(!fetch(pki.anchors(), "autre.exemple.test", &nothing));
        QVERIFY(nothing.isEmpty());

        // Requête en clair sur le port chiffré : aucune page.
        QVERIFY(!get(port, "/index.html").body.contains("Lyne Remote"));
        QCOMPARE(get(port, "/index.html").status, 0);
    }

    // --- Couplage avec le serveur de contrôle ------------------------------------------

    void controlServerPublishesThePairingAddress()
    {
        QTemporaryDir data;
        Library library;
        QVERIFY(library.open(data.path()));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        QVERIFY(document.create("Service"));
        document.addItem(SlideBuilder::freeItem("Élément"));

        LocalControlServer control(&live, &library);
        if (!control.isCryptoAvailable())
            QSKIP("Signatures d'appareils indisponibles sur cette plateforme : la télécommande y est fermée.");
        control.setHttpServer(m_http);
        QVERIFY2(control.start(0, false), qPrintable(control.errorText()));
        QVERIFY(control.isRemoteAvailable());
        QVERIFY(control.remoteStatus().isEmpty());
        QVERIFY(m_http->isListening());
        QVERIFY(!m_http->isSecure());
        QVERIFY(m_http->port() != control.port());

        const QString page = control.remoteUrl();
        QCOMPARE(page, QString("http://127.0.0.1:%1/").arg(m_http->port()));
        // Tout ce qui est secret est dans le fragment : jamais envoyé au serveur HTTP ni dans un référent.
        const QString pairingUrl = control.pairingUrl();
        QVERIFY(pairingUrl.startsWith(page + "#"));
        QVERIFY(!pairingUrl.left(pairingUrl.indexOf('#')).contains('?'));
        const QString fragment = pairingUrl.mid(pairingUrl.indexOf('#') + 1);
        QVERIFY(fragment.contains("v=2"));
        QVERIFY(fragment.contains("i=" + control.installationId()));
        QVERIFY(fragment.contains("p=" + control.pairingIdForTests()));
        QVERIFY(fragment.contains("s=" + control.pairingSecretForTests()));
        QVERIFY(!fragment.contains(control.pairingCode()));  // le code court ne figure pas dans le QR code
        QVERIFY2(pairingUrl.toUtf8().size() <= 180, "l'adresse de jumelage doit tenir dans le QR code");
        control.renewPairing();
        QVERIFY(control.pairingUrl() != pairingUrl);

        // La page apprend par /config.json où joindre le serveur de contrôle — et rien de secret.
        const QByteArray rawConfig = get(m_http->port(), "/config.json").body;
        const QJsonObject config = QJsonDocument::fromJson(rawConfig).object();
        QCOMPARE(config.value("ws_port").toInt(), control.port());
        QCOMPARE(config.value("protocol_version").toInt(), LocalControlServer::kProtocolVersion);
        QCOMPARE(config.value("protocol").toString(), QString("lyne-control"));
        QCOMPARE(config.value("secure").toBool(true), false);
        QCOMPARE(config.value("installation_id").toString(), control.installationId());
        QVERIFY(!rawConfig.contains(control.pairingCode().toUtf8()));
        QVERIFY(!rawConfig.contains(control.pairingSecretForTests().toUtf8()));

        // La page n'est servie que sous les noms de ce poste, et ne peut joindre que son serveur de contrôle.
        QCOMPARE(rawRequest(m_http->port(), "GET / HTTP/1.1\r\nHost: autre.example\r\n\r\n").status, 421);
        const Reply index = rawRequest(m_http->port(), "GET / HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(m_http->port()) + "\r\n\r\n");
        QCOMPARE(index.status, 200);
        QVERIFY(index.headers.value("content-security-policy").contains(control.address().toLatin1()));

        // Une page servie par ce poste est une origine acceptée par le serveur de contrôle ; une autre ne l'est pas.
        QList<QJsonObject> received;
        QWebSocket socket(page.chopped(1));
        connect(&socket, &QWebSocket::textMessageReceived, &socket, [&received](const QString &text) {
            received.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        socket.open(QUrl(control.address()));
        QTRY_VERIFY(!received.isEmpty());
        QCOMPARE(received.constFirst().value("type").toString(), QString("hello"));
        QCOMPARE(received.constFirst().value("protocol_version").toInt(), 2);

        QList<QJsonObject> foreignMessages;
        QWebSocket foreign(QString("http://127.0.0.1:%1").arg(m_http->port() + 1));
        connect(&foreign, &QWebSocket::textMessageReceived, &foreign, [&foreignMessages](const QString &text) {
            foreignMessages.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        foreign.open(QUrl(control.address()));
        QTest::qWait(400);
        QVERIFY(foreignMessages.isEmpty());

        control.stop();
        QVERIFY(!m_http->isListening());
        QVERIFY(control.remoteUrl().isEmpty());
        QVERIFY(control.pairingUrl().isEmpty());
    }

    void controlServerWorksWithoutThePage()
    {
        QTemporaryDir data;
        Library library;
        QVERIFY(library.open(data.path()));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);

        QTemporaryDir empty;
        RemoteHttpServer noPage;
        noPage.setRootDirectory(empty.path());
        LocalControlServer control(&live, &library);
        if (!control.isCryptoAvailable())
            QSKIP("Signatures d'appareils indisponibles sur cette plateforme.");
        control.setHttpServer(&noPage);
        QVERIFY(control.start(0, false));  // le contrôle fonctionne quand même
        QVERIFY(!control.isRemoteAvailable());
        QVERIFY(!control.remoteStatus().isEmpty());  // et l'interface peut dire pourquoi
        QVERIFY(control.remoteUrl().isEmpty());
        QVERIFY(control.pairingUrl().isEmpty());
        QCOMPARE(control.pairingCode().size(), 6);
    }

private:
    QTemporaryDir *m_dir = nullptr;
    QString m_root;
    RemoteHttpServer *m_http = nullptr;
};

QTEST_GUILESS_MAIN(RemoteHttpTest)
#include "tst_remote_http.moc"
