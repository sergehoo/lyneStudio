// Bout en bout : deux postes du vrai moteur de synchronisation, avec le vrai
// client HTTP, contre la vraie API Lyne Admin (Django, PostgreSQL).
//
// Lancé par tools/sync-e2e.sh, qui prépare une base jetable, un compte
// d'essai et le serveur de développement sur ce poste. Sans lui (variables
// LYNE_E2E_* absentes), l'essai est marqué « non essayé ».
//
// Le poste A garde sa clé dans un vrai trousseau (fichier à part) et passe
// par un relais qui peut couper la liaison ou perdre une réponse.

#include "cloud/CloudSync.h"
#include "cloud/HttpCloudBackend.h"
#include "cloud/InstallationKey.h"
#include "data/Library.h"
#include "presentation/ServiceDocument.h"
#include "support/AdminSession.h"
#include "support/Relay.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

using namespace lyne;
using namespace lyne::testing;

namespace {

QString textOf(const Service &service)
{
    return service.items.isEmpty() ? QString() : service.items.constFirst().title;
}

struct Station {
    Station(const QString &server, bool useKeychain)
        : serverUrl(server)
        , keychain(useKeychain)
    {
        openKeys();
        open();
    }

    void openKeys()
    {
        keys.reset();
        if (keychain)
            keys = InstallationKeyStore::temporaryKeychain(dir.filePath("poste.keychain"));
        if (!keys) {
            keychain = false;
            keys = InstallationKeyStore::memory();
        }
    }

    void open()
    {
        library = std::make_unique<Library>();
        QVERIFY2(library->open(dir.filePath("bibliotheque")), qPrintable(library->lastError()));
        document = std::make_unique<ServiceDocument>(library.get());
        backend = std::make_unique<HttpCloudBackend>(keys.get());
        backend->setTimeoutMs(8000);
        sync = std::make_unique<CloudSync>(library.get(), document.get(), backend.get(), keys.get());
        sync->setIntervals(0, 0, 0);
        sync->start();
    }

    // Arrêt puis relance du programme. La clé gardée dans le trousseau est relue depuis son fichier.
    void restart()
    {
        sync.reset();
        backend.reset();
        document.reset();
        library.reset();
        if (keychain)
            openKeys();
        open();
    }

    bool settle(int timeoutMs = 20000)
    {
        QElapsedTimer timer;
        timer.start();
        int quiet = 0;
        while (timer.elapsed() < timeoutMs) {
            QTest::qWait(5);
            quiet = sync->isBusy() || sync->isSigningIn() ? 0 : quiet + 1;
            if (quiet >= 8)
                return true;
        }
        return false;
    }

    bool link(const QString &email, const QString &password, const QString &organizationId, const QString &name)
    {
        sync->signIn(serverUrl, email, password);
        if (!settle() || !sync->isSignedIn())
            return false;
        sync->enroll(organizationId, name);
        return settle() && sync->isLinked();
    }

    QString create(const QString &name, const QString &text)
    {
        Service service;
        service.name = name;
        ServiceItem item;
        item.id = newId();
        item.kind = QStringLiteral("announcement");
        item.title = text;
        item.notes = QStringLiteral("Notes de régie : « guillemets », \\barre\\, tabulation\tet retour\nà la ligne, émoji 😀, grec αβγ.");
        Slide slide;
        slide.id = newId();
        slide.label = QStringLiteral("Couplet 1");
        slide.content = QJsonObject {
            { "text", text },
            { "x", 0.0001 }, { "y", 1e-7 }, { "largeur", 0.84 }, { "taille", 54.5 }, { "tiers", 1.0 / 3.0 },
            { "entier", 3 }, { "grand", qint64(9007199254740993) }, { "negatif", -12.75 }, { "zero", 0 },
            { "actif", true }, { "rien", QJsonValue() }, { "liste", QJsonArray { 1, 2.5, "trois", QJsonObject { { "z", 1 }, { "a", 2 } } } },
        };
        item.slides.append(slide);
        service.items.append(item);
        return library->saveService(service) ? service.id : QString();
    }

    bool edit(const QString &serviceId, const QString &text)
    {
        Service service = library->service(serviceId);
        service.items[0].title = text;
        return library->saveService(service);
    }

    bool publish(const QString &serviceId)
    {
        const QVariantMap answer = sync->publish(serviceId);
        if (!answer.value("ok").toBool())
            qWarning() << "publication refusée :" << answer.value("message").toString();
        return settle() && answer.value("ok").toBool();
    }

