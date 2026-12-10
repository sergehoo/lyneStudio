// Moteur de synchronisation avec Lyne Admin, essayé contre un faux serveur en
// mémoire qui applique les règles de l'API réelle. Les pannes sont
// provoquées : serveur injoignable, réponse perdue, poste révoqué.

#include "cloud/CloudSync.h"
#include "cloud/InstallationKey.h"
#include "data/Library.h"
#include "presentation/ServiceDocument.h"
#include "support/FakeCloud.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;
using namespace lyne::testing;

namespace {

Service makeService(const QString &name, const QString &text, const QString &id = QString())
{
    Service service;
    service.id = id;
    service.name = name;
    ServiceItem item;
    item.id = newId();
    item.kind = QStringLiteral("announcement");
    item.title = text;
    Slide slide;
    slide.id = newId();
    slide.label = QStringLiteral("1");
    slide.content = QJsonObject { { "text", text }, { "x", 0.0001 }, { "size", 54.5 } };
    item.slides.append(slide);
    service.items.append(item);
    return service;
}

QString textOf(const Service &service)
{
    return service.items.isEmpty() ? QString() : service.items.constFirst().title;
}

// Un poste d'essai : bibliothèque réelle dans un dossier temporaire, clé en mémoire, faux serveur.
struct Station {
    explicit Station(FakeCloudServer *server)
        : backend(server)
        , keys(InstallationKeyStore::memory())
    {
        open();
    }

    void open()
    {
        library = std::make_unique<Library>();
        QVERIFY2(library->open(dir.path()), qPrintable(library->lastError()));
        document = std::make_unique<ServiceDocument>(library.get());
        sync = std::make_unique<CloudSync>(library.get(), document.get(), &backend, keys.get());
        sync->setIntervals(0, 0, 0);  // seulement à la demande : les essais décident du moment
        sync->setOnAirProbe([this] { return onAir; });
        sync->start();
    }

    // Arrêt puis relance du programme : la base reste, tout le reste est reconstruit.
    void restart()
    {
        sync.reset();
        document.reset();
        library.reset();
        open();
    }

    bool settle(int timeoutMs = 4000)
    {
        QElapsedTimer timer;
        timer.start();
        int quiet = 0;
        while (timer.elapsed() < timeoutMs) {
            QTest::qWait(2);
            quiet = sync->isBusy() || sync->isSigningIn() ? 0 : quiet + 1;
            if (quiet >= 6)
                return true;
        }
        return false;
    }

    bool link(FakeCloudServer *server, const QString &name = QStringLiteral("Régie principale"))
    {
        sync->signIn(QStringLiteral("https://admin.exemple.org"), server->email, server->password);
        if (!settle() || !sync->isSignedIn())
            return false;
        sync->enroll(server->organizationId, name);
        return settle() && sync->isLinked();
    }

    QString create(const QString &name, const QString &text)
    {
        Service service = makeService(name, text);
        return library->saveService(service) ? service.id : QString();
    }

    bool edit(const QString &serviceId, const QString &text)
    {
        Service service = library->service(serviceId);
        service.items[0].title = text;
        service.items[0].slides[0].content.insert("text", text);
        return library->saveService(service);
    }

    bool publish(const QString &serviceId)
    {
        const bool ok = sync->publish(serviceId).value("ok").toBool();
        return settle() && ok;
    }

    bool cycle()
    {
        sync->syncNow();
        return settle();
    }

    QString state(const QString &serviceId) const { return sync->serviceStateOf(serviceId); }

    QVariantMap row(const QString &serviceId) const
    {
        for (const QVariant &entry : sync->services()) {
            if (entry.toMap().value("serviceId").toString() == serviceId)
                return entry.toMap();
        }
        return {};
    }

    QTemporaryDir dir;
    FakeCloudBackend backend;
    std::unique_ptr<InstallationKeyStore> keys;
    std::unique_ptr<Library> library;
    std::unique_ptr<ServiceDocument> document;
    std::unique_ptr<CloudSync> sync;
    bool onAir = false;
};

} // namespace

