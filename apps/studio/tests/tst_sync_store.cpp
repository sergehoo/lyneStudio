// Tables de synchronisation de la base locale : migration vers le schéma 3,
// lien, état des services, file d'envoi.

#include "data/Database.h"
#include "data/SyncStore.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

bool rawSql(const QString &path, const QStringList &statements, QString *error = nullptr, QList<QVariantList> *rows = nullptr)
{
    const QString name = QStringLiteral("brut-%1").arg(quintptr(&statements));
    bool ok = true;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        ok = db.open();
        for (const QString &statement : statements) {
            if (!ok)
                break;
            QSqlQuery query(db);
            ok = query.exec(statement);
            if (!ok && error)
                *error = query.lastError().text();
            while (ok && rows && query.next()) {
                QVariantList row;
                for (int i = 0; i < 8 && query.value(i).isValid(); ++i)
                    row << query.value(i);
                rows->append(row);
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

SyncLink makeLink()
{
    SyncLink link;
    link.serverUrl = "https://admin.exemple.org";
    link.organizationId = "org-1";
    link.organizationName = "Assemblée d'essai";
    link.installationId = "poste-1";
    link.installationName = "Régie principale";
    link.keyLabel = "cle-1";
    link.keyFingerprint = "empreinte";
    link.linkedAt = QDateTime::currentDateTimeUtc();
    return link;
}

SyncOperation makeOperation(const QString &id, const QString &serviceId, int base = 0)
{
    SyncOperation operation;
    operation.operationId = id;
    operation.serviceId = serviceId;
    operation.action = base == 0 ? "create" : "revise";
    operation.baseRevision = base;
    operation.title = "Culte";
    operation.manifest = "{\"v\":1}";
    operation.checksum = "abc";
    return operation;
}

} // namespace

class SyncStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_database = std::make_unique<Database>();
        QVERIFY2(m_database->open(m_dir->filePath("essai.sqlite")), qPrintable(m_database->lastError()));
        m_store = std::make_unique<SyncStore>(m_database.get());
    }

    void cleanup()
    {
        m_store.reset();
        m_database.reset();
        m_dir.reset();
    }

    void existingVersion2DatabaseIsBackedUpThenUpgraded()
    {
        // Une base telle que la télécommande en protocole 2 l'écrivait : schéma 2, avec des données.
        QTemporaryDir dir;
        const QString path = dir.filePath("schema2.sqlite");
        QStringList statements = Database::migrations().at(0) + Database::migrations().at(1);
        statements << "INSERT INTO schema_migrations (version, applied_at) VALUES (1, ''), (2, '2026-12-10T08:00:00Z')"
                   << "INSERT INTO services (id, name, document, created_at, updated_at) "
                      "VALUES ('service-42', 'Culte de Noël', '{\"id\":\"service-42\"}', '2026-12-01', '2026-12-01')"
                   << "INSERT INTO paired_devices (id, installation_id, name, public_key, key_fingerprint, role, paired_at) "
                      "VALUES ('d1', 'poste', 'Téléphone', 'clef', 'empreinte', 'assistant', '2026-12-10T08:00:00Z')"
                   << "PRAGMA user_version = 2";
        QString error;
        QVERIFY2(rawSql(path, statements, &error), qPrintable(error));

        Database upgraded;
        QVERIFY2(upgraded.open(path), qPrintable(upgraded.lastError()));
        QCOMPARE(upgraded.schemaVersion(), Database::kSchemaVersion);

        // Filet : copie faite avant de toucher à la base, restée en version 2.
        QVERIFY(QFile::exists(upgraded.lastBackupPath()));
        QList<QVariantList> backupVersion;
        QVERIFY(rawSql(upgraded.lastBackupPath(), { "PRAGMA user_version" }, nullptr, &backupVersion));
        QCOMPARE(backupVersion.constFirst().constFirst().toInt(), 2);

        // Services et télécommandes jumelées sont intacts.
        QSqlQuery query(upgraded.handle());
        QVERIFY(query.exec("SELECT name FROM services WHERE id = 'service-42'") && query.next());
        QCOMPARE(query.value(0).toString(), QString("Culte de Noël"));
        QVERIFY(query.exec("SELECT name, role FROM paired_devices WHERE id = 'd1'") && query.next());
        QCOMPARE(query.value(1).toString(), QString("assistant"));
        QVERIFY(query.exec("SELECT applied_at FROM schema_migrations WHERE version = 3") && query.next());
        QVERIFY(!query.value(0).toString().isEmpty());
        QVERIFY(query.exec("SELECT applied_at FROM schema_migrations WHERE version = 2") && query.next());
        QCOMPARE(query.value(0).toString(), QString("2026-12-10T08:00:00Z"));

        // Les nouvelles tables sont là, vides : un poste n'est relié à rien tant que l'opérateur ne le demande pas.
        SyncStore store(&upgraded);
        QVERIFY(!store.link().isValid());
        QCOMPARE(store.pendingCount(), 0);
        QVERIFY2(store.saveLink(makeLink()), qPrintable(store.lastError()));
        QVERIFY(store.link().isValid());
    }

    void linkIsUniqueAndPersistent()
    {
        QVERIFY(!m_store->link().isValid());
        SyncLink link = makeLink();
        QVERIFY2(m_store->saveLink(link), qPrintable(m_store->lastError()));
        QVERIFY(m_store->setCursor(42));
        QVERIFY(m_store->noteSync(QDateTime::currentDateTimeUtc(), QString()));

        // Un second enregistrement remplace le premier : jamais deux liens.
        link.installationName = "Régie renommée";
        link.cursor = 43;
        QVERIFY(m_store->saveLink(link));
        QSqlQuery count(m_database->handle());
        QVERIFY(count.exec("SELECT COUNT(*) FROM sync_link") && count.next());
        QCOMPARE(count.value(0).toInt(), 1);

        const QString path = m_database->filePath();
        m_store.reset();
        m_database.reset();
        Database reopened;
        QVERIFY(reopened.open(path));
        SyncStore store(&reopened);
        const SyncLink read = store.link();
        QCOMPARE(read.serverUrl, QString("https://admin.exemple.org"));
        QCOMPARE(read.organizationName, QString("Assemblée d'essai"));
        QCOMPARE(read.installationId, QString("poste-1"));
        QCOMPARE(read.installationName, QString("Régie renommée"));
        QCOMPARE(read.keyLabel, QString("cle-1"));
        QCOMPARE(read.cursor, qint64(43));
        QCOMPARE(read.status, QString("active"));
        QVERIFY(read.linkedAt.isValid());

        // Une erreur de synchronisation est gardée sans effacer la date du dernier succès ; un succès l'efface.
        QVERIFY(store.noteSync(QDateTime::currentDateTimeUtc(), QString()));
        const QDateTime lastSuccess = store.link().lastSyncAt;
        QVERIFY(lastSuccess.isValid());
        QVERIFY(store.noteSync(QDateTime::currentDateTimeUtc().addSecs(60), "serveur injoignable"));
        QCOMPARE(store.link().lastError, QString("serveur injoignable"));
        QCOMPARE(store.link().lastSyncAt, lastSuccess);
        QVERIFY(store.noteSync(QDateTime::currentDateTimeUtc().addSecs(120), QString()));
        QVERIFY(store.link().lastError.isEmpty());

        QVERIFY(store.setLinkStatus("revoked", "Ce poste a été révoqué."));
        QCOMPARE(store.link().status, QString("revoked"));
        QVERIFY(!store.setLinkStatus("n'importe quoi", QString()));  // valeur inconnue refusée par la base
    }

    void serviceStatesKeepTheRevisionReceivedButNotApplied()
    {
        QVERIFY(!m_store->serviceState("s1").isValid());
        SyncServiceState state;
        state.serviceId = "s1";
        state.baseRevision = 2;
        state.baseChecksum = "serveur-2";
        state.localChecksum = "local-2";
        QVERIFY2(m_store->saveServiceState(state), qPrintable(m_store->lastError()));
        QCOMPARE(m_store->serviceState("s1").state, QString("synced"));

        state.state = "conflict";
        state.remoteRevision = 3;
        state.remoteChecksum = "serveur-3";
        state.remoteTitle = "Culte — version de l'autre poste";
        state.remoteManifest = QByteArray("{\"name\":\"Culte \xC3\xA9t\xC3\xA9\"}");
        state.message = "Le serveur a une révision plus récente.";
        QVERIFY(m_store->saveServiceState(state));
        const SyncServiceState read = m_store->serviceState("s1");
        QCOMPARE(read.baseRevision, 2);
        QCOMPARE(read.localChecksum, QString("local-2"));
        QCOMPARE(read.state, QString("conflict"));
        QCOMPARE(read.remoteRevision, 3);
        QCOMPARE(read.remoteManifest, state.remoteManifest);
        QCOMPARE(read.remoteTitle, state.remoteTitle);
        QVERIFY(read.updatedAt.isValid());

        SyncServiceState other;
        other.serviceId = "s0";
        QVERIFY(m_store->saveServiceState(other));
        QCOMPARE(m_store->serviceStates().size(), 2);
        QCOMPARE(m_store->serviceStates().constFirst().serviceId, QString("s0"));

        other.state = "inconnu";
        QVERIFY(!m_store->saveServiceState(other));
        QVERIFY(m_store->removeServiceState("s0"));
        QCOMPARE(m_store->serviceStates().size(), 1);
    }

    void mediaStatesRememberWhatWasSentReceivedOrRefused()
    {
        QVERIFY(!m_store->mediaState("m1").isValid());
        SyncMediaState state;
        state.mediaId = "m1";
        state.sha256 = QString(64, 'a');
        state.size = 123456789012;                       // au-delà de 4 Gio : la taille n'est pas tronquée
        state.modifiedAt = QDateTime::fromString("2026-12-10T10:00:00.250Z", Qt::ISODateWithMs);
        state.state = "uploaded";
        QVERIFY2(m_store->saveMediaState(state), qPrintable(m_store->lastError()));

        SyncMediaState read = m_store->mediaState("m1");
        QCOMPARE(read.sha256, state.sha256);
        QCOMPARE(read.size, qint64(123456789012));
        QCOMPARE(read.modifiedAt, state.modifiedAt);
        QCOMPARE(read.state, QString("uploaded"));
        QVERIFY(read.updatedAt.isValid());

        // Un média pas encore sur le serveur : on retient quand réessayer, et pourquoi.
        SyncMediaState waiting;
        waiting.mediaId = "m2";
        waiting.state = "absent";
        waiting.message = "Pas encore sur le serveur.";
        waiting.attempts = 3;
        waiting.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(600);
        QVERIFY(m_store->saveMediaState(waiting));
        read = m_store->mediaState("m2");
        QCOMPARE(read.attempts, 3);
        QVERIFY(read.nextAttemptAt > QDateTime::currentDateTimeUtc());
        QCOMPARE(read.message, waiting.message);

        // Reçu, en attente du contrôle de lecture : le fichier provisoire est retenu.
        waiting.state = "received";
        waiting.pendingPath = "/tmp/reception/m2.mp4";
        QVERIFY(m_store->saveMediaState(waiting));
        QCOMPARE(m_store->mediaState("m2").pendingPath, QString("/tmp/reception/m2.mp4"));
        QCOMPARE(m_store->mediaStates().size(), 2);

        waiting.state = "inconnu";
        QVERIFY(!m_store->saveMediaState(waiting));      // état inconnu refusé par la base
        QVERIFY(m_store->removeMediaState("m1"));
        QCOMPARE(m_store->mediaStates().size(), 1);

        // Délier oublie aussi l'état des médias (les fichiers, eux, restent dans la bibliothèque).
        QVERIFY(m_store->clearAll());
        QVERIFY(m_store->mediaStates().isEmpty());
    }

    void outboxKeepsPublicationsInOrderUntilAnswered()
    {
        SyncOperation first = makeOperation("op-1", "s1");
        SyncOperation second = makeOperation("op-2", "s2");
        SyncOperation third = makeOperation("op-3", "s1", 1);
        QVERIFY2(m_store->enqueue(first), qPrintable(m_store->lastError()));
        QVERIFY(m_store->enqueue(second));
        QVERIFY(m_store->enqueue(third));
        QVERIFY(first.seq > 0 && first.seq < second.seq && second.seq < third.seq);
        QCOMPARE(m_store->pendingCount(), 3);

        // Le même identifiant ne peut pas entrer deux fois dans la file.
        SyncOperation duplicate = makeOperation("op-1", "s9");
        QVERIFY(!m_store->enqueue(duplicate));

        QList<SyncOperation> pending = m_store->pending();
        QCOMPARE(pending.size(), 3);
        QCOMPARE(pending.at(0).operationId, QString("op-1"));
        QCOMPARE(pending.at(2).operationId, QString("op-3"));
        QCOMPARE(pending.at(2).action, QString("revise"));
        QCOMPARE(pending.at(0).manifest, QByteArray("{\"v\":1}"));
        QCOMPARE(pending.at(0).attempts, 0);
        QCOMPARE(m_store->pendingFor("s1").operationId, QString("op-1"));
        QVERIFY(!m_store->pendingFor("absent").isValid());

        // Tant qu'elle n'est jamais partie, une publication peut être remplacée par un contenu plus récent…
        QVERIFY(m_store->replaceUnsent("op-2", "Culte corrigé", "{\"v\":2}", "def"));
        QCOMPARE(m_store->pendingFor("s2").manifest, QByteArray("{\"v\":2}"));
        QCOMPARE(m_store->pendingFor("s2").checksum, QString("def"));
        // … mais plus une fois envoyée : le serveur l'a peut-être déjà appliquée.
        QVERIFY(m_store->noteAttempt({ "op-1", "op-2" }, QDateTime::currentDateTimeUtc(), "serveur injoignable"));
        QVERIFY(!m_store->replaceUnsent("op-2", "Trop tard", "{\"v\":3}", "ghi"));
        QCOMPARE(m_store->pendingFor("s2").manifest, QByteArray("{\"v\":2}"));
        QCOMPARE(m_store->pendingFor("s2").attempts, 1);
        QCOMPARE(m_store->pendingFor("s2").lastError, QString("serveur injoignable"));
        QVERIFY(m_store->pendingFor("s2").lastAttemptAt.isValid());

        QVERIFY(m_store->removeOperation("op-1"));
        QCOMPARE(m_store->pendingFor("s1").operationId, QString("op-3"));
        QCOMPARE(m_store->removeOperationsFor("s1"), 1);
        QCOMPARE(m_store->pendingCount(), 1);
    }

    void aPageOfChangesIsAppliedWholeOrNotAtAll()
    {
        QVERIFY(m_store->saveLink(makeLink()));
        SyncServiceState state;
        state.serviceId = "s1";

        QVERIFY(m_store->begin());
        QVERIFY(m_store->saveServiceState(state));
        QVERIFY(m_store->setCursor(7));
        m_store->rollback();
        QVERIFY(!m_store->serviceState("s1").isValid());
        QCOMPARE(m_store->link().cursor, qint64(0));

        QVERIFY(m_store->begin());
        QVERIFY(m_store->saveServiceState(state));
        QVERIFY(m_store->setCursor(7));
        QVERIFY(m_store->commit());
        QVERIFY(m_store->serviceState("s1").isValid());
        QCOMPARE(m_store->link().cursor, qint64(7));
    }

    void unlinkingForgetsTheLinkButNeverTheServices()
    {
        QSqlQuery insert(m_database->handle());
        QVERIFY(insert.exec("INSERT INTO services (id, name, document, created_at, updated_at) "
                            "VALUES ('s1', 'Culte', '{}', '2026-12-01', '2026-12-01')"));
        QVERIFY(m_store->saveLink(makeLink()));
        SyncServiceState state;
        state.serviceId = "s1";
        QVERIFY(m_store->saveServiceState(state));
        SyncOperation operation = makeOperation("op-1", "s1");
        QVERIFY(m_store->enqueue(operation));

        QVERIFY2(m_store->clearAll(), qPrintable(m_store->lastError()));
        QVERIFY(!m_store->link().isValid());
        QVERIFY(m_store->serviceStates().isEmpty());
        QCOMPARE(m_store->pendingCount(), 0);
        QSqlQuery services(m_database->handle());
        QVERIFY(services.exec("SELECT COUNT(*) FROM services") && services.next());
        QCOMPARE(services.value(0).toInt(), 1);
    }

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_database;
    std::unique_ptr<SyncStore> m_store;
};

QTEST_GUILESS_MAIN(SyncStoreTest)
#include "tst_sync_store.moc"