    bool cycle()
    {
        sync->syncNow();
        return settle();
    }

    QString state(const QString &serviceId) const { return sync->serviceStateOf(serviceId); }

    QString serverUrl;
    bool keychain = false;
    QTemporaryDir dir;
    std::unique_ptr<InstallationKeyStore> keys;
    std::unique_ptr<Library> library;
    std::unique_ptr<ServiceDocument> document;
    std::unique_ptr<HttpCloudBackend> backend;
    std::unique_ptr<CloudSync> sync;
};

} // namespace

class CloudE2eTest : public QObject
{
    Q_OBJECT

private:
    int revisionOnServer(const QString &showId)
    {
        const auto answer = m_admin->get(QStringLiteral("/api/v1/organizations/%1/shows/%2").arg(m_organization, showId));
        return answer.status == 200 ? answer.object().value("current_revision").toInt() : -answer.status;
    }

    QString titleOnServer(const QString &showId)
    {
        return m_admin->get(QStringLiteral("/api/v1/organizations/%1/shows/%2").arg(m_organization, showId)).object().value("title").toString();
    }

    QStringList auditActions()
    {
        QStringList actions;
        const QJsonArray events = m_admin->get(QStringLiteral("/api/v1/organizations/%1/audit?limit=200").arg(m_organization))
                                      .object().value("events").toArray();
        for (const QJsonValue &event : events)
            actions << event.toObject().value("action").toString() + ":" + event.toObject().value("outcome").toString();
        return actions;
    }

private slots:
    void initTestCase()
    {
        m_api = qEnvironmentVariable("LYNE_E2E_API_URL");
        m_email = qEnvironmentVariable("LYNE_E2E_EMAIL");
        m_password = qEnvironmentVariable("LYNE_E2E_PASSWORD");
        if (m_api.isEmpty() || m_email.isEmpty() || m_password.isEmpty())
            QSKIP("API d'essai non fournie (lancez tools/sync-e2e.sh) : non essayé.");

        m_admin = std::make_unique<AdminSession>(m_api);
        QVERIFY2(m_admin->login(m_email, m_password), "connexion du compte d'essai refusée");
        const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        const auto created = m_admin->post("/api/v1/organizations", { { "name", "Assemblée de bout en bout " + suffix }, { "slug", "e2e-" + suffix } });
        QCOMPARE(created.status, 201);
        m_organization = created.object().value("id").toString();
        const auto other = m_admin->post("/api/v1/organizations", { { "name", "Autre assemblée " + suffix }, { "slug", "autre-" + suffix } });
        QCOMPARE(other.status, 201);
        m_otherOrganization = other.object().value("id").toString();

        m_relay = std::make_unique<Relay>();
        m_relay->target = QUrl(m_api).port();
        QVERIFY(m_relay->listen());

        m_a = std::make_unique<Station>(m_relay->url(), true);    // passe par le relais ; clé dans un trousseau
        m_b = std::make_unique<Station>(m_api, false);            // parle directement à l'API
    }

    void aStationIsEnrolledByItsPublicKeyOnly()
    {
        QVERIFY2(m_a->link(m_email, m_password, m_organization, "Régie principale"), qPrintable(m_a->sync->enrollError()));
        QVERIFY2(m_b->link(m_email, m_password, m_organization, "Régie de secours"), qPrintable(m_b->sync->enrollError()));
        qInfo() << "Clé du poste A :" << m_a->keys->description() << "— clé du poste B :" << m_b->keys->description();

        // Le serveur connaît deux postes, par leur empreinte de clé publique ; il a refermé les sessions d'inscription.
        const QJsonArray installations = m_admin->get(QStringLiteral("/api/v1/organizations/%1/installations").arg(m_organization)).body.array();
        QCOMPARE(installations.size(), 2);
        QStringList fingerprints;
        for (const QJsonValue &installation : installations)
            fingerprints << installation.toObject().value("key_fingerprint").toString();
        QVERIFY(fingerprints.contains(m_a->sync->link().keyFingerprint));
        QVERIFY(fingerprints.contains(m_b->sync->link().keyFingerprint));
        if (m_a->keychain)
            QVERIFY(!m_a->keys->privateKeyIsExportable(m_a->sync->link().keyLabel));

        // Mauvais mot de passe : refus du vrai serveur, rien n'est inscrit.
        Station stranger(m_api, false);
        stranger.sync->signIn(m_api, m_email, "pas-le-bon-mot-de-passe");
        QVERIFY(stranger.settle());
        QVERIFY(!stranger.sync->isSignedIn());
        QVERIFY(!stranger.sync->enrollError().isEmpty());

        // Première synchronisation : signatures acceptées par le serveur, rien à recevoir.
        QVERIFY(m_a->cycle());
        QCOMPARE(m_a->sync->status(), QString("idle"));
        QVERIFY(m_b->cycle());
        QCOMPARE(m_b->sync->status(), QString("idle"));
    }

