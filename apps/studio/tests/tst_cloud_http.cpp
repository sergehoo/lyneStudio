// Client HTTP de l'API Lyne Admin, essayé contre un petit serveur local qui
// garde chaque requête : adresse acceptée ou refusée, signature vérifiable,
// octets envoyés, session d'inscription, traduction des refus.

#include "cloud/HttpCloudBackend.h"
#include "cloud/InstallationKey.h"
#include "core/CanonicalJson.h"
#include "core/EcdsaP256.h"
#include "support/MiniHttpServer.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;
using namespace lyne::testing;

namespace {

const QString kOrganization = QStringLiteral("11111111-1111-4111-8111-111111111111");
const QString kInstallation = QStringLiteral("22222222-2222-4222-8222-222222222222");

QByteArray fromBase64url(const QByteArray &text)
{
    return QByteArray::fromBase64(text, QByteArray::Base64UrlEncoding);
}

SyncOperation makeOperation(const QString &id, const QJsonObject &manifest, int base = 0)
{
    SyncOperation operation;
    operation.operationId = id;
    operation.serviceId = QStringLiteral("33333333-3333-4333-8333-333333333333");
    operation.action = base == 0 ? "create" : "revise";
    operation.baseRevision = base;
    operation.title = QStringLiteral("Culte de Noël — « veillée »");
    operation.manifest = CanonicalJson::serialize(manifest);
    operation.checksum = CanonicalJson::checksum(manifest);
    return operation;
}

} // namespace

class CloudHttpTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_keys = InstallationKeyStore::memory();
        QVERIFY(m_keys->create("poste"));
        m_server = std::make_unique<MiniHttpServer>();
        QVERIFY(m_server->listen());
        m_backend = std::make_unique<HttpCloudBackend>(m_keys.get());
        m_backend->setTimeoutMs(1500);
        m_link = {};
        m_link.serverUrl = m_server->url();
        m_link.organizationId = kOrganization;
        m_link.installationId = kInstallation;
        m_link.keyLabel = "poste";
    }

    void cleanup()
    {
        m_backend.reset();
        m_server.reset();
        m_keys.reset();
    }

    void onlyHttpsLeavesTheStation()
    {
        QString error;
        QCOMPARE(CloudUrl::normalize(" https://Admin.Exemple.org/ ", &error), QString("https://admin.exemple.org"));
        QCOMPARE(CloudUrl::normalize("https://admin.exemple.org:8443/lyne/"), QString("https://admin.exemple.org:8443/lyne"));
        // En clair : seulement vers ce poste lui-même.
        QCOMPARE(CloudUrl::normalize("http://127.0.0.1:8000"), QString("http://127.0.0.1:8000"));
        QCOMPARE(CloudUrl::normalize("http://localhost:8000/"), QString("http://localhost:8000"));
        for (const char *refused : { "http://admin.exemple.org", "http://192.168.1.20:8000", "http://regie.local", "ftp://admin.exemple.org",
                                     "admin.exemple.org", "", "https://", "https://utilisateur:secret@admin.exemple.org",
                                     "https://admin.exemple.org/?a=1", "https://admin.exemple.org/#x", "https://admin.exemple.org/a b",
                                     "https://admin.exemple.org/../x", "javascript:alert(1)", "http://127.0.0.1.exemple.org" }) {
            error.clear();
            QVERIFY2(CloudUrl::normalize(refused, &error).isEmpty(), refused);
            QVERIFY2(!error.isEmpty(), refused);
        }
        QVERIFY(CloudUrl::isLoopback("127.0.0.1") && CloudUrl::isLoopback("::1") && CloudUrl::isLoopback("LOCALHOST"));
        QVERIFY(!CloudUrl::isLoopback("192.168.1.1") && !CloudUrl::isLoopback("exemple.org"));
    }

    void everySyncRequestCarriesASignatureTheServerCanVerify()
    {
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = R"({"changes":[{"seq":8,"resource":"show","resource_id":"33333333-3333-4333-8333-333333333333","revision":2,
                "change":"revised","at":"2026-12-10T10:00:00Z","title":"Culte","checksum":"abc","manifest":{"name":"Culte","items":[]}},
                {"seq":9,"resource":"asset","resource_id":"44444444-4444-4444-8444-444444444444","revision":1,"change":"created","at":"x"}],
                "next_cursor":9,"has_more":true})";
            return answer;
        };
        CloudError error { "pending", 0, {} };
        ChangesPage page;
        m_backend->fetchChanges(m_link, 7, 50, [&](const CloudError &e, const ChangesPage &p) { error = e; page = p; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));

        QCOMPARE(page.changes.size(), 2);
        QCOMPARE(page.changes.at(0).seq, qint64(8));
        QCOMPARE(page.changes.at(0).revision, 2);
        QVERIFY(page.changes.at(0).hasManifest);
        QCOMPARE(page.changes.at(0).manifest.value("name").toString(), QString("Culte"));
        QVERIFY(!page.changes.at(1).hasManifest);
        QCOMPARE(page.nextCursor, qint64(9));
        QVERIFY(page.hasMore);

        QCOMPARE(m_server->requests.size(), 1);
        const HttpRequest request = m_server->requests.constFirst();
        QCOMPARE(request.method, QByteArray("GET"));
        const QByteArray target = "/api/v1/organizations/" + kOrganization.toLatin1() + "/sync/changes?cursor=7&limit=50";
        QCOMPARE(request.target, target);
        QCOMPARE(request.header("X-Lyne-Installation"), kInstallation.toLatin1());

        const QString timestamp = QString::fromLatin1(request.header("X-Lyne-Timestamp"));
        QVERIFY(QRegularExpression("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z$").match(timestamp).hasMatch());
        QVERIFY(qAbs(QDateTime::fromString(timestamp, Qt::ISODate).secsTo(QDateTime::currentDateTimeUtc())) < 10);
        const QString nonce = QString::fromLatin1(request.header("X-Lyne-Nonce"));
        QVERIFY(QRegularExpression("^[A-Za-z0-9_-]{16,64}$").match(nonce).hasMatch());

        // La signature couvre la méthode, le chemin complet, la date, l'aléa et le corps.
        const QByteArray signature = fromBase64url(request.header("X-Lyne-Signature"));
        QCOMPARE(signature.size(), EcdsaP256::kSignatureSize);
        const QByteArray message = HttpCloudBackend::signedMessage(kInstallation, "GET", QString::fromLatin1(target), timestamp, nonce, {});
        QVERIFY(message.startsWith("lyne-sync-v1\n" + kInstallation.toLatin1() + "\nGET\n/api/v1/organizations/"));
        QVERIFY(message.endsWith("\ne3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));   // SHA-256 d'un corps vide
        QVERIFY(EcdsaP256::verify(m_keys->publicKey("poste"), message, signature));
        QVERIFY(!EcdsaP256::verify(m_keys->publicKey("poste"),
                                   HttpCloudBackend::signedMessage(kInstallation, "GET", QString::fromLatin1(target) + "0", timestamp, nonce, {}), signature));

        // Ni cookie, ni clé, ni rien d'autre que la signature pour s'identifier.
        QVERIFY(!request.headers.contains("cookie"));
        QVERIFY(!request.headers.contains("authorization"));

        // Chaque requête a son propre aléa.
        error.code = "pending";
        m_backend->fetchChanges(m_link, 9, 50, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY(m_server->requests.at(1).header("X-Lyne-Nonce") != request.header("X-Lyne-Nonce"));
        QVERIFY(m_server->requests.at(1).header("X-Lyne-Signature") != request.header("X-Lyne-Signature"));
    }

    void aPrefixedServerAddressIsSignedAsTheServerSeesIt()
    {
        m_link.serverUrl = m_server->url() + "/lyne";
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = R"({"changes":[],"next_cursor":0,"has_more":false})";
            return answer;
        };
        bool done = false;
        m_backend->fetchChanges(m_link, 0, 10, [&](const CloudError &error, const ChangesPage &) { done = error.ok(); });
        QTRY_VERIFY(done);
        const HttpRequest request = m_server->requests.constFirst();
        QVERIFY(request.target.startsWith("/lyne/api/v1/organizations/"));
        const QByteArray message = HttpCloudBackend::signedMessage(kInstallation, "GET", QString::fromLatin1(request.target),
                                                                   QString::fromLatin1(request.header("X-Lyne-Timestamp")),
                                                                   QString::fromLatin1(request.header("X-Lyne-Nonce")), {});
        QVERIFY(EcdsaP256::verify(m_keys->publicKey("poste"), message, fromBase64url(request.header("X-Lyne-Signature"))));
    }

    void publicationsAreSentAsTheExactBytesThatWereHashed()
    {
        const QJsonObject manifest { { "name", "Culte de Noël" }, { "x", 0.0001 }, { "taille", 54.5 }, { "n", 3 },
                                     { "texte", "Lumière — « é »\nligne 2" } };
        const QList<SyncOperation> operations { makeOperation("55555555-5555-4555-8555-555555555555", manifest),
                                                makeOperation("66666666-6666-4666-8666-666666666666", QJsonObject { { "v", 2 } }, 4) };
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = R"({"results":[{"id":"55555555-5555-4555-8555-555555555555","resource_id":"r","result":"applied","revision":1,"checksum":"c1"},
                {"id":"66666666-6666-4666-8666-666666666666","resource_id":"r","result":"duplicate","original_result":"applied","revision":5,"checksum":"c5"}]})";
            return answer;
        };
        CloudError error { "pending", 0, {} };
        QList<OperationResult> results;
        m_backend->pushOperations(m_link, operations, [&](const CloudError &e, const QList<OperationResult> &r) { error = e; results = r; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));
        QCOMPARE(results.size(), 2);
        QCOMPARE(results.at(0).effective(), QString("applied"));
        QCOMPARE(results.at(0).revision, 1);
        QCOMPARE(results.at(1).result, QString("duplicate"));
        QCOMPARE(results.at(1).effective(), QString("applied"));

        const HttpRequest request = m_server->requests.constFirst();
        QCOMPARE(request.method, QByteArray("POST"));
        QCOMPARE(request.header("Content-Type"), QByteArray("application/json"));
        QCOMPARE(request.body, HttpCloudBackend::operationsBody(operations));
        // Le manifeste figure dans le corps octet pour octet, tel qu'il a été haché…
        QVERIFY(request.body.contains("\"manifest\":" + operations.at(0).manifest + ","));
        QVERIFY(operations.at(0).manifest.contains("\"x\":0.0001"));
        // … et le serveur, qui relit le corps comme du JSON ordinaire, y retrouve le même document.
        const QJsonObject parsed = QJsonDocument::fromJson(request.body).object();
        const QJsonObject first = parsed.value("operations").toArray().at(0).toObject();
        QCOMPARE(first.value("manifest").toObject(), manifest);
        QCOMPARE(CanonicalJson::checksum(first.value("manifest")), operations.at(0).checksum);
        QCOMPARE(first.value("checksum").toString(), operations.at(0).checksum);
        QCOMPARE(first.value("title").toString(), operations.at(0).title);
        QCOMPARE(first.value("resource").toString(), QString("show"));
        QCOMPARE(first.value("action").toString(), QString("create"));
        QCOMPARE(parsed.value("operations").toArray().at(1).toObject().value("base_revision").toInt(), 4);

        // La signature couvre ce corps ; la clé d'idempotence ne dépend que des opérations du lot.
        const QByteArray message = HttpCloudBackend::signedMessage(kInstallation, "POST", QString::fromLatin1(request.target),
                                                                   QString::fromLatin1(request.header("X-Lyne-Timestamp")),
                                                                   QString::fromLatin1(request.header("X-Lyne-Nonce")), request.body);
        QVERIFY(EcdsaP256::verify(m_keys->publicKey("poste"), message, fromBase64url(request.header("X-Lyne-Signature"))));
        QCOMPARE(request.header("Idempotency-Key"), HttpCloudBackend::idempotencyKey(operations).toLatin1());
        QCOMPARE(request.header("Idempotency-Key").size(), 64);
        QVERIFY(HttpCloudBackend::idempotencyKey(operations) != HttpCloudBackend::idempotencyKey({ operations.at(0) }));
    }

    void aConflictAnswerStillDetailsEveryOperation()
    {
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.status = 409;
            answer.contentType = "application/problem+json";
            answer.body = R"({"type":"about:blank","title":"La révision du service a changé","status":409,"code":"revision_conflict",
                "detail":"Conservez vos changements locaux.","current_revision":3,"submitted_base_revision":1,
                "results":[{"id":"a","resource_id":"r","result":"conflict","current_revision":3,"submitted_base_revision":1,"current_checksum":"c3"},
                           {"id":"b","resource_id":"r","result":"rejected","code":"not_found","detail":"Ce service n’existe pas."}]})";
            return answer;
        };
        CloudError error { "pending", 0, {} };
        QList<OperationResult> results;
        m_backend->pushOperations(m_link, { makeOperation("a", {}) }, [&](const CloudError &e, const QList<OperationResult> &r) { error = e; results = r; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY(error.ok());   // le lot a été traité : chaque opération a sa réponse
        QCOMPARE(results.size(), 2);
        QCOMPARE(results.at(0).effective(), QString("conflict"));
        QCOMPARE(results.at(0).currentRevision, 3);
        QCOMPARE(results.at(0).currentChecksum, QString("c3"));
        QCOMPARE(results.at(1).code, QString("not_found"));
    }

    void refusalsAndFailuresAreNeverMistakenForSuccess()
    {
        struct Case {
            int status;
            QByteArray body;
            QString expectedCode;
            bool transient;
        };
        const QList<Case> cases {
            { 401, R"({"code":"installation_revoked","title":"Poste non authentifié","detail":"Ce poste a été révoqué par son organisation.","status":401})",
              "installation_revoked", false },
            { 401, R"({"code":"clock_skew","detail":"L’horloge du poste s’écarte de plus de cinq minutes.","status":401})", "clock_skew", false },
            { 404, R"({"code":"not_found","detail":"Cette organisation n’existe pas ou ne vous est pas accessible.","status":404})", "not_found", false },
            { 413, R"({"code":"request_too_large","detail":"Trop volumineux.","status":413})", "request_too_large", false },
            { 429, R"({"code":"rate_limited","detail":"Trop de requêtes.","status":429})", "rate_limited", true },
            { 500, "<html>erreur</html>", "server_error", true },
            { 503, "", "server_error", true },
            { 403, "pas du JSON", "bad_response", false },
            { 301, "", "bad_response", false },
            { 200, "pas du JSON", "bad_response", false },
            { 200, R"({"autre":"chose"})", "bad_response", false },
        };
        for (const Case &entry : cases) {
            m_server->requests.clear();
            m_server->handler = [entry](const HttpRequest &) {
                HttpAnswer answer;
                answer.status = entry.status;
                answer.body = entry.body;
                if (entry.status == 301)
                    answer.headers << "Location: http://127.0.0.1:9/ailleurs";
                return answer;
            };
            CloudError error { "pending", 0, {} };
            m_backend->pushOperations(m_link, { makeOperation("a", {}) }, [&](const CloudError &e, const QList<OperationResult> &) { error = e; });
            QTRY_VERIFY(error.code != "pending");
            const QByteArray label = QByteArray::number(entry.status) + " " + entry.body.left(30);
            QVERIFY2(error.code == entry.expectedCode, label + " → " + error.code.toUtf8());
            QVERIFY2(!error.message.isEmpty(), label);
            QVERIFY2(error.isTransient() == entry.transient, label);
            QVERIFY2(m_server->requests.size() == 1, label);   // jamais de redirection suivie ni de renvoi caché
        }

        // Serveur absent : personne n'écoute sur ce port.
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost, 0));
        const int deadPort = closed.serverPort();
        closed.close();
        m_link.serverUrl = QStringLiteral("http://127.0.0.1:%1").arg(deadPort);
        CloudError error { "pending", 0, {} };
        m_backend->fetchChanges(m_link, 0, 10, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 5000);
        QCOMPARE(error.code, QString("network"));
        QVERIFY(error.isTransient());

        // Serveur muet : le poste n'attend pas indéfiniment.
        m_link.serverUrl = m_server->url();
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.silent = true;
            return answer;
        };
        m_backend->setTimeoutMs(300);
        error.code = "pending";
        m_backend->fetchChanges(m_link, 0, 10, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 5000);
        QCOMPARE(error.code, QString("network"));
    }

    void nothingIsSentInClearNorWithoutTheKey()
    {
        m_server->handler = [](const HttpRequest &) { return HttpAnswer(); };

        // Adresse en clair hors de ce poste : refusée avant tout envoi.
        SyncLink insecure = m_link;
        insecure.serverUrl = "http://admin.exemple.org";
        CloudError error { "pending", 0, {} };
        m_backend->fetchChanges(insecure, 0, 10, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QCOMPARE(error.code, QString("insecure_url"));
        error.code = "pending";
        m_backend->signIn("http://admin.exemple.org", "a@exemple.org", "x", [&](const CloudError &e, const QList<CloudOrganization> &) { error = e; });
        QCOMPARE(error.code, QString("insecure_url"));

        // Clé introuvable : rien ne part sans signature.
        SyncLink keyless = m_link;
        keyless.keyLabel = "absente";
        error.code = "pending";
        m_backend->pushOperations(keyless, { makeOperation("a", {}) }, [&](const CloudError &e, const QList<OperationResult> &) { error = e; });
        QCOMPARE(error.code, QString("key_unavailable"));
        QTest::qWait(100);
        QVERIFY(m_server->requests.isEmpty());
    }

    void theEnrollmentSessionLastsOnlyForTheEnrollment()
    {
        const QByteArray origin = m_server->url().toLatin1();
        QStringList problems;
        m_server->handler = [&problems, origin](const HttpRequest &request) {
            HttpAnswer answer;
            const QByteArray cookie = request.header("Cookie");
            if (request.target == "/api/v1/auth/csrf") {
                answer.headers << "Set-Cookie: csrftoken=jeton-initial; Path=/; SameSite=Lax";
                answer.body = R"({"csrf_token":"jeton-initial"})";
            } else if (request.target == "/api/v1/auth/login") {
                if (request.header("X-CSRFToken") != "jeton-initial" || !cookie.contains("csrftoken=jeton-initial"))
                    problems << "connexion sans jeton anti-CSRF";
                if (request.header("Origin") != origin)
                    problems << "connexion sans origine";
                const QJsonObject body = QJsonDocument::fromJson(request.body).object();
                if (body.value("email").toString() != "regie@exemple.org" || body.value("password").toString() != "mot-de-passe-d-essai") {
                    answer.status = 401;
                    answer.body = R"({"code":"invalid_credentials","detail":"Adresse e-mail ou mot de passe incorrect.","status":401})";
                    return answer;
                }
                // Comme le vrai serveur : le jeton anti-CSRF change à la connexion.
                answer.headers << "Set-Cookie: sessionid=session-1; Path=/; HttpOnly" << "Set-Cookie: csrftoken=jeton-apres-connexion; Path=/";
                answer.body = R"({"id":"u","email":"regie@exemple.org"})";
            } else if (request.target == "/api/v1/me") {
                if (!cookie.contains("sessionid=session-1"))
                    problems << "profil demandé sans session";
                answer.body = R"({"user":{},"invitations":[],"organizations":[
                    {"organization_id":"11111111-1111-4111-8111-111111111111","name":"Assemblée d’essai","role":"owner","permissions":["devices.enroll","shows.read"]},
                    {"organization_id":"99999999-9999-4999-8999-999999999999","name":"Autre","role":"viewer","permissions":["shows.read"]}]})";
            } else if (request.target.endsWith("/installations")) {
                if (request.header("X-CSRFToken") != "jeton-apres-connexion")
                    problems << "inscription avec un jeton périmé";
                if (!cookie.contains("sessionid=session-1"))
                    problems << "inscription sans session";
                answer.status = 201;
                answer.body = R"({"id":"22222222-2222-4222-8222-222222222222","name":"Régie"})";
            } else if (request.target == "/api/v1/auth/logout") {
                answer.status = 204;
                answer.body = "";
            } else if (request.target.contains("/sync/changes")) {
                answer.body = R"({"changes":[],"next_cursor":0,"has_more":false})";
            }
            return answer;
        };

        // Mauvais mot de passe : refus du serveur rapporté tel quel.
        CloudError error { "pending", 0, {} };
        QList<CloudOrganization> organizations;
        m_backend->signIn(m_server->url(), "regie@exemple.org", "pas-le-bon", [&](const CloudError &e, const QList<CloudOrganization> &o) { error = e; organizations = o; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("invalid_credentials"));
        QVERIFY(error.message.contains("mot de passe"));

        error.code = "pending";
        m_backend->signIn(m_server->url(), " regie@exemple.org ", "mot-de-passe-d-essai", [&](const CloudError &e, const QList<CloudOrganization> &o) { error = e; organizations = o; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));
        QCOMPARE(organizations.size(), 2);
        QVERIFY(organizations.at(0).canEnroll);
        QVERIFY(!organizations.at(1).canEnroll);
        QCOMPARE(organizations.at(0).name, QString("Assemblée d’essai"));

        QString installation;
        error.code = "pending";
        m_backend->enroll(kOrganization, "Régie", m_keys->publicKey("poste"), [&](const CloudError &e, const QString &id) { error = e; installation = id; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));
        QCOMPARE(installation, kInstallation);
        const HttpRequest enrollment = m_server->requests.constLast();
        QCOMPARE(enrollment.target, QByteArray("/api/v1/organizations/" + kOrganization.toLatin1() + "/installations"));
        const QJsonObject sent = QJsonDocument::fromJson(enrollment.body).object();
        // Seule la clé PUBLIQUE est envoyée.
        QCOMPARE(fromBase64url(sent.value("public_key").toString().toLatin1()), m_keys->publicKey("poste"));
        QCOMPARE(sent.value("name").toString(), QString("Régie"));
        QCOMPARE(sent.keys().size(), 4);

        bool signedOut = false;
        m_backend->signOut([&](const CloudError &) { signedOut = true; });
        QTRY_VERIFY(signedOut);
        QCOMPARE(problems, QStringList());

        // Le mot de passe n'a voyagé que dans la requête de connexion.
        for (const HttpRequest &request : std::as_const(m_server->requests)) {
            if (request.target != "/api/v1/auth/login") {
                QVERIFY(!request.body.contains("mot-de-passe-d-essai"));
                for (const QByteArray &value : request.headers)
                    QVERIFY(!value.contains("mot-de-passe-d-essai"));
            }
        }

        // La session est refermée : plus aucun cookie ne part, ni vers l'API, ni avec les requêtes signées.
        const qsizetype before = m_server->requests.size();
        error.code = "pending";
        m_backend->enroll(kOrganization, "Encore", m_keys->publicKey("poste"), [&](const CloudError &e, const QString &) { error = e; });
        QCOMPARE(error.code, QString("not_signed_in"));
        bool fetched = false;
        m_backend->fetchChanges(m_link, 0, 10, [&](const CloudError &e, const ChangesPage &) { fetched = e.ok(); });
        QTRY_VERIFY(fetched);
        QCOMPARE(m_server->requests.size(), before + 1);
        QVERIFY(!m_server->requests.constLast().headers.contains("cookie"));
    }

    // --- Médias ------------------------------------------------------------------------------------

    void aMediaIsAnnouncedThenSentAsAStreamOfItsExactBytes()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("vidéo d'essai.bin");
        QByteArray content(300 * 1024, Qt::Uninitialized);
        for (qsizetype i = 0; i < content.size(); ++i)
            content[i] = char((i * 37 + i / 251) % 256);            // octets variés, zéros compris
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(content);
        }
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());

        m_server->handler = [this](const HttpRequest &request) {
            HttpAnswer answer;
            if (request.target.endsWith("/sync/assets")) {
                answer.status = 201;
                answer.body = QByteArray("{\"status\":\"upload\",\"upload_method\":\"PUT\",\"upload_url\":\"") + m_server->url().toLatin1()
                    + "/api/v1/uploads/intention-1?signature=sig\"}";
            } else if (request.target.startsWith("/api/v1/uploads/")) {
                answer.body = "{\"received_bytes\":307200}";
            } else if (request.target.endsWith("/complete")) {
                answer.body = "{\"status\":\"ready\"}";
            }
            return answer;
        };

        RemoteAsset asset;
        asset.id = "77777777-7777-4777-8777-777777777777";
        asset.name = "vidéo d'essai.bin";
        asset.kind = "other";
        asset.mime = "application/octet-stream";
        asset.size = content.size();
        asset.sha256 = sha;
        asset.source = "Fabriqué pour l'essai";
        asset.rightsStatus = "owned";

        CloudError error { "pending", 0, {} };
        AssetAnnouncement where;
        m_backend->announceAsset(m_link, asset, [&](const CloudError &e, const AssetAnnouncement &a) { error = e; where = a; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));
        QVERIFY(!where.present);
        QVERIFY(where.uploadUrl.endsWith("/api/v1/uploads/intention-1?signature=sig"));

        const HttpRequest announce = m_server->requests.constFirst();
        QCOMPARE(announce.method, QByteArray("POST"));
        const QJsonObject sent = QJsonDocument::fromJson(announce.body).object();
        QCOMPARE(sent.value("id").toString(), asset.id);
        QCOMPARE(sent.value("sha256").toString(), sha);
        QCOMPARE(sent.value("size").toInteger(), qint64(content.size()));
        QCOMPARE(sent.value("name").toString(), asset.name);
        QCOMPARE(sent.value("provenance").toObject().value("rights_status").toString(), QString("owned"));
        // L'annonce est signée comme toute requête de synchronisation, corps compris.
        const QByteArray message = HttpCloudBackend::signedMessage(kInstallation, "POST", QString::fromLatin1(announce.target),
                                                                   QString::fromLatin1(announce.header("X-Lyne-Timestamp")),
                                                                   QString::fromLatin1(announce.header("X-Lyne-Nonce")), announce.body);
        QVERIFY(EcdsaP256::verify(m_keys->publicKey("poste"), message, fromBase64url(announce.header("X-Lyne-Signature"))));

        error.code = "pending";
        m_backend->uploadAsset(m_link, where, path, asset.mime, [&](const CloudError &e) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QVERIFY2(error.ok(), qPrintable(error.message));
        const HttpRequest put = m_server->requests.at(1);
        QCOMPARE(put.method, QByteArray("PUT"));
        QCOMPARE(put.target, QByteArray("/api/v1/uploads/intention-1?signature=sig"));
        QCOMPARE(put.header("Content-Type"), QByteArray("application/octet-stream"));
        QCOMPARE(put.header("Content-Length"), QByteArray::number(content.size()));
        QVERIFY(put.body == content);                              // à l'octet près
        QVERIFY(!put.headers.contains("cookie"));

        error.code = "pending";
        m_backend->completeAsset(m_link, asset.id, [&](const CloudError &e) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY(error.ok());
        QVERIFY(m_server->requests.at(2).target.endsWith("/sync/assets/" + asset.id.toLatin1() + "/complete"));
        QVERIFY(!m_server->requests.at(2).header("X-Lyne-Signature").isEmpty());
    }

    void aMediaTheServerAlreadyHasIsNotSent()
    {
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = "{\"status\":\"present\",\"asset\":{}}";
            return answer;
        };
        RemoteAsset asset;
        asset.id = "77777777-7777-4777-8777-777777777777";
        asset.name = "x.png";
        asset.kind = "image";
        asset.mime = "image/png";
        asset.size = 10;
        asset.sha256 = QString(64, 'a');
        CloudError error { "pending", 0, {} };
        AssetAnnouncement where;
        m_backend->announceAsset(m_link, asset, [&](const CloudError &e, const AssetAnnouncement &a) { error = e; where = a; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY(error.ok());
        QVERIFY(where.present);
        // Sans droits précisés, le poste le dit plutôt que de laisser le champ vide.
        QCOMPARE(QJsonDocument::fromJson(m_server->requests.constFirst().body).object().value("provenance").toObject().value("rights_status").toString(),
                 QString("unknown"));

        // Refus du serveur : gardé avec son code.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.status = 409;
            answer.body = "{\"code\":\"asset_content_differs\",\"detail\":\"Un média publié ne change plus.\",\"status\":409}";
            return answer;
        };
        error.code = "pending";
        m_backend->announceAsset(m_link, asset, [&](const CloudError &e, const AssetAnnouncement &) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("asset_content_differs"));
        QVERIFY(!error.isTransient());
    }

    void aFileIsNeverSentAnywhereButToTheLinkedServer()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("fichier.bin");
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("contenu");
        }
        m_server->handler = [](const HttpRequest &) { return HttpAnswer(); };
        // Un serveur compromis ou mal réglé qui désignerait une autre adresse de dépôt : rien ne part.
        for (const char *elsewhere : { "https://autre.exemple.org/api/v1/uploads/x?signature=s", "http://127.0.0.1:9/api/v1/uploads/x?signature=s",
                                       "ftp://127.0.0.1/x", "" }) {
            AssetAnnouncement where;
            where.uploadUrl = elsewhere;
            CloudError error { "pending", 0, {} };
            m_backend->uploadAsset(m_link, where, path, "application/octet-stream", [&](const CloudError &e) { error = e; });
            QCOMPARE(error.code, QString("bad_response"));
        }
        // Fichier introuvable sur le poste : dit clairement, sans requête.
        AssetAnnouncement where;
        where.uploadUrl = m_server->url() + "/api/v1/uploads/x?signature=s";
        CloudError error { "pending", 0, {} };
        m_backend->uploadAsset(m_link, where, dir.filePath("absent.bin"), "application/octet-stream", [&](const CloudError &e) { error = e; });
        QCOMPARE(error.code, QString("file_unreadable"));
        QTest::qWait(100);
        QVERIFY(m_server->requests.isEmpty());

        // Dépôt refusé par le serveur (adresse expirée, par exemple) : rapporté.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.status = 403;
            answer.body = "{\"code\":\"upload_url_invalid\",\"detail\":\"Cette adresse est expirée.\",\"status\":403}";
            return answer;
        };
        error.code = "pending";
        m_backend->uploadAsset(m_link, where, path, "application/octet-stream", [&](const CloudError &e) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("upload_url_invalid"));
    }

    void aMediaIsReceivedAsAStreamAndItsFingerprintComputedOnTheWay()
    {
        QByteArray content(200 * 1024, Qt::Uninitialized);
        for (qsizetype i = 0; i < content.size(); ++i)
            content[i] = char((i * 13 + 7) % 256);
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
        const QByteArray info = "{\"id\":\"77777777-7777-4777-8777-777777777777\",\"name\":\"mire.png\",\"kind\":\"image\",\"mime\":\"image/png\","
                                "\"size\":204800,\"sha256\":\"" + sha.toLatin1() + "\",\"provenance\":{\"source\":\"Essai\",\"rights_status\":\"licensed\"},"
                                "\"status\":\"ready\"}";
        m_server->handler = [content, info](const HttpRequest &request) {
            HttpAnswer answer;
            if (request.target.endsWith("/content")) {
                answer.body = content;
                answer.contentType = "image/png";
            } else {
                answer.body = info;
            }
            return answer;
        };

        CloudError error { "pending", 0, {} };
        RemoteAsset asset;
        m_backend->fetchAssetInfo(m_link, "77777777-7777-4777-8777-777777777777", [&](const CloudError &e, const RemoteAsset &a) { error = e; asset = a; });
        QTRY_VERIFY(error.code != "pending");
        QVERIFY2(error.ok(), qPrintable(error.message));
        QCOMPARE(asset.name, QString("mire.png"));
        QCOMPARE(asset.size, qint64(204800));
        QCOMPARE(asset.sha256, sha);
        QCOMPARE(asset.rightsStatus, QString("licensed"));
        QCOMPARE(asset.source, QString("Essai"));

        QTemporaryDir dir;
        const QString target = dir.filePath("reçu.partiel");
        qint64 bytes = -1;
        QString received;
        error.code = "pending";
        m_backend->downloadAsset(m_link, asset.id, target, asset.size, [&](const CloudError &e, qint64 b, const QString &s) { error = e; bytes = b; received = s; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QVERIFY2(error.ok(), qPrintable(error.message));
        QCOMPARE(bytes, qint64(content.size()));
        QCOMPARE(received, sha);
        QFile file(target);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.readAll() == content);
        // La demande du contenu est signée, pour CE chemin.
        const HttpRequest download = m_server->requests.constLast();
        QVERIFY(download.target.endsWith("/sync/assets/" + asset.id.toLatin1() + "/content"));
        const QByteArray message = HttpCloudBackend::signedMessage(kInstallation, "GET", QString::fromLatin1(download.target),
                                                                   QString::fromLatin1(download.header("X-Lyne-Timestamp")),
                                                                   QString::fromLatin1(download.header("X-Lyne-Nonce")), {});
        QVERIFY(EcdsaP256::verify(m_keys->publicKey("poste"), message, fromBase64url(download.header("X-Lyne-Signature"))));
    }

    void aRefusedOrInterruptedReceptionLeavesNothingBehind()
    {
        QTemporaryDir dir;
        const QString target = dir.filePath("reçu.partiel");
        const QString id = "77777777-7777-4777-8777-777777777777";

        // Média annoncé mais pas encore arrivé sur le serveur.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.status = 409;
            answer.body = "{\"code\":\"asset_not_ready\",\"detail\":\"Son contenu n’est pas encore arrivé.\",\"status\":409}";
            return answer;
        };
        CloudError error { "pending", 0, {} };
        m_backend->downloadAsset(m_link, id, target, 100000, [&](const CloudError &e, qint64, const QString &) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("asset_not_ready"));
        QVERIFY(!QFile::exists(target));                           // le corps de l'erreur n'a pas été pris pour le fichier
        error.code = "pending";
        m_backend->fetchAssetInfo(m_link, id, [&](const CloudError &e, const RemoteAsset &) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("asset_not_ready"));

        // Réponse coupée en route : le serveur annonce plus qu'il n'envoie.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = QByteArray(4096, 'x');
            answer.declaredLength = 100000;
            answer.contentType = "application/octet-stream";
            return answer;
        };
        error.code = "pending";
        m_backend->downloadAsset(m_link, id, target, 100000, [&](const CloudError &e, qint64, const QString &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QCOMPARE(error.code, QString("network"));
        QVERIFY(error.isTransient());
        QVERIFY(!QFile::exists(target));

        // Le serveur envoie plus que la taille annoncée par la fiche : la réception est coupée, rien n'est gardé.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = QByteArray(300000, 'y');
            answer.contentType = "application/octet-stream";
            return answer;
        };
        error.code = "pending";
        m_backend->downloadAsset(m_link, id, target, 1000, [&](const CloudError &e, qint64, const QString &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QCOMPARE(error.code, QString("asset_too_long"));
        QVERIFY(!error.isTransient());
        QVERIFY(!QFile::exists(target));

        // Fiche incohérente : refusée plutôt que crue.
        m_server->handler = [](const HttpRequest &) {
            HttpAnswer answer;
            answer.body = "{\"id\":\"x\",\"name\":\"x\",\"size\":0,\"sha256\":\"court\"}";
            return answer;
        };
        error.code = "pending";
        m_backend->fetchAssetInfo(m_link, id, [&](const CloudError &e, const RemoteAsset &) { error = e; });
        QTRY_VERIFY(error.code != "pending");
        QCOMPARE(error.code, QString("bad_response"));

        // Dossier de réception inutilisable : dit clairement, sans requête.
        const qsizetype before = m_server->requests.size();
        error.code = "pending";
        m_backend->downloadAsset(m_link, id, dir.filePath("dossier/absent/fichier"), 100000, [&](const CloudError &e, qint64, const QString &) { error = e; });
        QCOMPARE(error.code, QString("file_unwritable"));
        QCOMPARE(m_server->requests.size(), before);
    }

private:
    std::unique_ptr<InstallationKeyStore> m_keys;
    std::unique_ptr<MiniHttpServer> m_server;
    std::unique_ptr<HttpCloudBackend> m_backend;
    SyncLink m_link;
};

QTEST_GUILESS_MAIN(CloudHttpTest)
#include "tst_cloud_http.moc"
