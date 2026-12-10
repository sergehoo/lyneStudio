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
#include <QTimer>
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
        sync->setDisplayAsleepProbe([this] { return displayAsleep; });
        if (!realVerifier) {
            // Contrôle de lecture simulé : les essais décident si ce poste « sait lire » le média reçu.
            sync->setMediaVerifier([this](const QString &path, std::function<void(const MediaProbeResult &)> done) {
                ++verifications;
                MediaProbeResult result;
                result.ok = verifierAccepts;
                result.path = path;
                result.kind = verifierAccepts ? QStringLiteral("image") : QString();
                result.error = QStringLiteral("Format non pris en charge sur ce poste (essai).");
                QTimer::singleShot(0, sync.get(), [done, result] { done(result); });
            });
        }
        sync->start();
    }

    // Ajoute un média à la bibliothèque du poste, comme un fichier importé par référence.
    QString addMedia(const QString &fileName, const QByteArray &content, const QString &kind = QStringLiteral("image"))
    {
        QDir().mkpath(dir.filePath("originaux"));
        const QString path = dir.filePath("originaux/" + fileName);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(content) != content.size())
            return {};
        file.close();
        MediaAsset asset;
        asset.name = QFileInfo(fileName).completeBaseName();
        asset.kind = kind;
        asset.path = path;
        asset.size = content.size();
        asset.provenance.source = QStringLiteral("Fabriqué pour l'essai");
        asset.provenance.rightsStatus = QStringLiteral("owned");
        return library->saveMedia(asset) ? asset.id : QString();
    }

    // Un service dont un élément et un fond citent des médias.
    QString createWithMedia(const QString &name, const QStringList &mediaIds)
    {
        Service service = makeService(name, QStringLiteral("Avec médias"));
        for (const QString &mediaId : mediaIds) {
            ServiceItem item;
            item.id = newId();
            item.kind = QStringLiteral("media");
            item.title = QStringLiteral("Média");
            item.payload = QJsonObject { { "mediaId", mediaId } };
            Slide slide;
            slide.id = newId();
            slide.content = QJsonObject { { "background", QJsonObject { { "mediaId", mediaId } } } };
            item.slides.append(slide);
            service.items.append(item);
        }
        return library->saveService(service) ? service.id : QString();
    }

    QByteArray fileOf(const QString &mediaId) const
    {
        QFile file(library->mediaAsset(mediaId).path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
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
    bool displayAsleep = false;
    bool verifierAccepts = true;
    bool realVerifier = false;
    int verifications = 0;
};

QByteArray bytesOf(int size, int seed)
{
    QByteArray bytes(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        bytes[i] = char((i * 31 + seed * 7 + i / 97) % 256);
    return bytes;
}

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

    // --- Médias ------------------------------------------------------------------------

    void mediaTravelWithTheServiceThatCitesThem()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QByteArray image = bytesOf(40000, 1);
        const QByteArray video = bytesOf(250000, 2);
        const QString imageId = a.addMedia("fond d'accueil.png", image);
        const QString videoId = a.addMedia("annonce.mp4", video, "video");
        const QString service = a.createWithMedia("Culte avec médias", { imageId, videoId });
        QCOMPARE(CloudSync::mediaOf(a.library->service(service)), QStringList({ imageId, videoId }));
        QCOMPARE(a.row(service).value("mediaNote").toString(), QString("2 média(s)"));

        QVERIFY(a.publish(service));
        QCOMPARE(a.state(service), QString("synced"));
        // Les fichiers sont déposés AVANT que le service ne soit publié.
        const qsizetype push = a.backend.calls.indexOf("push");
        QVERIFY(a.backend.calls.indexOf("upload:" + imageId) >= 0 && a.backend.calls.indexOf("upload:" + imageId) < push);
        QVERIFY(a.backend.calls.indexOf("upload:" + videoId) >= 0 && a.backend.calls.indexOf("upload:" + videoId) < push);
        // Le serveur a les fichiers à l'octet près, sous l'identifiant que cite le service.
        QVERIFY(server.assets.value(imageId).ready && server.assets.value(videoId).ready);
        QVERIFY(server.assets.value(imageId).content == image);
        QVERIFY(server.assets.value(videoId).content == video);
        QCOMPARE(server.assets.value(imageId).info.name, QString("fond d'accueil.png"));
        QCOMPARE(server.assets.value(videoId).info.kind, QString("video"));
        QCOMPARE(server.assets.value(imageId).info.rightsStatus, QString("owned"));
        QCOMPARE(a.sync->store().mediaState(imageId).state, QString("uploaded"));

        // Republier après une modification du déroulé : les médias, inchangés, ne repartent pas.
        const int announces = a.backend.announceCalls;
        QVERIFY(a.edit(service, "Déroulé corrigé"));
        QVERIFY(a.publish(service));
        QCOMPARE(a.backend.announceCalls, announces);
        QCOMPARE(a.backend.uploadCalls, 2);

        // L'autre poste reçoit le service, puis ses médias, sous les mêmes identifiants.
        QSignalSpy notices(b.sync.get(), &CloudSync::notice);
        QVERIFY(b.cycle());
        QVERIFY(b.library->hasService(service));
        const MediaAsset received = b.library->mediaAsset(imageId);
        QCOMPARE(received.id, imageId);
        QCOMPARE(received.name, QString("fond d'accueil"));
        QVERIFY(received.managed);
        QVERIFY(received.path.startsWith(b.library->mediaDirectory()));
        QCOMPARE(received.provenance.rightsStatus, QString("owned"));
        QCOMPARE(received.provenance.source, QString("Fabriqué pour l'essai"));
        QVERIFY(b.fileOf(imageId) == image);
        QVERIFY(b.fileOf(videoId) == video);
        QCOMPARE(b.verifications, 2);                                // chaque média reçu passe le contrôle de lecture
        QCOMPARE(b.sync->store().mediaState(videoId).state, QString("downloaded"));
        QVERIFY(!b.row(service).value("mediaWarning").toBool());
        QVERIFY(notices.count() >= 1);
        // Rien ne traîne dans le dossier de réception, et rien n'est redemandé ensuite.
        QVERIFY(QDir(b.library->mediaDirectory() + "/.reception").entryList(QDir::Files).isEmpty());
        const int downloads = b.backend.downloadCalls;
        QVERIFY(b.cycle());
        QCOMPARE(b.backend.downloadCalls, downloads);
        QCOMPARE(b.backend.assetInfoCalls, 2);
    }

    void aMediaTheServerAlreadyHasIsNotSentAgainByAnotherStation()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString media = a.addMedia("mire.png", bytesOf(20000, 3));
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));
        QVERIFY(b.cycle());
        // Le poste B modifie le service et le republie : il a reçu ce média, il ne le renvoie pas.
        QVERIFY(b.edit(service, "Corrigé sur l'autre poste"));
        QVERIFY(b.publish(service));
        QCOMPARE(b.backend.announceCalls, 0);
        QCOMPARE(b.backend.uploadCalls, 0);
        QCOMPARE(server.revisionCount(service), 2);

        // Un poste qui a le même fichier sous le même identifiant sans l'avoir reçu d'ici (paquet .lyne-show) :
        // il l'annonce, le serveur répond qu'il l'a déjà, rien n'est envoyé.
        Station c(&server);
        QVERIFY(c.link(&server, "Troisième régie"));
        QDir().mkpath(c.dir.filePath("originaux"));
        QFile copy(c.dir.filePath("originaux/mire.png"));
        QVERIFY(copy.open(QIODevice::WriteOnly));
        copy.write(bytesOf(20000, 3));
        copy.close();
        MediaAsset same;
        same.id = media;
        same.name = "mire";
        same.kind = "image";
        same.path = copy.fileName();
        QVERIFY(c.library->saveMedia(same));
        QVERIFY(c.cycle());
        QVERIFY(c.edit(service, "Corrigé sur le troisième poste"));
        QVERIFY(c.publish(service));
        QCOMPARE(c.backend.announceCalls, 1);
        QCOMPARE(c.backend.uploadCalls, 0);
        QCOMPARE(c.sync->store().mediaState(media).state, QString("uploaded"));
    }

    void aPublishedMediaNeverChangesAndTheOperatorIsTold()
    {
        FakeCloudServer server;
        Station station(&server);
        QVERIFY(station.link(&server));
        const QByteArray original = bytesOf(30000, 4);
        const QString media = station.addMedia("logo.png", original);
        const QString service = station.createWithMedia("Culte", { media });
        QVERIFY(station.publish(service));

        // Le fichier est remplacé sur le poste sous la même fiche (relié à un autre fichier, par exemple).
        QTest::qWait(20);
        QFile file(station.library->mediaAsset(media).path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(bytesOf(31000, 5));
        file.close();
        QVERIFY(station.edit(service, "Avec le nouveau logo"));
        QSignalSpy notices(station.sync.get(), &CloudSync::notice);
        QVERIFY(station.publish(service));
        // Le service est publié ; le média du serveur reste celui d'origine, et le poste le dit.
        QCOMPARE(server.revisionCount(service), 2);
        QVERIFY(server.assets.value(media).content == original);
        QCOMPARE(station.sync->store().mediaState(media).state, QString("differs"));
        QVERIFY(station.row(service).value("mediaWarning").toBool());
        QVERIFY(station.row(service).value("mediaNote").toString().contains("non envoyé"));
        bool told = false;
        for (const QList<QVariant> &notice : notices)
            told = told || notice.at(1).toString().contains("ne change plus");
        QVERIFY(told);
        // Tant que le fichier ne change pas de nouveau, le serveur n'est pas redemandé à chaque publication.
        const int announces = station.backend.announceCalls;
        QVERIFY(station.edit(service, "Autre correction"));
        QVERIFY(station.publish(service));
        QCOMPARE(station.backend.announceCalls, announces);
    }

    void aMediaTooLargeOrMissingNeverBlocksTheService()
    {
        FakeCloudServer server;
        server.assetMaxBytes = 50000;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString small = a.addMedia("petit.png", bytesOf(10000, 6));
        const QString huge = a.addMedia("énorme.mp4", bytesOf(80000, 7), "video");
        const QString gone = a.addMedia("perdu.png", bytesOf(5000, 8));
        QVERIFY(QFile::remove(a.library->mediaAsset(gone).path));      // fichier disparu du poste
        const QString service = a.createWithMedia("Culte", { small, huge, gone });

        QSignalSpy notices(a.sync.get(), &CloudSync::notice);
        QVERIFY(a.publish(service));
        QCOMPARE(a.state(service), QString("synced"));                 // le service part quand même
        QCOMPARE(server.revisionCount(service), 1);
        QVERIFY(server.assets.value(small).ready);
        QVERIFY(!server.assets.contains(huge) || !server.assets.value(huge).ready);
        QVERIFY(!server.assets.contains(gone));                        // rien n'est inventé pour un fichier absent
        QCOMPARE(a.sync->store().mediaState(huge).state, QString("refused"));
        QVERIFY(a.row(service).value("mediaWarning").toBool());
        QVERIFY(notices.count() >= 1);

        // Le poste qui reçoit a le service, le média disponible, et sait ce qui manque.
        QVERIFY(b.cycle());
        QVERIFY(b.library->hasService(service));
        QVERIFY(!b.library->mediaAsset(small).id.isEmpty());
        QVERIFY(b.library->mediaAsset(huge).id.isEmpty());
        QCOMPARE(b.sync->store().mediaState(huge).state, QString("absent"));
        QVERIFY(b.sync->store().mediaState(huge).nextAttemptAt > QDateTime::currentDateTimeUtc());
        QVERIFY(b.row(service).value("mediaNote").toString().contains("pas encore sur le serveur"));
        // Il ne harcèle pas le serveur : pas de nouvelle demande avant l'échéance.
        const int asked = b.backend.assetInfoCalls;
        QVERIFY(b.cycle());
        QCOMPARE(b.backend.assetInfoCalls, asked);
    }

    void aDamagedReceptionIsDiscardedThenRetried()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QByteArray content = bytesOf(60000, 9);
        const QString media = a.addMedia("fond.png", content);
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));

        b.backend.truncateNextDownload = true;                         // le fichier arrive incomplet
        QVERIFY(b.cycle());
        QVERIFY(b.library->mediaAsset(media).id.isEmpty());            // rien de douteux dans la bibliothèque
        QCOMPARE(b.verifications, 0);
        QVERIFY(QDir(b.library->mediaDirectory() + "/.reception").entryList(QDir::Files).isEmpty());
        QVERIFY(QDir(b.library->mediaDirectory()).entryList(QDir::Files).isEmpty());
        SyncMediaState state = b.sync->store().mediaState(media);
        QCOMPARE(state.state, QString("absent"));
        QVERIFY(state.message.contains("écarté"));

        // À l'échéance, la réception est retentée et aboutit.
        state.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(-1);
        QVERIFY(b.sync->store().saveMediaState(state));
        QVERIFY(b.cycle());
        QVERIFY(b.fileOf(media) == content);
        QCOMPARE(b.sync->store().mediaState(media).state, QString("downloaded"));
    }

    void aMediaThisStationCannotPlayDoesNotEnterItsLibrary()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString media = a.addMedia("film.webm", bytesOf(70000, 10), "video");
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));

        b.verifierAccepts = false;                                     // ce poste ne sait pas décoder ce format
        QSignalSpy notices(b.sync.get(), &CloudSync::notice);
        QVERIFY(b.cycle());
        QCOMPARE(b.verifications, 1);
        QVERIFY(b.library->mediaAsset(media).id.isEmpty());
        QVERIFY(QDir(b.library->mediaDirectory()).entryList(QDir::Files).isEmpty());     // le fichier n'est pas gardé
        QCOMPARE(b.sync->store().mediaState(media).state, QString("unreadable"));
        QVERIFY(b.row(service).value("mediaNote").toString().contains("illisible"));
        QVERIFY(b.row(service).value("mediaWarning").toBool());
        bool told = false;
        for (const QList<QVariant> &notice : notices)
            told = told || notice.at(1).toString().contains("ne sait pas le lire");
        QVERIFY(told);
        // Le service, lui, est bien là : le média y apparaîtra comme manquant.
        QVERIFY(b.library->hasService(service));
        const int downloads = b.backend.downloadCalls;
        QVERIFY(b.cycle());
        QCOMPARE(b.backend.downloadCalls, downloads);                  // inutile d'insister : un média publié ne change plus
    }

    void aVideoReceivedWhileTheScreenSleepsWaitsForItsPlaybackCheck()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QByteArray content = bytesOf(90000, 11);
        const QString video = a.addMedia("annonce.mp4", content, "video");
        const QString image = a.addMedia("fond.png", bytesOf(8000, 12));
        const QString service = a.createWithMedia("Culte", { video, image });
        QVERIFY(a.publish(service));

        // Écran en veille : le système ne livrerait aucune image vidéo, le contrôle serait faussé.
        b.displayAsleep = true;
        QVERIFY(b.cycle());
        QVERIFY(!b.library->mediaAsset(image).id.isEmpty());           // l'image, elle, se contrôle sans écran
        QVERIFY(b.library->mediaAsset(video).id.isEmpty());            // la vidéo attend, sans être déclarée illisible
        const SyncMediaState waiting = b.sync->store().mediaState(video);
        QCOMPARE(waiting.state, QString("received"));
        QVERIFY(QFile::exists(waiting.pendingPath));
        QVERIFY(b.row(service).value("mediaNote").toString().contains("contrôle de lecture en attente"));
        QCOMPARE(b.verifications, 1);

        // Écran rallumé : contrôle fait au cycle suivant, sans nouvelle réception.
        b.displayAsleep = false;
        const int downloads = b.backend.downloadCalls;
        QVERIFY(b.cycle());
        QCOMPARE(b.backend.downloadCalls, downloads);
        QCOMPARE(b.verifications, 2);
        QVERIFY(b.fileOf(video) == content);
        QCOMPARE(b.sync->store().mediaState(video).state, QString("downloaded"));
    }

    void aServerSendingMoreThanAnnouncedCannotFillTheDisk()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString media = a.addMedia("fond.png", bytesOf(50000, 17));
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));

        // Un serveur fautif annonce 1 000 octets et en envoie 50 000 : la réception est abandonnée.
        server.assets[media].info.size = 1000;
        QVERIFY(b.cycle());
        QVERIFY(b.library->hasService(service));
        QVERIFY(b.library->mediaAsset(media).id.isEmpty());
        QCOMPARE(b.verifications, 0);
        QCOMPARE(b.sync->store().mediaState(media).state, QString("absent"));
        QVERIFY(QDir(b.library->mediaDirectory()).entryList(QDir::Files).isEmpty());
        QVERIFY(QDir(b.library->mediaDirectory() + "/.reception").entryList(QDir::Files).isEmpty());
    }

    void unlinkingLeavesNoReceivedFileBehind()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString video = a.addMedia("annonce.mp4", bytesOf(64000, 18), "video");
        const QString kept = a.addMedia("fond.png", bytesOf(9000, 19));
        const QString service = a.createWithMedia("Culte", { video, kept });
        QVERIFY(a.publish(service));

        b.displayAsleep = true;                                        // la vidéo reçue attend son contrôle de lecture
        QVERIFY(b.cycle());
        const QString waiting = b.sync->store().mediaState(video).pendingPath;
        QVERIFY(QFile::exists(waiting));
        const QString inLibrary = b.library->mediaAsset(kept).path;
        QVERIFY(QFile::exists(inLibrary));

        // Poste délié : le fichier en attente, qui n'est dans aucune bibliothèque, part avec le lien ;
        // le média déjà entré dans la bibliothèque reste, comme les services.
        QVERIFY(b.sync->unlink().value("ok").toBool());
        QVERIFY(!QFile::exists(waiting));
        QVERIFY(QFile::exists(inLibrary));
        QVERIFY(!b.library->mediaAsset(kept).id.isEmpty());
        QVERIFY(b.sync->store().mediaStates().isEmpty());
        QCOMPARE(QDir(b.library->mediaDirectory()).entryList(QDir::Files), QStringList({ QFileInfo(inLibrary).fileName() }));
    }

    void aReceivedFileNoServiceCitesAnymoreIsRemoved()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString video = a.addMedia("annonce.mp4", bytesOf(64000, 20), "video");
        const QString service = a.createWithMedia("Culte", { video });
        QVERIFY(a.publish(service));
        b.displayAsleep = true;
        QVERIFY(b.cycle());
        const QString waiting = b.sync->store().mediaState(video).pendingPath;
        QVERIFY(QFile::exists(waiting));

        // Le poste d'origine retire la vidéo du service et le republie : sur B, le fichier en attente ne sert plus.
        Service lighter = a.library->service(service);
        lighter.items.clear();
        QVERIFY(a.library->saveService(lighter));
        QVERIFY(a.publish(service));
        QVERIFY(b.cycle());
        QVERIFY(CloudSync::mediaOf(b.library->service(service)).isEmpty());
        QVERIFY(!QFile::exists(waiting));
        QVERIFY(!b.sync->store().mediaState(video).isValid());
    }

    void aMediaMissingWhenPublishedLeavesOnceItsFileIsBack()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QByteArray content = bytesOf(26000, 21);
        const QString media = a.addMedia("fond.png", content);
        const QString path = a.library->mediaAsset(media).path;
        QVERIFY(QFile::rename(path, path + ".ailleurs"));              // le disque des médias est débranché
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));
        QCOMPARE(a.state(service), QString("synced"));
        QVERIFY(!server.assets.contains(media));
        QVERIFY(a.row(service).value("mediaWarning").toBool());
        QVERIFY(b.cycle());
        QCOMPARE(b.sync->store().mediaState(media).state, QString("absent"));

        // Disque rebranché : le média part au cycle suivant, sans nouvelle publication ni nouvelle révision.
        QVERIFY(QFile::rename(path + ".ailleurs", path));
        QVERIFY(a.row(service).value("mediaNote").toString().contains("1 à envoyer"));
        QVERIFY(a.cycle());
        QVERIFY(server.assets.value(media).ready);
        QVERIFY(server.assets.value(media).content == content);
        QCOMPARE(server.revisionCount(service), 1);
        QCOMPARE(a.row(service).value("mediaNote").toString(), QString("1 média(s)"));
        const int announces = a.backend.announceCalls;
        QVERIFY(a.cycle());
        QCOMPARE(a.backend.announceCalls, announces);                  // une fois parti, il n'est plus annoncé

        // L'autre poste le reçoit à son prochain essai.
        SyncMediaState state = b.sync->store().mediaState(media);
        state.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(-1);
        QVERIFY(b.sync->store().saveMediaState(state));
        QVERIFY(b.cycle());
        QVERIFY(b.fileOf(media) == content);
    }

    void aNewMediaOfAnUnpublishedChangeStaysOnTheStation()
    {
        FakeCloudServer server;
        Station a(&server);
        QVERIFY(a.link(&server));
        const QString first = a.addMedia("fond.png", bytesOf(11000, 22));
        const QString service = a.createWithMedia("Culte", { first });
        QVERIFY(a.publish(service));

        // L'opérateur ajoute une vidéo au service sans le publier : rien ne part tout seul.
        const QString added = a.addMedia("nouvelle.mp4", bytesOf(33000, 23), "video");
        Service changed = a.library->service(service);
        ServiceItem item;
        item.id = newId();
        item.kind = QStringLiteral("media");
        item.title = QStringLiteral("Nouvelle vidéo");
        item.payload = QJsonObject { { "mediaId", added } };
        changed.items.append(item);
        QVERIFY(a.library->saveService(changed));
        QCOMPARE(a.state(service), QString("modified"));
        QVERIFY(a.cycle());
        QVERIFY(a.cycle());
        QVERIFY(!server.assets.contains(added));
        QCOMPARE(a.backend.uploadCalls, 1);

        // Publié : la vidéo part alors, avant la révision.
        QVERIFY(a.publish(service));
        QVERIFY(server.assets.value(added).ready);
        QCOMPARE(server.revisionCount(service), 2);
    }

    void aDepositTheServerDidNotKeepIsRetriedLaterNotAtEveryCycle()
    {
        FakeCloudServer server;
        Station a(&server);
        QVERIFY(a.link(&server));
        const QByteArray content = bytesOf(21000, 24);
        const QString media = a.addMedia("fond.png", content);
        const QString service = a.createWithMedia("Culte", { media });

        a.backend.damageNextUpload = true;                             // le serveur reçoit un contenu abîmé et le refuse
        QVERIFY(a.publish(service));
        QCOMPARE(a.state(service), QString("synced"));                 // le service est publié ; le média reste à envoyer
        QVERIFY(!server.assets.value(media).ready);
        SyncMediaState state = a.sync->store().mediaState(media);
        QCOMPARE(state.state, QString("unknown"));
        QVERIFY(state.nextAttemptAt > QDateTime::currentDateTimeUtc());
        QVERIFY(a.row(service).value("mediaNote").toString().contains("1 à envoyer"));

        // Pas de nouvel envoi à chaque cycle…
        const int uploads = a.backend.uploadCalls;
        QVERIFY(a.cycle());
        QVERIFY(a.cycle());
        QCOMPARE(a.backend.uploadCalls, uploads);
        // … mais à l'échéance, il repart et arrive entier.
        state.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(-1);
        QVERIFY(a.sync->store().saveMediaState(state));
        QVERIFY(a.cycle());
        QVERIFY(server.assets.value(media).ready);
        QVERIFY(server.assets.value(media).content == content);
        QCOMPARE(a.sync->store().mediaState(media).state, QString("uploaded"));
        QCOMPARE(server.revisionCount(service), 1);
    }

    void onAirNoMediaMovesByItself()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QByteArray content = bytesOf(38000, 25);
        const QString media = a.addMedia("fond.png", content);
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));

        // Le poste B est à l'antenne : il reçoit le service, léger, pas son fichier — la liaison et le disque restent au direct.
        b.onAir = true;
        QVERIFY(b.cycle());
        QVERIFY(b.library->hasService(service));
        QCOMPARE(b.backend.assetInfoCalls, 0);
        QCOMPARE(b.backend.downloadCalls, 0);
        QVERIFY(b.row(service).value("mediaNote").toString().contains("une fois l'antenne rendue"));
        b.onAir = false;
        QVERIFY(b.cycle());
        QVERIFY(b.fileOf(media) == content);

        // Une reprise de dépôt attend elle aussi la fin du direct…
        const QString late = a.addMedia("tardif.png", bytesOf(14000, 26));
        const QString path = a.library->mediaAsset(late).path;
        QVERIFY(QFile::rename(path, path + ".ailleurs"));
        const QString second = a.createWithMedia("Réunion", { late });
        QVERIFY(a.publish(second));
        QVERIFY(QFile::rename(path + ".ailleurs", path));
        a.onAir = true;
        QVERIFY(a.cycle());
        QVERIFY(!server.assets.contains(late));
        // … mais une publication faite par l'opérateur, même à l'antenne, emporte ses médias : c'est son geste.
        const QString wanted = a.addMedia("voulu.png", bytesOf(15000, 27));
        const QString third = a.createWithMedia("Annonce", { wanted });
        QVERIFY(a.publish(third));
        QVERIFY(server.assets.value(wanted).ready);
        QVERIFY(!server.assets.contains(late));
        a.onAir = false;
        QVERIFY(a.cycle());
        QVERIFY(server.assets.value(late).ready);
    }

    void anInterruptedTransferIsResumedWithoutDuplicates()
    {
        FakeCloudServer server;
        Station a(&server);
        QVERIFY(a.link(&server));
        const QByteArray content = bytesOf(45000, 13);
        const QString media = a.addMedia("fond.png", content);
        const QString service = a.createWithMedia("Culte", { media });

        a.backend.loseNextUpload = true;                               // la liaison tombe pendant l'envoi du fichier
        QVERIFY(a.publish(service));
        QCOMPARE(a.sync->status(), QString("offline"));
        QCOMPARE(a.state(service), QString("queued"));                 // le service attend son média : il n'est pas parti sans lui
        QCOMPARE(server.revisionCount(service), 0);
        QVERIFY(!server.assets.value(media).ready);

        // Poste arrêté puis relancé : au retour de la liaison, média puis service, une seule fois.
        a.restart();
        QVERIFY(a.cycle());
        QVERIFY(server.assets.value(media).ready);
        QVERIFY(server.assets.value(media).content == content);
        QCOMPARE(server.revisionCount(service), 1);
        QCOMPARE(a.state(service), QString("synced"));
        QVERIFY(a.cycle());
        QCOMPARE(server.revisionCount(service), 1);
    }

    void aFileOfThisStationIsNeverOverwritten()
    {
        FakeCloudServer server;
        Station a(&server);
        Station b(&server);
        QVERIFY(a.link(&server));
        QVERIFY(b.link(&server, "Régie de secours"));
        const QString media = a.addMedia("fond.png", bytesOf(12000, 14));
        const QString service = a.createWithMedia("Culte", { media });
        QVERIFY(a.publish(service));

        // Le poste B a déjà un fichier du même nom dans son dossier de médias : il n'est pas touché.
        QDir().mkpath(b.library->mediaDirectory());
        QFile mine(b.library->mediaDirectory() + "/fond.png");
        QVERIFY(mine.open(QIODevice::WriteOnly));
        mine.write("le fichier de ce poste");
        mine.close();
        QVERIFY(b.cycle());
        QVERIFY(mine.open(QIODevice::ReadOnly));
        QCOMPARE(mine.readAll(), QByteArray("le fichier de ce poste"));
        QVERIFY(b.library->mediaAsset(media).path.endsWith("fond-2.png"));

        // Un média déjà dans la bibliothèque de B mais dont le fichier manque n'est pas remplacé d'office.
        const QString own = b.addMedia("à moi.png", bytesOf(3000, 15));
        QVERIFY(QFile::remove(b.library->mediaAsset(own).path));
        server.assets.insert(own, { RemoteAsset { own, "à moi.png", "image", "image/png", 5, QString(64, 'b'), {}, {}, {} }, "autre", true, "x" });
        const QString mineService = b.createWithMedia("Service de B", { own });
        QVERIFY(b.publish(mineService));
        QVERIFY(b.cycle());
        QVERIFY(!b.library->mediaAsset(own).exists());                 // toujours manquant : à l'opérateur de le relier
        QVERIFY(!b.backend.calls.contains("download:" + own));
    }

    void namesComingFromTheServerCannotEscapeTheMediaFolder()
    {
        QCOMPARE(CloudSync::safeFileName("fond d'accueil.png"), QString("fond d_accueil.png"));
        QCOMPARE(CloudSync::safeFileName("../../etc/passwd"), QString("passwd.bin"));
        QCOMPARE(CloudSync::safeFileName("..\\..\\windows\\system.ini"), QString("system.ini"));
        QCOMPARE(CloudSync::safeFileName("/chemin/absolu/vidéo été.MP4"), QString("vidéo été.mp4"));
        QCOMPARE(CloudSync::safeFileName(".caché"), QString("media.bin"));
        QCOMPARE(CloudSync::safeFileName(""), QString("media.bin"));
        QCOMPARE(CloudSync::safeFileName("script.sh;rm -rf"), QString("script.bin"));
        QCOMPARE(CloudSync::safeFileName("a:b*c?.png"), QString("a_b_c_.png"));
        QVERIFY(CloudSync::safeFileName(QString(300, 'x') + ".png").size() <= 90);
        for (const char *name : { "../x.png", "a/b.png", "c\\d.png", "..", "/", "x/../../y" }) {
            const QString safe = CloudSync::safeFileName(name);
            QVERIFY2(!safe.contains('/') && !safe.contains('\\') && !safe.startsWith('.'), name);
        }
    }

    void theRealDecodeTestRunsOnReceivedImages()
    {
        // Ici, le vrai contrôle de lecture du poste (celui de l'import) : une image valide entre, un faux PNG non.
        QFile sample(QStringLiteral(LYNE_SAMPLES_DIR "/lyne-mire.png"));
        if (!sample.open(QIODevice::ReadOnly))
            QSKIP("Fichier d'essai samples/media/lyne-mire.png absent : non vérifié ici.");
        const QByteArray png = sample.readAll();

        FakeCloudServer server;
        Station a(&server);
        QVERIFY(a.link(&server));
        const QString good = a.addMedia("mire.png", png);
        const QString fake = a.addMedia("faux.png", bytesOf(4000, 16));
        const QString service = a.createWithMedia("Culte", { good, fake });
        QVERIFY(a.publish(service));

        Station b(&server);
        b.realVerifier = true;
        b.restart();
        QVERIFY(b.link(&server, "Régie de secours"));
        QVERIFY(b.cycle());
        QVERIFY(b.settle(15000));
        const MediaAsset received = b.library->mediaAsset(good);
        QCOMPARE(received.kind, QString("image"));
        QCOMPARE(received.width, 1280);
        QCOMPARE(received.height, 720);
        QVERIFY(b.fileOf(good) == png);
        QVERIFY(b.library->mediaAsset(fake).id.isEmpty());
        QCOMPARE(b.sync->store().mediaState(fake).state, QString("unreadable"));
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
