// Base locale, schéma version 2 : montée de version d'une base existante,
// appareils jumelés, jumelages en attente, sessions et journal de contrôle.

#include "data/Database.h"
#include "data/RemoteDevices.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

namespace {

const QString kInstallation = QStringLiteral("installation-a");

PairedDevice makeDevice(const QString &id, const QByteArray &key, const QString &role = QStringLiteral("assistant"))
{
    PairedDevice device;
    device.id = id;
    device.installationId = kInstallation;
    device.name = QStringLiteral("Téléphone ") + id;
    device.platform = QStringLiteral("iPhone");
    device.publicKey = QString::fromLatin1(key.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    device.keyFingerprint = RemoteDeviceStore::fingerprint(key);
    device.role = role;
    device.scopes = { QStringLiteral("state.read"), QStringLiteral("show.navigate") };
    device.pairedAt = QDateTime::currentDateTimeUtc();
    return device;
}

// Exécute du SQL brut sur le fichier, hors de la classe Database.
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

} // namespace

class RemoteDevicesTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = new QTemporaryDir;
        m_path = m_dir->filePath("lyne-studio.sqlite");
        m_database = new Database;
        QVERIFY2(m_database->open(m_path), qPrintable(m_database->lastError()));
        m_store = new RemoteDeviceStore(m_database);
    }

    void cleanup()
    {
        delete m_store;
        delete m_database;
        delete m_dir;
    }

    // --- Schéma ------------------------------------------------------------------

    void newDatabaseRecordsItsMigrations()
    {
        QCOMPARE(m_database->schemaVersion(), Database::kSchemaVersion);
        QSqlQuery query(m_database->handle());
        QVERIFY(query.exec("SELECT version, applied_at FROM schema_migrations ORDER BY version"));
        for (int version = 1; version <= Database::kSchemaVersion; ++version) {
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), version);
            QVERIFY(!query.value(1).toString().isEmpty());
        }
        QVERIFY(!query.next());
    }

    void existingVersion1DatabaseIsBackedUpThenUpgraded()
    {
        // Une base telle que la Phase 1 l'écrivait : schéma 1, avec des données.
        QTemporaryDir dir;
        const QString path = dir.filePath("ancienne.sqlite");
        QStringList statements = Database::migrations().at(0);
        statements << "INSERT INTO settings (key, value) VALUES ('app.lastServiceId', 'service-42')"
                   << "INSERT INTO services (id, name, document, created_at, updated_at) "
                      "VALUES ('service-42', 'Culte de Noël', '{\"id\":\"service-42\"}', '2026-12-01', '2026-12-01')"
                   << "PRAGMA user_version = 1";
        QString error;
        QVERIFY2(rawSql(path, statements, &error), qPrintable(error));

        Database upgraded;
        QVERIFY2(upgraded.open(path), qPrintable(upgraded.lastError()));
        QCOMPARE(upgraded.schemaVersion(), Database::kSchemaVersion);

        // Filet : la base d'origine a été copiée avant d'être touchée, et la copie est restée en version 1.
        QVERIFY(!upgraded.lastBackupPath().isEmpty());
        QVERIFY(QFile::exists(upgraded.lastBackupPath()));
        QList<QVariantList> backupVersion;
        QVERIFY(rawSql(upgraded.lastBackupPath(), { "PRAGMA user_version" }, nullptr, &backupVersion));
        QCOMPARE(backupVersion.constFirst().constFirst().toInt(), 1);

        // Les données d'avant sont intactes.
        QSqlQuery query(upgraded.handle());
        QVERIFY(query.exec("SELECT name FROM services WHERE id = 'service-42'") && query.next());
        QCOMPARE(query.value(0).toString(), QString("Culte de Noël"));
        QVERIFY(query.exec("SELECT value FROM settings WHERE key = 'app.lastServiceId'") && query.next());
        QCOMPARE(query.value(0).toString(), QString("service-42"));

        // Le registre dit vrai : la version 1 était là avant lui (sans date), les suivantes viennent d'être appliquées.
        QVERIFY(query.exec("SELECT version, applied_at FROM schema_migrations ORDER BY version"));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toString(), QString());
        for (int version = 2; version <= Database::kSchemaVersion; ++version) {
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), version);
            QVERIFY(!query.value(1).toString().isEmpty());
        }
        QVERIFY(!query.next());

        // Les nouvelles tables sont utilisables.
        RemoteDeviceStore store(&upgraded);
        QVERIFY2(store.insertDevice(makeDevice("d1", "clef-1")), qPrintable(store.lastError()));
        QCOMPARE(store.devices(kInstallation).size(), 1);

        // Rouvrir ne migre pas une seconde fois.
        upgraded.close();
        Database again;
        QVERIFY(again.open(path));
        QVERIFY(again.lastBackupPath().isEmpty());
        QCOMPARE(again.schemaVersion(), Database::kSchemaVersion);
    }

    // --- Appareils jumelés -----------------------------------------------------------

    void devicesPersistAcrossReopen()
    {
        PairedDevice phone = makeDevice("d1", "clef-publique-1", "operator");
        phone.scopes = { "state.read", "show.navigate", "output.black" };
        QVERIFY2(m_store->insertDevice(phone), qPrintable(m_store->lastError()));
        QVERIFY(m_store->touchDevice("d1", QDateTime::currentDateTimeUtc()));

        // Fermeture et réouverture du poste.
        delete m_store;
        delete m_database;
        m_database = new Database;
        QVERIFY(m_database->open(m_path));
        m_store = new RemoteDeviceStore(m_database);

        const PairedDevice loaded = m_store->device("d1");
        QVERIFY(loaded.isValid() && loaded.isActive());
        QCOMPARE(loaded.name, phone.name);
        QCOMPARE(loaded.platform, QString("iPhone"));
        QCOMPARE(loaded.publicKey, phone.publicKey);
        QCOMPARE(loaded.role, QString("operator"));
        QCOMPARE(loaded.scopes, phone.scopes);
        QCOMPARE(loaded.authEpoch, 1);
        QVERIFY(loaded.pairedAt.isValid() && loaded.lastSeenAt.isValid());
        QVERIFY(!loaded.revokedAt.isValid());
        QCOMPARE(m_store->deviceByFingerprint(kInstallation, phone.keyFingerprint).id, QString("d1"));
        QVERIFY(!m_store->device("inconnu").isValid());
    }

    void aKeyIsUniqueWithinAnInstallation()
    {
        QVERIFY(m_store->insertDevice(makeDevice("d1", "meme-clef")));
        QVERIFY(!m_store->insertDevice(makeDevice("d2", "meme-clef")));  // même clé, même poste : refusé
        QVERIFY(!m_store->lastError().isEmpty());

        PairedDevice elsewhere = makeDevice("d3", "meme-clef");
        elsewhere.installationId = "installation-b";
        QVERIFY(m_store->insertDevice(elsewhere));  // autre poste : indépendant
        QCOMPARE(m_store->devices(kInstallation).size(), 1);
        QCOMPARE(m_store->devices("installation-b").size(), 1);

        PairedDevice incomplete = makeDevice("d4", "autre");
        incomplete.publicKey.clear();
        QVERIFY(!m_store->insertDevice(incomplete));
    }

    void renameAndRoleChange()
    {
        QVERIFY(m_store->insertDevice(makeDevice("d1", "k1")));
        QVERIFY(m_store->renameDevice("d1", "  Tablette de la régie  "));
        QCOMPARE(m_store->device("d1").name, QString("Tablette de la régie"));
        QVERIFY(!m_store->renameDevice("d1", "   "));
        QVERIFY(!m_store->renameDevice("inconnu", "Nom"));

        QVERIFY(m_store->setDeviceRole("d1", "viewer", { "state.read" }));
        QCOMPARE(m_store->device("d1").role, QString("viewer"));
        QCOMPARE(m_store->device("d1").scopes, QStringList { "state.read" });
    }

    void revocationIsLogicalAndFinal()
    {
        QVERIFY(m_store->insertDevice(makeDevice("d1", "k1")));
        QVERIFY(m_store->insertDevice(makeDevice("d2", "k2")));
        const QDateTime now = QDateTime::currentDateTimeUtc();

        QVERIFY(m_store->revokeDevice("d1", now));
        const PairedDevice revoked = m_store->device("d1");
        QVERIFY(revoked.isValid());       // toujours au registre
        QVERIFY(!revoked.isActive());
        QCOMPARE(revoked.status, QString("revoked"));
        QCOMPARE(revoked.authEpoch, 2);
        QVERIFY(revoked.revokedAt.isValid());

        QVERIFY(!m_store->revokeDevice("d1", now));                         // déjà révoqué
        QVERIFY(!m_store->setDeviceRole("d1", "operator", { "state.read" }));  // un révoqué ne regagne pas de droits
        QCOMPARE(m_store->device("d1").role, QString("assistant"));

        QCOMPARE(m_store->devices(kInstallation).size(), 2);
        QCOMPARE(m_store->devices(kInstallation, false).size(), 1);
        QCOMPARE(m_store->devices(kInstallation, false).constFirst().id, QString("d2"));
    }

    void purgingRevokedDevicesKeepsTheAuditTrail()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QVERIFY(m_store->insertDevice(makeDevice("d1", "k1")));
        QVERIFY(m_store->insertDevice(makeDevice("d2", "k2")));
        QVERIFY(m_store->openSession("s1", "d1", now));
        QVERIFY(m_store->appendAudit("d1", "device.paired", "approved"));
        QVERIFY(m_store->revokeDevice("d1", now));
        QVERIFY(m_store->appendAudit("d1", "device.revoked", "done"));

        QCOMPARE(m_store->purgeRevokedDevices(kInstallation), 1);
        QVERIFY(!m_store->device("d1").isValid());
        QVERIFY(m_store->device("d2").isValid());
        QCOMPARE(m_store->auditEvents(50, "d1").size(), 2);  // la trace reste

        QSqlQuery query(m_database->handle());
        QVERIFY(query.exec("SELECT COUNT(*) FROM remote_sessions WHERE device_id = 'd1'") && query.next());
        QCOMPARE(query.value(0).toInt(), 0);  // ses sessions partent avec lui
    }

    // --- Jumelages en attente ------------------------------------------------------------

    void pendingPairingLifecycle()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        PendingPairing pending;
        pending.id = "p1";
        pending.secretHash = "empreinte-du-secret";
        pending.codeHash = "empreinte-du-code";
        pending.createdAt = now;
        pending.expiresAt = now.addSecs(120);
        QVERIFY2(m_store->insertPending(pending), qPrintable(m_store->lastError()));

        PendingPairing loaded = m_store->pending("p1");
        QCOMPARE(loaded.status, QString("pending"));
        QCOMPARE(loaded.secretHash, QString("empreinte-du-secret"));
        QCOMPARE(loaded.attemptCount, 0);
        QVERIFY(qAbs(loaded.expiresAt.secsTo(pending.expiresAt)) <= 1);

        QCOMPARE(m_store->incrementPendingAttempts("p1"), 1);
        QCOMPARE(m_store->incrementPendingAttempts("p1"), 2);
        QCOMPARE(m_store->incrementPendingAttempts("inconnu"), -1);

        QVERIFY(m_store->setPendingRequest("p1", "Téléphone de Marc", "Android", "clef-demandee"));
        QVERIFY(m_store->setPendingStatus("p1", "awaiting_approval"));
        loaded = m_store->pending("p1");
        QCOMPARE(loaded.requestedName, QString("Téléphone de Marc"));
        QCOMPARE(loaded.requestedPlatform, QString("Android"));
        QCOMPARE(loaded.status, QString("awaiting_approval"));

        QVERIFY(!m_store->setPendingStatus("p1", "n-importe-quoi"));  // état inconnu refusé par la base
        QCOMPARE(m_store->pending("p1").status, QString("awaiting_approval"));
    }

    void expiredPairingsAreMarkedThenPurged()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const auto add = [&](const QString &id, int createdSecondsAgo, int lifetime, const QString &status) {
            PendingPairing pending;
            pending.id = id;
            pending.secretHash = "h";
            pending.createdAt = now.addSecs(-createdSecondsAgo);
            pending.expiresAt = pending.createdAt.addSecs(lifetime);
            pending.status = status;
            QVERIFY(m_store->insertPending(pending));
        };
        add("ancien", 600, 120, "pending");            // échu
        add("attente-echue", 300, 120, "awaiting_approval");
        add("valide", 10, 120, "pending");
        add("approuve", 600, 120, "approved");

        QCOMPARE(m_store->expirePendings(now), 2);
        QCOMPARE(m_store->pending("ancien").status, QString("expired"));
        QCOMPARE(m_store->pending("attente-echue").status, QString("expired"));
        QCOMPARE(m_store->pending("valide").status, QString("pending"));
        QCOMPARE(m_store->pending("approuve").status, QString("approved"));

        // La purge ne retire que des jumelages clos, et seulement les anciens.
        QCOMPARE(m_store->purgePendings(now.addSecs(-400)), 2);
        QVERIFY(!m_store->pending("ancien").isValid());
        QVERIFY(!m_store->pending("approuve").isValid());
        QVERIFY(m_store->pending("attente-echue").isValid());
        QVERIFY(m_store->pending("valide").isValid());
    }

    // --- Sessions ---------------------------------------------------------------------------

    void sessionsAreTrackedAndDanglingOnesClosed()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QVERIFY(m_store->insertDevice(makeDevice("d1", "k1")));
        QVERIFY(m_store->openSession("s1", "d1", now));
        QVERIFY(m_store->openSession("s2", "d1", now));
        QVERIFY(!m_store->openSession("s3", "appareil-inconnu", now));  // pas de session sans appareil
        QCOMPARE(m_store->openSessionCount(), 2);

        QVERIFY(m_store->closeSession("s1", now.addSecs(5), "déconnexion"));
        QVERIFY(!m_store->closeSession("s1", now.addSecs(6), "encore"));  // une session ne se ferme qu'une fois
        QCOMPARE(m_store->openSessionCount(), 1);

        // Après un arrêt brutal, la session restée ouverte est close au démarrage suivant.
        QCOMPARE(m_store->closeDanglingSessions(now.addSecs(60), "arrêt du poste"), 1);
        QCOMPARE(m_store->openSessionCount(), 0);
        QSqlQuery query(m_database->handle());
        QVERIFY(query.exec("SELECT close_reason FROM remote_sessions WHERE id = 's1'") && query.next());
        QCOMPARE(query.value(0).toString(), QString("déconnexion"));
    }

    // --- Journal de contrôle ---------------------------------------------------------------------

    void auditIsAppendOnly()
    {
        QVERIFY(m_store->appendAudit("d1", "command", "applied", { { "command", "show.next" } }, "cmd-1"));
        QVERIFY(m_store->appendAudit("d1", "session.opened", "ok"));
        QVERIFY(m_store->appendAudit("d1", "session.closed", "ok"));  // plusieurs événements sans commande : permis

        // Une commande n'est consignée qu'une fois.
        QVERIFY(!m_store->appendAudit("d1", "command", "applied", {}, "cmd-1"));
        QCOMPARE(m_store->commandOutcome("cmd-1"), QString("applied"));
        QCOMPARE(m_store->commandOutcome("cmd-inconnue"), QString());
        QCOMPARE(m_store->commandOutcome(QString()), QString());

        // Ni modification ni suppression, même en SQL direct.
        QSqlQuery query(m_database->handle());
        QVERIFY(!query.exec("UPDATE control_audit_events SET outcome = 'rejected' WHERE command_id = 'cmd-1'"));
        QVERIFY(!query.exec("DELETE FROM control_audit_events"));
        QCOMPARE(m_store->commandOutcome("cmd-1"), QString("applied"));

        const QList<ControlAuditEvent> events = m_store->auditEvents();
        QCOMPARE(events.size(), 3);
        QCOMPARE(events.constFirst().eventType, QString("session.closed"));  // le plus récent d'abord
        QCOMPARE(events.constLast().commandId, QString("cmd-1"));
        QCOMPARE(events.constLast().metadata.value("command").toString(), QString("show.next"));
        QVERIFY(events.constLast().createdAt.isValid());
        QCOMPARE(m_store->auditEvents(1).size(), 1);
        QCOMPARE(m_store->auditEvents(50, "autre-appareil").size(), 0);
    }

    void secretsNeverReachTheDatabase()
    {
        const QByteArray marker = "S3CR3T-NE-DOIT-PAS-APPARAITRE";
        const QJsonObject metadata {
            { "command", "output.black" },
            { "address", "192.168.1.20" },
            { "secret", QString::fromLatin1(marker) },
            { "pairing_code", QString::fromLatin1(marker) },
            { "signature", QString::fromLatin1(marker) },
            { "nonce", QString::fromLatin1(marker) },
            { "publicKey", QString::fromLatin1(marker) },
            { "arguments", QJsonObject { { "x", QString::fromLatin1(marker) } } },
            { "details", QJsonObject { { "token", QString::fromLatin1(marker) }, { "reason", "essai" } } },
            { "list", QJsonArray { QString::fromLatin1(marker) } },
        };

        const QJsonObject clean = RemoteDeviceStore::sanitized(metadata);
        QCOMPARE(clean.value("command").toString(), QString("output.black"));
        QCOMPARE(clean.value("address").toString(), QString("192.168.1.20"));
        QCOMPARE(clean.value("details").toObject().value("reason").toString(), QString("essai"));
        QVERIFY(!QJsonDocument(clean).toJson().contains(marker));

        QVERIFY(m_store->appendAudit("d1", "command", "applied", metadata, "cmd-secret"));
        QVERIFY(m_store->insertDevice(makeDevice("d1", "clef-publique")));

        // Contrôle sur le disque : ni le fichier de base ni son journal d'écriture ne portent la valeur.
        delete m_store;
        m_store = nullptr;
        m_database->close();
        for (const QString &suffix : { QString(), QString("-wal") }) {
            QFile file(m_path + suffix);
            if (file.open(QIODevice::ReadOnly))
                QVERIFY2(!file.readAll().contains(marker), qPrintable(file.fileName()));
        }
        m_store = new RemoteDeviceStore(m_database);
    }

private:
    QTemporaryDir *m_dir = nullptr;
    QString m_path;
    Database *m_database = nullptr;
    RemoteDeviceStore *m_store = nullptr;
};

QTEST_GUILESS_MAIN(RemoteDevicesTest)
#include "tst_remote_devices.moc"