    void aServicePublishedHereArrivesThereIdentical()
    {
        m_show = m_a->create("Culte de Noël — veillée", "Lumière du matin");
        QVERIFY(!m_show.isEmpty());
        QVERIFY(m_a->publish(m_show));
        // Le serveur a accepté l'empreinte calculée par le poste : mêmes octets des deux côtés (nombres, accents, émoji).
        QCOMPARE(m_a->state(m_show), QString("synced"));
        QCOMPARE(revisionOnServer(m_show), 1);
        QCOMPARE(titleOnServer(m_show), QString("Culte de Noël — veillée"));

        QVERIFY(m_b->cycle());
        QVERIFY(m_b->library->hasService(m_show));
        QCOMPARE(CloudSync::manifestOf(m_b->library->service(m_show)), CloudSync::manifestOf(m_a->library->service(m_show)));
        QCOMPARE(m_b->state(m_show), QString("synced"));
        const QJsonObject content = m_b->library->service(m_show).items.constFirst().slides.constFirst().content;
        QCOMPARE(content.value("x").toDouble(), 0.0001);
        QCOMPARE(content.value("y").toDouble(), 1e-7);
        QCOMPARE(content.value("grand").toInteger(), qint64(9007199254740993));
        QVERIFY(m_b->library->service(m_show).items.constFirst().notes.contains(QString::fromUtf8("😀")));
    }

    void changesFlowBothWays()
    {
        QVERIFY(m_b->edit(m_show, "Lumière du matin (corrigé sur le poste de secours)"));
        QCOMPARE(m_b->state(m_show), QString("modified"));
        QVERIFY(m_b->publish(m_show));
        QCOMPARE(revisionOnServer(m_show), 2);

        QVERIFY(m_a->cycle());
        QCOMPARE(textOf(m_a->library->service(m_show)), QString("Lumière du matin (corrigé sur le poste de secours)"));
        QCOMPARE(m_a->state(m_show), QString("synced"));
        // Rien n'a été renvoyé pour autant : recevoir n'est pas publier.
        QCOMPARE(revisionOnServer(m_show), 2);
    }

    void aRealConflictOverwritesNothing()
    {
        QVERIFY(m_a->edit(m_show, "Version du poste principal"));
        QVERIFY(m_b->edit(m_show, "Version du poste de secours"));
        QVERIFY(m_a->publish(m_show));
        QCOMPARE(revisionOnServer(m_show), 3);

        // Le poste de secours part de la révision 2 : le serveur répond 409 et n'écrase rien.
        QVERIFY(m_b->sync->publish(m_show).value("ok").toBool());
        QVERIFY(m_b->settle());
        QCOMPARE(m_b->state(m_show), QString("conflict"));
        QCOMPARE(textOf(m_b->library->service(m_show)), QString("Version du poste de secours"));
        QCOMPARE(revisionOnServer(m_show), 3);
        QCOMPARE(m_b->sync->pendingCount(), 0);
        QVERIFY(auditActions().contains("sync.conflict:conflict"));

        // « Garder ma version » : publiée au-dessus de la révision 3, qui reste dans l'historique.
        QVERIFY(m_b->sync->keepMine(m_show).value("ok").toBool());
        QVERIFY(m_b->settle());
        QCOMPARE(m_b->state(m_show), QString("synced"));
        QCOMPARE(revisionOnServer(m_show), 4);
        QVERIFY(m_a->cycle());
        QCOMPARE(textOf(m_a->library->service(m_show)), QString("Version du poste de secours"));
    }

