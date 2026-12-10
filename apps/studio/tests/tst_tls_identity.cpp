// Identité TLS du poste : ce qui est accepté, ce qui est refusé, et de vraies
// poignées de main contre une autorité de test, avec vérification complète.

#include "control/TlsIdentity.h"
#include "support/TestPki.h"

#include <QSslServer>
#include <QSslSocket>
#include <QtTest>

using namespace lyne;
using lynetest::TestPki;

class TlsIdentityTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!QSslSocket::supportsSsl())
            QSKIP("Qt n'a pas de prise en charge TLS sur ce poste : liaison chiffrée non vérifiée ici.");
        m_pki = new TestPki;
        if (!m_pki->ok())
            QSKIP(qPrintable("Autorité de test impossible à créer : " + m_pki->error));
        qInfo("Backend TLS de Qt : %s — %s", qPrintable(QSslSocket::activeBackend()), qPrintable(QSslSocket::sslLibraryVersionString()));

        // Matériel supplémentaire pour les cas de refus.
        QVERIFY(m_pki->run({ "genrsa", "-out", "autre.key", "2048" }));
        QVERIFY(m_pki->run({ "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", "ec.key" }));
        QVERIFY(m_pki->run({ "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "auto.key", "-out", "auto.pem", "-days", "3",
                             "-sha256", "-config", "ca.cnf", "-extensions", "v3_server" }));
        QVERIFY(m_pki->run({ "rsa", "-in", "server.key", "-aes256", "-passout", "pass:essai", "-out", "chiffree.key" }));
        QVERIFY2(m_pki->ok(), qPrintable(m_pki->error));
    }

    void cleanupTestCase() { delete m_pki; }

    // --- Noms -----------------------------------------------------------------------

    void hostNamesMustBeDnsNames()
    {
        for (const char *good : { "localhost", "regie.mon-eglise.org", "poste-1.salle.exemple.test", "a.b" })
            QVERIFY2(Tls::isValidHostName(good), good);
        for (const char *bad : { "", "192.168.1.20", "::1", "*.exemple.test", "regie..exemple.test", "-regie.test", "regie_.test",
                                 "regie.test/", "regie test", "https://regie.test" })
            QVERIFY2(!Tls::isValidHostName(bad), bad);
    }

    void wildcardCoversExactlyOneLevel()
    {
        QVERIFY(Tls::nameMatches("regie.exemple.test", "REGIE.exemple.TEST"));
        QVERIFY(!Tls::nameMatches("regie.exemple.test", "autre.exemple.test"));
        QVERIFY(Tls::nameMatches("*.salle.exemple.test", "poste1.salle.exemple.test"));
        QVERIFY(!Tls::nameMatches("*.salle.exemple.test", "salle.exemple.test"));
        QVERIFY(!Tls::nameMatches("*.salle.exemple.test", "a.b.salle.exemple.test"));
        QVERIFY(!Tls::nameMatches("*.test", "exemple.test"));        // joker sur un domaine de premier niveau
        QVERIFY(!Tls::nameMatches("p*.salle.exemple.test", "poste.salle.exemple.test"));
        QVERIFY(!Tls::nameMatches("*", "localhost"));
        QVERIFY(!Tls::nameMatches("", "localhost"));
    }

    // --- Chargement ------------------------------------------------------------------

    void loadsAValidIdentity()
    {
        const TlsLoadResult result = Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), " LocalHost ");
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.warnings.size() == 1);  // l'échéance à 3 jours est signalée
        QVERIFY(result.warnings.constFirst().contains("expire"));
        QCOMPARE(result.identity.hostName, QString("localhost"));

        const QVariantMap description = result.identity.description();
        QCOMPARE(description.value("subject").toString(), QString("localhost"));
        QVERIFY(description.value("issuer").toString().contains("TEST"));
        QVERIFY(description.value("names").toString().contains("regie.exemple.test"));
        QVERIFY(description.value("daysLeft").toInt() <= 3);
        // La description ne porte jamais la clé.
        QVERIFY(!QVariant(description).toString().contains("PRIVATE"));
        for (const QVariant &value : description)
            QVERIFY(!value.toString().contains("BEGIN"));

        // Les autres noms du certificat conviennent aussi, joker compris.
        QVERIFY(Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), "regie.exemple.test").ok());
        QVERIFY(Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), "poste2.salle.exemple.test").ok());
    }

    void refusesWhatBrowsersWouldRefuse()
    {
        const QString certificate = m_pki->path("server.pem");
        const QString key = m_pki->path("server.key");

        // Nom absent du certificat.
        TlsLoadResult result = Tls::loadIdentity(certificate, key, "autre.exemple.test");
        QVERIFY(!result.ok());
        QVERIFY(result.error.contains("ne couvre pas"));
        QVERIFY(!result.identity.isValid());

        // Adresse IP à la place d'un nom.
        QVERIFY(Tls::loadIdentity(certificate, key, "192.168.1.20").error.contains("Nom d'hôte invalide"));

        // Certificat expiré, puis pas encore valable (même certificat, autre date).
        result = Tls::loadIdentity(certificate, key, "localhost", QDateTime::currentDateTimeUtc().addDays(30));
        QVERIFY(!result.ok());
        QVERIFY(result.error.contains("expiré"));
        QVERIFY(result.error.contains("sans repli"));
        result = Tls::loadIdentity(certificate, key, "localhost", QDateTime::currentDateTimeUtc().addDays(-30));
        QVERIFY(result.error.contains("pas encore valable"));

        // Certificat auto-signé : jamais.
        result = Tls::loadIdentity(m_pki->path("auto.pem"), m_pki->path("auto.key"), "localhost");
        QVERIFY(!result.ok());
        QVERIFY(result.error.contains("auto-signé"));
    }

    void refusesUnusableFiles()
    {
        const QString certificate = m_pki->path("server.pem");
        const QString key = m_pki->path("server.key");

        QVERIFY(Tls::loadIdentity(m_pki->path("absent.pem"), key, "localhost").error.contains("introuvable"));
        QVERIFY(Tls::loadIdentity(certificate, m_pki->path("absente.key"), "localhost").error.contains("introuvable"));
        QVERIFY(Tls::loadIdentity(QString(), key, "localhost").error.contains("Certificat"));

        // Fichiers inversés ou sans rapport.
        QVERIFY(Tls::loadIdentity(key, certificate, "localhost").error.contains("aucun certificat"));
        QVERIFY(Tls::loadIdentity(certificate, m_pki->path("server.csr"), "localhost").error.contains("aucune clé"));

        // Clé protégée par mot de passe : dit clairement, pas de demande de mot de passe.
        QVERIFY(Tls::loadIdentity(certificate, m_pki->path("chiffree.key"), "localhost").error.contains("mot de passe"));

        // Clé d'un autre type que celle du certificat.
        QVERIFY(Tls::loadIdentity(certificate, m_pki->path("ec.key"), "localhost").error.contains("pas la bonne clé"));
    }

    void warnsWhenTheKeyFileIsReadableByOthers()
    {
        const QString loose = m_pki->path("lisible.key");
        QVERIFY(QFile::copy(m_pki->path("server.key"), loose));
        QVERIFY(QFile::setPermissions(loose, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther));
        const TlsLoadResult result = Tls::loadIdentity(m_pki->path("server.pem"), loose, "localhost");
        QVERIFY(result.ok());
        QVERIFY(result.warnings.join(' ').contains("chmod 600"));
    }

    void serverConfigurationIsStrict()
    {
        const TlsIdentity identity = Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), "localhost").identity;
        const QSslConfiguration configuration = identity.serverConfiguration();
        QCOMPARE(configuration.protocol(), QSsl::TlsV1_2OrLater);
        QCOMPARE(configuration.localCertificateChain().size(), 1);
        QVERIFY(!configuration.privateKey().isNull());

        const QList<QSslCipher> ciphers = Tls::strongCiphers();
        QVERIFY2(!ciphers.isEmpty(), "le backend TLS n'énumère aucune suite forte");
        for (const QSslCipher &cipher : ciphers) {
            const QString name = cipher.name();
            QVERIFY2(cipher.usedBits() >= 128, qPrintable(name));
            QVERIFY2(name.contains("GCM") || name.contains("CHACHA20"), qPrintable(name));
            for (const char *weak : { "RC4", "3DES", "DES-CBC", "MD5", "NULL", "EXPORT", "anon", "-CBC-" })
                QVERIFY2(!name.contains(weak), qPrintable(name));
        }
    }

    // --- Poignées de main réelles -------------------------------------------------------

    void handshakeSucceedsOnlyWithFullVerification()
    {
        const TlsIdentity identity = Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), "localhost").identity;
        QSslServer server;
        server.setSslConfiguration(identity.serverConfiguration());
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const quint16 port = server.serverPort();

        const auto attempt = [&](const QList<QSslCertificate> &anchors, const QString &verifyName, QString *protocol = nullptr) {
            QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
            configuration.setCaCertificates(anchors);
            QSslSocket client;
            client.setSslConfiguration(configuration);
            client.setPeerVerifyName(verifyName);
            client.connectToHostEncrypted("127.0.0.1", port, verifyName);
            (void)QTest::qWaitFor([&] { return client.isEncrypted() || client.state() == QAbstractSocket::UnconnectedState; }, 5000);
            const bool encrypted = client.isEncrypted();
            if (encrypted && protocol)
                *protocol = QString::number(int(client.sessionProtocol()));
            client.abort();
            return encrypted;
        };

        // Client qui connaît l'autorité et demande le bon nom : liaison chiffrée, TLS 1.2 ou 1.3.
        QString protocol;
        QVERIFY(attempt(m_pki->anchors(), "localhost", &protocol));
        QVERIFY2(protocol == QString::number(int(QSsl::TlsV1_2)) || protocol == QString::number(int(QSsl::TlsV1_3)),
                 qPrintable(protocol));

        // Client qui ne connaît que les autorités du système : il refuse, comme un téléphone le ferait.
        QVERIFY(!attempt(QSslConfiguration::systemCaCertificates(), "localhost"));
        // Bonne autorité mais autre nom : refus.
        QVERIFY(!attempt(m_pki->anchors(), "autre.exemple.test"));
        // Aucune autorité : refus.
        QVERIFY(!attempt({}, "localhost"));
    }

    void selfCheckCatchesWhatLoadingCannot()
    {
        const auto serve = [&](const TlsIdentity &identity, QSslServer &server) {
            server.setSslConfiguration(identity.serverConfiguration());
            return server.listen(QHostAddress::LocalHost, 0);
        };

        // Identité saine : l'essai passe avec l'autorité de test, et échoue sans elle
        // (ce poste ne la reconnaît pas, pas plus qu'un téléphone).
        const TlsIdentity good = Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("server.key"), "localhost").identity;
        QSslServer goodServer;
        QVERIFY(serve(good, goodServer));
        QCOMPARE(Tls::selfCheck(good, goodServer.serverPort(), m_pki->anchors()), QString());
        QVERIFY(!Tls::selfCheck(good, goodServer.serverPort()).isEmpty());

        // Clé de même type mais qui n'est pas celle du certificat : le chargement ne
        // peut pas le voir, la poignée de main oui.
        const TlsLoadResult mismatched = Tls::loadIdentity(m_pki->path("server.pem"), m_pki->path("autre.key"), "localhost");
        QVERIFY(mismatched.ok());
        QSslServer badServer;
        QVERIFY(serve(mismatched.identity, badServer));
        QVERIFY(!Tls::selfCheck(mismatched.identity, badServer.serverPort(), m_pki->anchors(), 3000).isEmpty());

        // Personne à l'écoute, identité vide.
        const quint16 closedPort = goodServer.serverPort();
        goodServer.close();
        QVERIFY(!Tls::selfCheck(good, closedPort, m_pki->anchors(), 1500).isEmpty());
        QVERIFY(!Tls::selfCheck(TlsIdentity(), closedPort).isEmpty());
    }

private:
    TestPki *m_pki = nullptr;
};

QTEST_GUILESS_MAIN(TlsIdentityTest)
#include "tst_tls_identity.moc"