class CloudSyncTest : public QObject
{
    Q_OBJECT

private slots:
    // --- Lien ------------------------------------------------------------------------

    void aStationIsLinkedOnlyWhenTheOperatorAsks()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.sync->isAvailable());
        QVERIFY(!station.sync->isLinked());
        QCOMPARE(station.sync->status(), QString("unlinked"));
        QVERIFY(station.sync->services().isEmpty());

        const QString id = station.create("Culte", "Bienvenue");
        QVERIFY(!station.sync->publish(id).value("ok").toBool());
        station.sync->syncNow();
        QVERIFY(station.settle());
        // Sans lien, le poste ne parle à personne.
        QCOMPARE(station.backend.pushCalls + station.backend.fetchCalls + station.backend.signInCalls, 0);
        QCOMPARE(station.state(id), QString("local"));
    }

    void enrollmentNeedsASecureAddressAndAnAllowedAccount()
    {
        FakeCloudServer server;
        Station station(&server);

        // Adresse en clair vers le réseau : refusée avant tout échange.
        station.sync->signIn("http://admin.exemple.org", server.email, server.password);
        QVERIFY(station.settle());
        QVERIFY(station.sync->enrollError().contains("https://"));
        QCOMPARE(station.backend.signInCalls, 0);
        station.sync->signIn("ftp://admin.exemple.org", server.email, server.password);
        station.sync->signIn("https://utilisateur:secret@admin.exemple.org", server.email, server.password);
        station.sync->signIn("https://admin.exemple.org", server.email, "");
        QCOMPARE(station.backend.signInCalls, 0);

        // Mauvais mot de passe : rien n'est créé.
        station.sync->signIn("https://admin.exemple.org", server.email, "pas-le-bon");
        QVERIFY(station.settle());
        QVERIFY(!station.sync->isSignedIn());
        QVERIFY(station.sync->enrollError().contains("mot de passe"));

        // Compte sans le droit d'inscrire un poste : c'est dit, et l'inscription est refusée.
        server.canEnroll = false;
        station.sync->signIn("https://admin.exemple.org", server.email, server.password);
        QVERIFY(station.settle());
        QVERIFY(station.sync->isSignedIn());
        QCOMPARE(station.sync->organizations().size(), 1);
        QVERIFY(!station.sync->organizations().constFirst().toMap().value("canEnroll").toBool());
        QVERIFY(station.sync->enrollError().contains("administrateur"));
        station.sync->enroll(server.organizationId, "Régie");
        QVERIFY(station.settle());
        QVERIFY(!station.sync->isLinked());
        station.sync->cancelSignIn();
        QVERIFY(!station.sync->isSignedIn());

        // Compte autorisé : le poste est inscrit par sa clé publique.
        server.canEnroll = true;
        station.sync->signIn(" https://Admin.Exemple.org/ ", server.email, server.password);
        QVERIFY(station.settle());
        station.sync->enroll(server.organizationId, "");
        QVERIFY(!station.sync->isLinked());
        station.sync->enroll("une-autre-organisation", "Régie");
        QVERIFY(!station.sync->isLinked());
        station.sync->enroll(server.organizationId, "Régie principale");
        QVERIFY(station.settle());
        QVERIFY(station.sync->isLinked());
        QCOMPARE(station.sync->serverUrl(), QString("https://admin.exemple.org"));
        QCOMPARE(station.sync->organizationName(), server.organizationName);
        QCOMPARE(station.sync->installationName(), QString("Régie principale"));
        QVERIFY(!station.sync->isSignedIn());           // la session d'inscription est refermée
        QVERIFY(station.backend.signOutCalls >= 1);

        // Le serveur ne détient que la clé publique, celle de la clé gardée par le poste.
        const SyncLink link = station.sync->link();
        QCOMPARE(server.installations.value(link.installationId), station.keys->publicKey(link.keyLabel));
        QCOMPARE(station.sync->keyFingerprint().remove(' ').size(), 16);

        // Le mot de passe n'a été gardé nulle part sur le poste.
        station.restart();
        QVERIFY(station.sync->isLinked());
        QFile database(station.library->database().filePath());
        QVERIFY(database.open(QIODevice::ReadOnly));
        const QByteArray bytes = database.readAll();
        QVERIFY(!bytes.contains(server.password.toUtf8()));
        QVERIFY(!bytes.contains(server.email.toUtf8()));
        QFile wal(station.library->database().filePath() + "-wal");
        if (wal.open(QIODevice::ReadOnly))
            QVERIFY(!wal.readAll().contains(server.password.toUtf8()));

        // Déjà relié : pas de seconde inscription par-dessus.
        station.sync->signIn("https://admin.exemple.org", server.email, server.password);
        QVERIFY(station.sync->enrollError().contains("déjà relié"));
    }

    void aFailedEnrollmentLeavesNoKeyBehind()
    {
        FakeCloudServer server;
        Station station(&server);
        station.sync->signIn("https://admin.exemple.org", server.email, server.password);
        QVERIFY(station.settle());
        station.backend.online = false;
        station.sync->enroll(server.organizationId, "Régie");
        QVERIFY(station.settle());
        QVERIFY(!station.sync->isLinked());
        QVERIFY(!station.sync->enrollError().isEmpty());
        QVERIFY(server.installations.isEmpty());
        // Aucune clé orpheline : une nouvelle tentative repart de zéro et réussit.
        station.backend.online = true;
        station.sync->enroll(server.organizationId, "Régie");
        QVERIFY(station.settle());
        QVERIFY(station.sync->isLinked());
        QCOMPARE(server.installations.size(), 1);
    }

    // --- Publier ---------------------------------------------------------------------

    void publishingCreatesThenRevises()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte de Noël", "Bienvenue");
        QCOMPARE(station.state(id), QString("local"));
        QCOMPARE(station.row(id).value("stateLabel").toString(), QString("Sur ce poste seulement"));

        QVERIFY(station.publish(id));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(server.current(id).title, QString("Culte de Noël"));
        // Le serveur a reçu le contenu du poste, sans son état de direct.
        QVERIFY(!server.current(id).manifest.contains("status"));
        QCOMPARE(server.current(id).manifest, CloudSync::manifestOf(station.library->service(id)));
        QCOMPARE(station.sync->pendingCount(), 0);
        QCOMPARE(station.sync->status(), QString("idle"));

        // Republier sans changement : refusé, et rien ne part.
        const int pushes = station.backend.pushCalls;
        QVERIFY(!station.sync->publish(id).value("ok").toBool());
        QVERIFY(!station.row(id).value("canPublish").toBool());
        QVERIFY(station.settle());
        QCOMPARE(station.backend.pushCalls, pushes);

        // Passer en direct change l'état du service, pas son contenu : rien à publier.
        Service live = station.library->service(id);
        live.status = "live";
        QVERIFY(station.library->saveService(live));
        QCOMPARE(station.state(id), QString("synced"));

        // Une modification se voit, puis se publie comme révision 2 au-dessus de la 1.
        QVERIFY(station.edit(id, "Bienvenue à tous"));
        QCOMPARE(station.state(id), QString("modified"));
        QVERIFY(station.publish(id));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(server.revisionCount(id), 2);
        QCOMPARE(station.backend.pushed.constLast().constFirst().action, QString("revise"));
        QCOMPARE(station.backend.pushed.constLast().constFirst().baseRevision, 1);
        QCOMPARE(station.row(id).value("stateLabel").toString(), QString("Publié — révision 2"));
    }

    void offlinePublicationsWaitThenAreSentExactlyOnce()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");

        station.backend.online = false;
        QVERIFY(station.publish(id));                     // accepté : mis en file, pas « réussi »
        QCOMPARE(station.state(id), QString("queued"));
        QCOMPARE(station.sync->status(), QString("offline"));
        QCOMPARE(station.sync->pendingCount(), 1);
        QVERIFY(station.sync->statusText().contains("en attente"));
        QVERIFY(station.sync->chipText().contains("hors ligne"));
        QCOMPARE(server.revisionCount(id), 0);

        // Le poste s'arrête et repart : la publication est toujours dans la file.
        station.restart();
        QCOMPARE(station.sync->pendingCount(), 1);
        QCOMPARE(station.state(id), QString("queued"));
        QVERIFY(station.cycle());
        QCOMPARE(server.revisionCount(id), 0);

        // Le serveur revient : envoyée, une seule fois.
        station.backend.online = true;
        QVERIFY(station.cycle());
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Version 1"));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.sync->pendingCount(), 0);
        QCOMPARE(station.sync->status(), QString("idle"));
        QVERIFY(station.cycle());
        QCOMPARE(server.revisionCount(id), 1);
    }

    void aPublicationThatNeverLeftCanBeReplaced()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Brouillon");

        station.backend.hold = true;                       // un cycle occupe le poste (le serveur tarde à répondre)…
        station.sync->syncNow();
        QVERIFY(station.sync->publish(id).value("ok").toBool());   // … pendant lequel on publie
        QVERIFY(station.edit(id, "Version corrigée"));
        QVERIFY(station.sync->publish(id).value("ok").toBool());   // puis on corrige avant qu'elle parte
        QCOMPARE(station.sync->pendingCount(), 1);
        station.backend.release();
        QVERIFY(station.settle());
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Version corrigée"));
        QCOMPARE(station.state(id), QString("synced"));
    }

    void aLostAnswerNeverCreatesASecondRevision()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");

        // Le serveur applique la publication, mais sa réponse se perd en route.
        station.backend.loseNextPushAnswer = true;
        QVERIFY(station.publish(id));
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(station.state(id), QString("queued"));     // le poste n'affirme rien : il ne sait pas
        QCOMPARE(station.sync->pendingCount(), 1);

        // Elle est représentée telle quelle, avec le même identifiant : le serveur la reconnaît.
        QVERIFY(station.cycle());
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.sync->pendingCount(), 0);
        QCOMPARE(station.backend.pushed.at(0).constFirst().operationId, station.backend.pushed.at(1).constFirst().operationId);
        QCOMPARE(station.backend.pushed.at(0).constFirst().manifest, station.backend.pushed.at(1).constFirst().manifest);

        // Même chose quand le poste a continué de travailler entre-temps : la suite part au-dessus, sans doublon.
        QVERIFY(station.edit(id, "Version 2"));
        station.backend.loseNextPushAnswer = true;
        QVERIFY(station.publish(id));
        QVERIFY(station.edit(id, "Version 3"));
        QVERIFY(station.sync->publish(id).value("ok").toBool());
        QVERIFY(station.settle());
        QCOMPARE(server.revisionCount(id), 3);
        QCOMPARE(textOf(Service::fromJson(server.shows.value(id).at(1).manifest)), QString("Version 2"));
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Version 3"));
        QCOMPARE(station.state(id), QString("synced"));
    }

    void aSecondPublicationWaitsForTheAnswerToTheFirst()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");

        station.backend.hold = true;
        QVERIFY(station.sync->publish(id).value("ok").toBool());   // partie, réponse en attente
        QTest::qWait(20);
        QVERIFY(station.edit(id, "Version 2"));
        const QVariantMap second = station.sync->publish(id);
        QVERIFY(second.value("ok").toBool());
        QVERIFY(second.value("message").toString().contains("aussitôt après"));
        QCOMPARE(station.sync->pendingCount(), 1);            // la première n'est pas remplacée : son sort est inconnu
        station.backend.release();
        QVERIFY(station.settle());
        QCOMPARE(server.revisionCount(id), 2);
        QCOMPARE(textOf(Service::fromJson(server.shows.value(id).at(0).manifest)), QString("Version 1"));
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Version 2"));
        QCOMPARE(station.state(id), QString("synced"));
    }

    // --- Recevoir -----------------------------------------------------------------------

    void servicesPublishedElsewhereAreReceived()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = newId();
        const Service remote = makeService("Culte du soir", "Préparé sur un autre poste", id);
        server.publishFromElsewhere(id, CloudSync::manifestOf(remote), "Culte du soir");

        QSignalSpy notices(station.sync.get(), &CloudSync::notice);
        QVERIFY(station.cycle());
        const Service received = station.library->service(id);
        QCOMPARE(received.id, id);                                  // même identifiant sur tous les postes
        QCOMPARE(received.name, QString("Culte du soir"));
        QCOMPARE(textOf(received), QString("Préparé sur un autre poste"));
        QCOMPARE(received.status, QString("preparation"));
        QCOMPARE(station.state(id), QString("synced"));
        QVERIFY(notices.count() >= 1);

        // Rien n'est redemandé ni réimporté ensuite.
        const int revision = station.library->service(id).revision;
        QVERIFY(station.cycle());
        QCOMPARE(station.library->service(id).revision, revision);
        QCOMPARE(station.library->services().size(), 1);

        // Un long fil arrive par pages, sans rien sauter, et le curseur survit à un redémarrage.
        for (int i = 0; i < 120; ++i) {
            const QString other = newId();
            server.publishFromElsewhere(other, CloudSync::manifestOf(makeService(QString("Service %1").arg(i), "x", other)));
        }
        QVERIFY(station.cycle());
        QCOMPARE(station.library->services().size(), 121);
        QCOMPARE(station.sync->link().cursor, qint64(121));
        const int fetches = station.backend.fetchCalls;
        station.restart();
        QCOMPARE(station.sync->link().cursor, qint64(121));
        QVERIFY(station.cycle());
        QCOMPARE(station.backend.fetchCalls, fetches + 1);           // une seule page, vide
        QCOMPARE(station.library->services().size(), 121);
    }

    void anUntouchedServiceFollowsTheServer()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        Service local = station.library->service(id);
        local.status = "done";
        QVERIFY(station.library->saveService(local));

        Service changed = station.library->service(id);
        changed.items[0].title = "Version 2, corrigée ailleurs";
        server.publishFromElsewhere(id, CloudSync::manifestOf(changed));
        QVERIFY(station.cycle());
        // Service fermé et non modifié ici : il suit, et garde son état propre à ce poste.
        QCOMPARE(textOf(station.library->service(id)), QString("Version 2, corrigée ailleurs"));
        QCOMPARE(station.library->service(id).status, QString("done"));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.row(id).value("stateLabel").toString(), QString("Publié — révision 2"));
    }

    void theOpenServiceIsNeverReplacedBehindTheOperator()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        QVERIFY(station.document->open(id));

        Service changed = station.library->service(id);
        changed.items[0].title = "Version 2, venue du serveur";
        server.publishFromElsewhere(id, CloudSync::manifestOf(changed));
        QVERIFY(station.cycle());

        // Reçue, gardée à côté, mais le service ouvert n'a pas bougé.
        QCOMPARE(textOf(station.document->service()), QString("Version 1"));
        QCOMPARE(textOf(station.library->service(id)), QString("Version 1"));
        QCOMPARE(station.state(id), QString("update"));
        QCOMPARE(station.sync->attentionCount(), 1);
        QVERIFY(station.row(id).value("canApply").toBool());
        QVERIFY(!station.sync->publish(id).value("ok").toBool());

        // À l'antenne : pas maintenant.
        station.onAir = true;
        QVERIFY(!station.row(id).value("canApply").toBool());
        const QVariantMap refused = station.sync->applyUpdate(id);
        QVERIFY(!refused.value("ok").toBool());
        QVERIFY(refused.value("message").toString().contains("antenne"));
        QCOMPARE(textOf(station.document->service()), QString("Version 1"));

        // Hors antenne, sur demande : appliquée au service ouvert… et annulable.
        station.onAir = false;
        QVERIFY(station.sync->applyUpdate(id).value("ok").toBool());
        QCOMPARE(textOf(station.document->service()), QString("Version 2, venue du serveur"));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.sync->attentionCount(), 0);
        QVERIFY(station.document->undo());
        QCOMPARE(textOf(station.document->service()), QString("Version 1"));
        QCOMPARE(station.state(id), QString("modified"));          // l'annulation est une modification locale comme une autre
    }

    // --- Conflits ----------------------------------------------------------------------

    void aConflictOnPublishOverwritesNothing()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));

        // Pendant que ce poste modifie le service, un autre publie la révision 2.
        QVERIFY(station.edit(id, "Ma version, faite hors ligne"));
        Service theirs = station.library->service(id);
        theirs.items[0].title = "Leur version";
        server.publishFromElsewhere(id, CloudSync::manifestOf(theirs));

        QVERIFY(station.sync->publish(id).value("ok").toBool());
        QVERIFY(station.settle());
        QCOMPARE(station.state(id), QString("conflict"));
        QCOMPARE(station.sync->attentionCount(), 1);
        // Rien n'a été écrasé, ni ici ni sur le serveur.
        QCOMPARE(textOf(station.library->service(id)), QString("Ma version, faite hors ligne"));
        QCOMPARE(server.revisionCount(id), 2);
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Leur version"));
        // La révision du serveur est arrivée dans le même cycle, gardée à côté.
        QVERIFY(station.row(id).value("hasRemoteContent").toBool());
        QCOMPARE(station.row(id).value("remoteRevision").toInt(), 2);
        QCOMPARE(station.sync->pendingCount(), 0);
        QVERIFY(!station.sync->publish(id).value("ok").toBool());     // pas de publication tant que ce n'est pas tranché

        // « Garder ma version » : elle devient la révision 3, au-dessus de la leur, qui reste dans l'historique.
        QVERIFY(station.sync->keepMine(id).value("ok").toBool());
        QVERIFY(station.settle());
        QCOMPARE(server.revisionCount(id), 3);
        QCOMPARE(textOf(Service::fromJson(server.shows.value(id).at(1).manifest)), QString("Leur version"));
        QCOMPARE(textOf(Service::fromJson(server.current(id).manifest)), QString("Ma version, faite hors ligne"));
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.sync->attentionCount(), 0);
    }

    void aConflictSeenWhileReceivingKeepsMyVersionAsideIfITakeTheirs()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));

        QVERIFY(station.edit(id, "Ma version, pas encore publiée"));
        Service theirs = station.library->service(id);
        theirs.name = "Culte (titre changé ailleurs)";
        theirs.items[0].title = "Leur version";
        server.publishFromElsewhere(id, CloudSync::manifestOf(theirs), theirs.name);

        QVERIFY(station.cycle());                                   // simple réception, sans publication
        QCOMPARE(station.state(id), QString("conflict"));
        QCOMPARE(textOf(station.library->service(id)), QString("Ma version, pas encore publiée"));
        QCOMPARE(station.row(id).value("remoteTitle").toString(), QString("Culte (titre changé ailleurs)"));

        // À l'antenne, on ne tranche pas.
        QVERIFY(station.document->open(id));
        station.onAir = true;
        QVERIFY(!station.sync->takeTheirs(id).value("ok").toBool());
        QCOMPARE(station.library->services().size(), 1);
        station.onAir = false;

        const QVariantMap taken = station.sync->takeTheirs(id);
        QVERIFY2(taken.value("ok").toBool(), qPrintable(taken.value("message").toString()));
        QCOMPARE(textOf(station.library->service(id)), QString("Leur version"));
        QCOMPARE(station.library->service(id).name, QString("Culte (titre changé ailleurs)"));
        QCOMPARE(textOf(station.document->service()), QString("Leur version"));
        QCOMPARE(station.state(id), QString("synced"));
        // Ma version n'est pas perdue : elle est devenue un service à part, propre à ce poste.
        QCOMPARE(station.library->services().size(), 2);
        QString copyId;
        for (const ServiceSummary &summary : station.library->services()) {
            if (summary.id != id)
                copyId = summary.id;
        }
        QVERIFY(station.library->service(copyId).name.contains("ma version"));
        QCOMPARE(textOf(station.library->service(copyId)), QString("Ma version, pas encore publiée"));
        QCOMPARE(station.state(copyId), QString("local"));
        QCOMPARE(server.revisionCount(id), 2);                       // rien n'est parti vers le serveur
        QCOMPARE(server.shows.size(), 1);
    }

    void theSameContentOnBothSidesIsNotAConflict()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        QVERIFY(station.edit(id, "Même correction des deux côtés"));
        server.publishFromElsewhere(id, CloudSync::manifestOf(station.library->service(id)));
        QVERIFY(station.cycle());
        QCOMPARE(station.state(id), QString("synced"));
        QCOMPARE(station.sync->attentionCount(), 0);
        QCOMPARE(station.row(id).value("stateLabel").toString(), QString("Publié — révision 2"));
    }

    // --- Refus, révocation, suppression, retrait ---------------------------------------

    void refusedPublicationsAreReportedAndNothingIsLost()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        server.foreignShows.insert(id);   // l'identifiant est pris par une autre organisation

        QSignalSpy notices(station.sync.get(), &CloudSync::notice);
        QVERIFY(station.publish(id));
        QCOMPARE(station.state(id), QString("rejected"));
        QVERIFY(station.row(id).value("detail").toString().contains("existe déjà ailleurs"));
        QCOMPARE(station.sync->pendingCount(), 0);                  // le refus est définitif : pas de renvoi en boucle
        QCOMPARE(textOf(station.library->service(id)), QString("Version 1"));
        QCOMPARE(server.revisionCount(id), 0);
        QVERIFY(notices.count() >= 1);
        const int pushes = station.backend.pushCalls;
        QVERIFY(station.cycle());
        QCOMPARE(station.backend.pushCalls, pushes);

        QVERIFY(station.sync->dismissRejection(id).value("ok").toBool());
        QCOMPARE(station.state(id), QString("local"));
        // L'obstacle levé, la publication repart normalement.
        server.foreignShows.clear();
        QVERIFY(station.publish(id));
        QCOMPARE(station.state(id), QString("synced"));

        // Un service trop volumineux est refusé sur place, avant tout envoi.
        Service huge = makeService("Énorme", QString(CloudSync::kManifestMaxBytes + 10, QChar('x')));
        QVERIFY(station.library->saveService(huge));
        const QVariantMap answer = station.sync->publish(huge.id);
        QVERIFY(!answer.value("ok").toBool());
        QVERIFY(answer.value("message").toString().contains("volumineux"));
        QCOMPARE(station.sync->pendingCount(), 0);
    }

    void aRevokedStationStopsQuietlyAndKeepsItsWork()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        QVERIFY(station.edit(id, "Version 2"));

        server.revoked.insert(station.sync->link().installationId);
        QSignalSpy notices(station.sync.get(), &CloudSync::notice);
        QVERIFY(station.sync->publish(id).value("ok").toBool());
        QVERIFY(station.settle());
        QCOMPARE(station.sync->status(), QString("revoked"));
        QVERIFY(station.sync->statusText().contains("révoqué"));
        QVERIFY(notices.count() >= 1);
        QCOMPARE(server.revisionCount(id), 1);
        // Son travail est intact, et il cesse d'interroger le serveur.
        QCOMPARE(textOf(station.library->service(id)), QString("Version 2"));
        const int calls = station.backend.pushCalls + station.backend.fetchCalls;
        QVERIFY(station.cycle());
        QVERIFY(!station.sync->publish(id).value("ok").toBool());
        QCOMPARE(station.backend.pushCalls + station.backend.fetchCalls, calls);
        QVERIFY(!station.row(id).value("canPublish").toBool());
        // L'état survit au redémarrage : pas de nouvelle tentative en boucle.
        station.restart();
        QCOMPARE(station.sync->status(), QString("revoked"));
        // Il peut toujours se délier proprement.
        QVERIFY(station.sync->unlink().value("ok").toBool());
        QVERIFY(!station.sync->isLinked());
    }

    void otherRefusalsAreShownAndTheQueueIsKept()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");

        station.backend.forcedError = { "clock_skew", 401, "L'horloge du poste s'écarte de plus de cinq minutes de celle du serveur." };
        QVERIFY(station.publish(id));
        QCOMPARE(station.sync->status(), QString("error"));
        QVERIFY(station.sync->statusText().contains("horloge"));
        QCOMPARE(station.sync->pendingCount(), 1);
        QCOMPARE(station.state(id), QString("queued"));

        station.backend.forcedError = {};
        QVERIFY(station.cycle());
        QCOMPARE(station.sync->status(), QString("idle"));
        QCOMPARE(server.revisionCount(id), 1);
        QCOMPARE(station.state(id), QString("synced"));
    }

    void aServiceDeletedHereDoesNotComeBack()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        const Service before = station.library->service(id);

        QVERIFY(station.library->deleteService(id));
        Service changed = before;
        changed.items[0].title = "Version 2 d'ailleurs";
        server.publishFromElsewhere(id, CloudSync::manifestOf(changed));
        QVERIFY(station.cycle());
        QVERIFY(!station.library->hasService(id));
        QCOMPARE(station.sync->attentionCount(), 0);
        // Le serveur, lui, garde tout.
        QCOMPARE(server.revisionCount(id), 2);
    }

    void unlinkingDestroysTheKeyAndKeepsTheServices()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QString id = station.create("Culte", "Version 1");
        QVERIFY(station.publish(id));
        const QString label = station.sync->link().keyLabel;
        QVERIFY(station.keys->contains(label));
        station.backend.online = false;
        QVERIFY(station.edit(id, "Version 2"));
        QVERIFY(station.publish(id));
        QCOMPARE(station.sync->pendingCount(), 1);

        const QVariantMap answer = station.sync->unlink();
        QVERIFY(answer.value("ok").toBool());
        QVERIFY(answer.value("message").toString().contains("révoquer"));
        QVERIFY(!station.sync->isLinked());
        QVERIFY(!station.keys->contains(label));
        QCOMPARE(station.sync->pendingCount(), 0);
        QCOMPARE(textOf(station.library->service(id)), QString("Version 2"));
        QCOMPARE(station.state(id), QString("local"));
        station.restart();
        QVERIFY(!station.sync->isLinked());

        // Relié de nouveau (nouvelle clé) : ce qui est déjà identique s'aligne, ce qui diffère est signalé.
        station.backend.online = true;
        const QString other = station.create("Autre culte", "Identique des deux côtés");
        server.publishFromElsewhere(other, CloudSync::manifestOf(station.library->service(other)));
        QVERIFY(station.link(&server, "Régie réinscrite"));
        QVERIFY(station.cycle());
        QCOMPARE(server.installations.size(), 2);
        QCOMPARE(station.state(other), QString("synced"));
        QCOMPARE(station.state(id), QString("conflict"));            // version 2 ici, révision 1 sur le serveur
        QCOMPARE(textOf(station.library->service(id)), QString("Version 2"));
        QVERIFY(station.sync->keepMine(id).value("ok").toBool());
        QVERIFY(station.settle());
        QCOMPARE(server.revisionCount(id), 2);
        QCOMPARE(station.state(id), QString("synced"));
    }

    void aStationWithoutProtectedKeyStorageDoesNotSynchronise()
    {
        // Magasin indisponible (plateforme sans implémentation) : simulé par l'absence de magasin.
        FakeCloudServer server;
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.path()));
        ServiceDocument document(&library);
        FakeCloudBackend backend(&server);
        CloudSync sync(&library, &document, &backend, nullptr);
        QVERIFY(!sync.isAvailable());
        QVERIFY(!sync.unavailableReason().isEmpty());
        sync.signIn("https://admin.exemple.org", server.email, server.password);
        QCOMPARE(backend.signInCalls, 0);
        QVERIFY(!sync.enrollError().isEmpty());
    }
};

QTEST_GUILESS_MAIN(CloudSyncTest)
#include "tst_cloud_sync.moc"