    void takingTheServerVersionKeepsMineAside()
    {
        QVERIFY(m_a->edit(m_show, "Version publiée par le poste principal"));
        QVERIFY(m_a->publish(m_show));
        QCOMPARE(revisionOnServer(m_show), 5);
        QVERIFY(m_b->edit(m_show, "Brouillon non publié du poste de secours"));

        QVERIFY(m_b->cycle());                                     // simple réception
        QCOMPARE(m_b->state(m_show), QString("conflict"));
        const int before = int(m_b->library->services().size());
        const QVariantMap taken = m_b->sync->takeTheirs(m_show);
        QVERIFY2(taken.value("ok").toBool(), qPrintable(taken.value("message").toString()));
        QCOMPARE(textOf(m_b->library->service(m_show)), QString("Version publiée par le poste principal"));
        QCOMPARE(m_b->state(m_show), QString("synced"));
        QCOMPARE(int(m_b->library->services().size()), before + 1);
        bool kept = false;
        for (const ServiceSummary &summary : m_b->library->services())
            kept = kept || textOf(m_b->library->service(summary.id)) == QStringLiteral("Brouillon non publié du poste de secours");
        QVERIFY(kept);
        QCOMPARE(revisionOnServer(m_show), 5);                     // rien n'est parti vers le serveur
    }

    void anAnswerLostOnTheWayNeverCreatesADuplicate()
    {
        QVERIFY(m_a->edit(m_show, "Envoyé, mais la réponse se perd"));
        m_relay->dropNextWriteAnswer = true;
        QVERIFY(m_a->sync->publish(m_show).value("ok").toBool());
        QVERIFY(m_a->settle());
        QCOMPARE(m_relay->dropped, 1);
        // Le serveur l'a bien appliquée…
        QCOMPARE(revisionOnServer(m_show), 6);
        // … mais le poste, qui n'a rien reçu, ne prétend rien.
        QCOMPARE(m_a->state(m_show), QString("queued"));
        QCOMPARE(m_a->sync->status(), QString("offline"));
        QCOMPARE(m_a->sync->pendingCount(), 1);

        // Représentée avec le même identifiant : le serveur la reconnaît et ne crée pas de révision 7.
        QVERIFY(m_a->cycle());
        QCOMPARE(m_a->state(m_show), QString("synced"));
        QCOMPARE(m_a->sync->pendingCount(), 0);
        QCOMPARE(revisionOnServer(m_show), 6);
        QVERIFY(m_b->cycle());
        QCOMPARE(textOf(m_b->library->service(m_show)), QString("Envoyé, mais la réponse se perd"));
    }

    void publicationsMadeOfflineLeaveWhenTheServerReturns()
    {
        m_relay->refuse = true;                                    // le serveur n'est plus joignable depuis le poste A
        const QString offlineShow = m_a->create("Préparé sans réseau", "Version hors ligne");
        QVERIFY(m_a->edit(m_show, "Corrigé sans réseau"));
        QVERIFY(m_a->sync->publish(offlineShow).value("ok").toBool());
        QVERIFY(m_a->sync->publish(m_show).value("ok").toBool());
        QVERIFY(m_a->settle());
        QCOMPARE(m_a->sync->status(), QString("offline"));
        QCOMPARE(m_a->sync->pendingCount(), 2);
        QCOMPARE(revisionOnServer(m_show), 6);
        QVERIFY(revisionOnServer(offlineShow) < 0);                // inconnu du serveur

        // Le poste s'arrête et repart, toujours sans réseau : la file et la clé (relue du trousseau) sont là.
        m_a->restart();
        QVERIFY(m_a->sync->isLinked());
        QCOMPARE(m_a->sync->pendingCount(), 2);
        QVERIFY(m_a->cycle());
        QCOMPARE(m_a->sync->status(), QString("offline"));

        m_relay->refuse = false;                                   // le réseau revient
        QVERIFY(m_a->cycle());
        QCOMPARE(m_a->sync->status(), QString("idle"));
        QCOMPARE(m_a->sync->pendingCount(), 0);
        QCOMPARE(revisionOnServer(offlineShow), 1);
        QCOMPARE(revisionOnServer(m_show), 7);
        QCOMPARE(m_a->state(offlineShow), QString("synced"));
        QVERIFY(m_b->cycle());
        QVERIFY(m_b->library->hasService(offlineShow));
        QCOMPARE(textOf(m_b->library->service(m_show)), QString("Corrigé sans réseau"));
    }

    void aLongQueueGoesThroughInOrder()
    {
        // Douze services préparés d'un coup, chacun publié puis révisé : tout arrive, une fois, dans l'ordre.
        QStringList ids;
        for (int i = 0; i < 12; ++i) {
            ids << m_b->create(QStringLiteral("Série %1").arg(i), QStringLiteral("v1"));
            QVERIFY(m_b->sync->publish(ids.constLast()).value("ok").toBool());
        }
        QVERIFY(m_b->settle());
        for (const QString &id : std::as_const(ids)) {
            QCOMPARE(revisionOnServer(id), 1);
            QVERIFY(m_b->edit(id, "v2"));
            QVERIFY(m_b->sync->publish(id).value("ok").toBool());
        }
        QVERIFY(m_b->settle());
        for (const QString &id : std::as_const(ids))
            QCOMPARE(revisionOnServer(id), 2);
        QVERIFY(m_a->cycle());
        for (const QString &id : std::as_const(ids))
            QCOMPARE(textOf(m_a->library->service(id)), QString("v2"));
        QCOMPARE(m_a->sync->attentionCount(), 0);
    }

    void membersSeeWhatStationsPublished()
    {
        const auto shows = m_admin->get(QStringLiteral("/api/v1/organizations/%1/shows?limit=100").arg(m_organization));
        QCOMPARE(shows.status, 200);
        QVERIFY(shows.object().value("results").toArray().size() >= 14);
        const QStringList actions = auditActions();
        QVERIFY(actions.contains("installation.enrolled:ok"));
        QVERIFY(actions.contains("sync.applied:ok"));
        // L'autre organisation du même compte n'a rien reçu.
        const auto others = m_admin->get(QStringLiteral("/api/v1/organizations/%1/shows").arg(m_otherOrganization));
        QCOMPARE(others.object().value("results").toArray().size(), 0);
    }

    void aStationCannotReachAnotherOrganisation()
    {
        // Signature parfaitement valide, mais pour une organisation qui n'est pas celle du poste.
        SyncLink foreign = m_b->sync->link();
        foreign.organizationId = m_otherOrganization;
        CloudError error { "pending", 0, {} };
        m_b->backend->fetchChanges(foreign, 0, 10, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QCOMPARE(error.code, QString("not_found"));
        QCOMPARE(error.httpStatus, 404);

        // Signée par une autre clé que celle inscrite : refusée.
        auto otherKeys = InstallationKeyStore::memory();
        QVERIFY(otherKeys->create("intrus"));
        HttpCloudBackend intruder(otherKeys.get());
        SyncLink forged = m_b->sync->link();
        forged.keyLabel = "intrus";
        error.code = "pending";
        intruder.fetchChanges(forged, 0, 10, [&](const CloudError &e, const ChangesPage &) { error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(error.code != "pending", 10000);
        QCOMPARE(error.code, QString("installation_not_authenticated"));
        QCOMPARE(error.httpStatus, 401);
    }

    void aRevokedStationIsRefusedAtOnceAndKeepsItsWork()
    {
        QVERIFY(m_a->edit(m_show, "Travail fait après la révocation"));
        const QString installation = m_a->sync->link().installationId;
        QCOMPARE(m_admin->remove(QStringLiteral("/api/v1/organizations/%1/installations/%2").arg(m_organization, installation)).status, 204);

        const int before = revisionOnServer(m_show);
        QVERIFY(m_a->sync->publish(m_show).value("ok").toBool());
        QVERIFY(m_a->settle());
        QCOMPARE(m_a->sync->status(), QString("revoked"));
        QCOMPARE(revisionOnServer(m_show), before);
        QCOMPARE(textOf(m_a->library->service(m_show)), QString("Travail fait après la révocation"));
        QVERIFY(!m_a->sync->publish(m_show).value("ok").toBool());

        // L'autre poste n'est pas concerné.
        QVERIFY(m_b->cycle());
        QCOMPARE(m_b->sync->status(), QString("idle"));

        // Délier détruit la clé, dans le trousseau aussi.
        const QString label = m_a->sync->link().keyLabel;
        QVERIFY(m_a->sync->unlink().value("ok").toBool());
        QVERIFY(!m_a->keys->contains(label));
        QVERIFY(m_a->library->hasService(m_show));
    }

private:
    QString m_api;
    QString m_email;
    QString m_password;
    QString m_organization;
    QString m_otherOrganization;
    QString m_show;
    std::unique_ptr<AdminSession> m_admin;
    std::unique_ptr<Relay> m_relay;
    std::unique_ptr<Station> m_a;
    std::unique_ptr<Station> m_b;
};

QTEST_GUILESS_MAIN(CloudE2eTest)
#include "tst_cloud_e2e.moc"
