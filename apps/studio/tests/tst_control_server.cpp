// Serveur de contrôle local, protocole 2 : jumelage par secret à usage unique
// et approbation de l'opérateur, authentification par signature d'un défi,
// appareils persistants et révocation, capacités, commandes idempotentes et
// ordonnées, liaison chiffrée sans repli en clair.

#include "app/AirStatus.h"
#include "content/SlideBuilder.h"
#include "control/LocalControlServer.h"
#include "core/Journal.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "support/RemoteClient.h"
#include "support/TestPki.h"

#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;
using lynetest::CommandOptions;
using lynetest::errorCode;
using lynetest::RemoteClient;

class ControlServerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!EcdsaP256::isSupported())
            QSKIP("Pas de vérification de signature sur cette plateforme : la télécommande y est fermée, rien à essayer.");
    }

    void init()
    {
        // Un vrai service de trois diapositives dans une bibliothèque temporaire.
        m_journal = new Journal;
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

        m_server = new LocalControlServer(m_live, m_library, this);
        QVERIFY2(m_server->start(0, false), qPrintable(m_server->errorText()));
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
        delete m_journal;
    }

    // --- Démarrage -----------------------------------------------------------------

    void listensOnLoopbackByDefault()
    {
        QVERIFY(m_server->isListening());
        QVERIFY(!m_server->isLanEnabled());
        QVERIFY(!m_server->isSecure());
        QVERIFY(m_server->address().startsWith("ws://127.0.0.1:"));
        QCOMPARE(m_server->pairingCode().size(), 6);
        QVERIFY(m_server->pairingSecondsLeft() > 100);
        QVERIFY(m_server->pairingSecretForTests().size() >= 22);  // 128 bits en base64url
        QVERIFY(!m_server->installationId().isEmpty());
        QCOMPARE(m_server->deviceCount(), 0);
    }

    void helloCarriesAFreshChallenge()
    {
        RemoteClient a(m_server->address());
        RemoteClient b(m_server->address());
        QVERIFY(a.waitHello() && b.waitHello());
        const QJsonObject hello = a.hello();
        QCOMPARE(hello.value("protocol").toString(), QString("lyne-control"));
        QCOMPARE(hello.value("protocol_version").toInt(), 2);
        QCOMPARE(hello.value("installation_id").toString(), m_server->installationId());
        QCOMPARE(hello.value("secure").toBool(true), false);
        QVERIFY(hello.value("nonce").toString().size() >= 43);  // 256 bits
        QVERIFY(!hello.value("connection_id").toString().isEmpty());
        // Chaque connexion a son propre défi.
        QVERIFY(hello.value("nonce") != b.hello().value("nonce"));
        QVERIFY(hello.value("connection_id") != b.hello().value("connection_id"));
        // Le salut ne révèle ni code ni secret de jumelage.
        const QByteArray raw = QJsonDocument(hello).toJson();
        QVERIFY(!raw.contains(m_server->pairingCode().toUtf8()));
        QVERIFY(!raw.contains(m_server->pairingSecretForTests().toUtf8()));
    }

    void refusesCommandsBeforePairing()
    {
        RemoteClient client(m_server->address());
        QVERIFY(client.waitHello());
        const QJsonObject result = client.command("show.next");
        QCOMPARE(result.value("status").toString(), QString("rejected"));
        QCOMPARE(errorCode(result), QString("not_authenticated"));
        QVERIFY(!client.lastCommandWasAccepted());
        QCOMPARE(m_live->liveSlide(), 0);  // rien n'a bougé
    }

    // --- Jumelage ---------------------------------------------------------------------

    void pairingBySecretNeedsOperatorApproval()
    {
        QSignalSpy requested(m_server, &LocalControlServer::approvalRequested);
        const QString pairingId = m_server->pairingIdForTests();
        const QString secret = m_server->pairingSecretForTests();
        RemoteClient phone(m_server->address());
        QVERIFY(phone.waitHello());

        // Le bon secret ne suffit pas : l'appareil attend la décision de l'opérateur.
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.pairWithSecret(pairingId, secret, "Téléphone de Marc", "iPhone").value("type").toString(), QString("pair.pending"));
        QCOMPARE(m_server->sessionCount(), 0);
        QCOMPARE(m_server->deviceCount(), 0);
        QCOMPARE(requested.count(), 1);
        const QVariantMap pending = m_server->pendingRequests().constFirst().toMap();
        QCOMPARE(pending.value("name").toString(), QString("Téléphone de Marc"));
        QCOMPARE(pending.value("platform").toString(), QString("iPhone"));
        QCOMPARE(pending.value("pairingId").toString(), pairingId);
        QCOMPARE(errorCode(phone.command("show.next")), QString("not_authenticated"));
        QCOMPARE(m_live->liveSlide(), 0);

        // Le secret a servi : un autre jumelage est proposé, et l'ancien ne vaut plus rien.
        QVERIFY(m_server->pairingIdForTests() != pairingId);
        RemoteClient late(m_server->address());
        QVERIFY(late.waitHello());
        QCOMPARE(errorCode(late.pairWithSecret(pairingId, secret)), QString("pairing_failed"));

        QVERIFY(!m_server->approve(pairingId, "administrateur"));  // rôle inconnu : rien n'est accordé
        QVERIFY(!m_server->approve("jumelage-inconnu", "operator"));
        QCOMPARE(m_server->deviceCount(), 0);

        QVERIFY(m_server->approve(pairingId, "assistant"));
        const QJsonObject approved = phone.waitFor("pair.approved", from);
        QCOMPARE(approved.value("role").toString(), QString("assistant"));
        QCOMPARE(approved.value("protocol_version").toInt(), 2);
        const QString deviceId = approved.value("device_id").toString();
        QVERIFY(!deviceId.isEmpty());
        QVERIFY(approved.value("scopes").toArray().contains("show.navigate"));
        QVERIFY(!approved.value("scopes").toArray().contains("show.jump"));
        // Aucun jeton réutilisable n'est remis : l'appareil se reconnectera en signant un défi.
        QVERIFY(!approved.contains("token") && !approved.contains("secret"));

        // L'état initial suit, avec sa révision.
        const QJsonObject snapshot = phone.waitFor("state.snapshot", from);
        QVERIFY(snapshot.value("state_revision").toDouble() >= 1);
        QCOMPARE(snapshot.value("state").toObject().value("slide_label").toString(), QString("Un"));

        QCOMPARE(m_server->sessionCount(), 1);
        QCOMPARE(m_server->deviceCount(), 1);
        QVERIFY(m_server->pendingRequests().isEmpty());
        QVERIFY(!m_server->approve(pairingId, "operator"));  // une demande ne s'approuve qu'une fois

        // Ce qui est gardé : la clé PUBLIQUE et son empreinte, rien d'autre.
        const PairedDevice stored = m_server->store().device(deviceId);
        QCOMPARE(stored.name, QString("Téléphone de Marc"));
        QCOMPARE(stored.publicKey, phone.publicKeyText());
        QCOMPARE(stored.role, QString("assistant"));
        QCOMPARE(m_server->store().pending(pairingId).status, QString("approved"));
        QVERIFY(m_server->store().pending(pairingId).secretHash != secret);
    }

    void pairingByShortCodeIsAFallback()
    {
        const QString pairingId = m_server->pairingIdForTests();
        RemoteClient tablet(m_server->address());
        QVERIFY(tablet.waitHello());
        const qsizetype from = tablet.messageCount();
        QCOMPARE(tablet.pairWithCode(m_server->pairingCode(), "Tablette").value("type").toString(), QString("pair.pending"));
        QVERIFY(m_server->approve(pairingId, "viewer"));
        QCOMPARE(tablet.waitFor("pair.approved", from).value("role").toString(), QString("viewer"));
    }

    void wrongSecretsAreCountedThenThePairingIsLocked()
    {
        const QString pairingId = m_server->pairingIdForTests();
        const QString secret = m_server->pairingSecretForTests();
        const QString code = m_server->pairingCode();

        for (int i = 0; i < LocalControlServer::kMaxPairingAttempts; ++i) {
            RemoteClient attacker(m_server->address());
            QVERIFY(attacker.waitHello());
            const QJsonObject reply = i % 2 == 0 ? attacker.pairWithSecret(pairingId, "mauvais-secret-" + QString::number(i))
                                                 : attacker.pairWithCode(code == "000000" ? "111111" : "000000");
            QCOMPARE(errorCode(reply), QString("pairing_failed"));
        }

        // Cinq essais refusés : ce jumelage est abandonné, même pour qui a le bon secret.
        QCOMPARE(m_server->store().pending(pairingId).status, QString("locked"));
        QVERIFY(m_server->pairingIdForTests() != pairingId);
        RemoteClient late(m_server->address());
        QVERIFY(late.waitHello());
        QCOMPARE(errorCode(late.pairWithSecret(pairingId, secret)), QString("pairing_failed"));
        QCOMPARE(m_server->deviceCount(), 0);
        QVERIFY(m_server->pendingRequests().isEmpty());
    }

    void pairingRequiresProofOfTheDeviceKey()
    {
        const QString pairingId = m_server->pairingIdForTests();
        const QString secret = m_server->pairingSecretForTests();
        RemoteClient phone(m_server->address());
        QVERIFY(phone.waitHello());

        // Clé publique d'un autre appareil, signature par la sienne : refusé.
        const EcdsaP256::KeyPair other = EcdsaP256::KeyPair::generate();
        QJsonObject forged = phone.pairMessage();
        forged.insert("public_key", lynetest::b64url(other.publicKey()));
        forged.insert("pairing_id", pairingId);
        forged.insert("secret", secret);
        QCOMPARE(errorCode(phone.request(forged)), QString("invalid_key"));

        // Clé publique qui n'est pas un point de la courbe.
        QJsonObject garbage = phone.pairMessage();
        garbage.insert("public_key", lynetest::b64url(QByteArray(65, 'x')));
        garbage.insert("pairing_id", pairingId);
        garbage.insert("secret", secret);
        QCOMPARE(errorCode(phone.request(garbage)), QString("invalid_key"));
        QVERIFY(m_server->pendingRequests().isEmpty());

        // Avec sa vraie clé, la demande passe.
        QCOMPARE(phone.pairWithSecret(pairingId, secret).value("type").toString(), QString("pair.pending"));
    }

    void refusedDeviceIsDisconnected()
    {
        const QString pairingId = m_server->pairingIdForTests();
        RemoteClient stranger(m_server->address());
        QVERIFY(stranger.waitHello());
        const qsizetype from = stranger.messageCount();
        QCOMPARE(stranger.pairWithSecret(pairingId, m_server->pairingSecretForTests(), "Inconnu").value("type").toString(),
                 QString("pair.pending"));
        m_server->refuse(pairingId);

        QCOMPARE(errorCode(stranger.waitFor("error", from)), QString("pairing_refused"));
        QVERIFY(stranger.waitClosed());
        QCOMPARE(m_server->sessionCount(), 0);
        QCOMPARE(m_server->deviceCount(), 0);
        QCOMPARE(m_server->store().pending(pairingId).status, QString("refused"));
    }

    void unansweredRequestExpires()
    {
        m_server->setApprovalTimeout(1);
        const QString pairingId = m_server->pairingIdForTests();
        RemoteClient phone(m_server->address());
        QVERIFY(phone.waitHello());
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.pairWithSecret(pairingId, m_server->pairingSecretForTests()).value("type").toString(), QString("pair.pending"));

        QCOMPARE(errorCode(phone.waitFor("error", from)), QString("pairing_expired"));
        QVERIFY(phone.waitClosed());
        QCOMPARE(m_server->deviceCount(), 0);
        QCOMPARE(m_server->store().pending(pairingId).status, QString("expired"));
    }

    void pairingAttemptsAreRateLimitedPerAddress()
    {
        // Dix demandes en cinq minutes depuis une même adresse, pas une de plus.
        for (int i = 0; i < 10; ++i) {
            RemoteClient client(m_server->address());
            QVERIFY(client.waitHello());
            QCOMPARE(errorCode(client.pairWithCode("999999")), QString("pairing_failed"));
        }
        RemoteClient eleventh(m_server->address());
        QVERIFY(eleventh.waitHello());
        QCOMPARE(errorCode(eleventh.pairWithCode(m_server->pairingCode())), QString("rate_limited"));  // même avec le bon code
        QVERIFY(eleventh.waitClosed());
        QCOMPARE(m_server->deviceCount(), 0);
    }

    // --- Authentification -----------------------------------------------------------------

    void reconnectsBySigningTheChallenge()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "operator", "Téléphone");
        QTRY_COMPARE(m_server->sessionCount(), 0);  // la première connexion est fermée

        RemoteClient again(m_server->address(), {}, {}, key);
        QVERIFY(again.waitHello());
        const QJsonObject reply = again.authenticate(deviceId);
        QCOMPARE(reply.value("type").toString(), QString("auth.ok"));
        QCOMPARE(reply.value("role").toString(), QString("operator"));
        QCOMPARE(reply.value("device_id").toString(), deviceId);
        QVERIFY(!reply.contains("token"));
        QVERIFY(again.waitFor("state.snapshot").value("state_revision").toDouble() >= 1);
        QCOMPARE(again.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);
        QVERIFY(m_server->store().device(deviceId).lastSeenAt.isValid());
    }

    void authRejectsReplayForgeryAndStaleChallenges()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "operator");

        // Rejeu : une signature valide pour une connexion ne vaut rien sur une autre.
        RemoteClient first(m_server->address(), {}, {}, key);
        QVERIFY(first.waitHello());
        const QJsonObject captured = first.authMessage(deviceId);
        RemoteClient replay(m_server->address(), {}, {}, key);
        QVERIFY(replay.waitHello());
        QCOMPARE(errorCode(replay.request(captured)), QString("auth_failed"));
        QVERIFY(replay.waitClosed());
        QCOMPARE(first.request(captured).value("type").toString(), QString("auth.ok"));  // sur sa propre connexion, elle vaut

        // Autre clé pour le même appareil.
        RemoteClient thief(m_server->address());
        QVERIFY(thief.waitHello());
        QCOMPARE(errorCode(thief.authenticate(deviceId)), QString("auth_failed"));
        QVERIFY(thief.waitClosed());

        // Appareil inconnu.
        RemoteClient unknown(m_server->address(), {}, {}, key);
        QVERIFY(unknown.waitHello());
        QCOMPARE(errorCode(unknown.authenticate("00000000-0000-0000-0000-000000000000")), QString("auth_failed"));

        // Signature faite pour un autre poste.
        RemoteClient elsewhere(m_server->address(), {}, {}, key);
        QVERIFY(elsewhere.waitHello());
        QCOMPARE(errorCode(elsewhere.request(elsewhere.authMessage(deviceId, QDateTime::currentDateTimeUtc(), "autre-installation"))),
                 QString("auth_failed"));

        // Horloge de l'appareil très décalée : refus explicite, pas une énigme.
        RemoteClient skewed(m_server->address(), {}, {}, key);
        QVERIFY(skewed.waitHello());
        QCOMPARE(errorCode(skewed.request(skewed.authMessage(deviceId, QDateTime::currentDateTimeUtc().addSecs(7200)))),
                 QString("clock_skew"));

        // Défi trop ancien.
        m_server->setNonceValidity(1);
        RemoteClient slow(m_server->address(), {}, {}, key);
        QVERIFY(slow.waitHello());
        QTest::qWait(2200);
        QCOMPARE(errorCode(slow.authenticate(deviceId)), QString("nonce_expired"));
        QVERIFY(slow.waitClosed());

        QCOMPARE(m_server->sessionCount(), 1);  // seule la connexion légitime est ouverte
    }

    void repeatedAuthFailuresAreRateLimited()
    {
        for (int i = 0; i < 10; ++i) {
            RemoteClient client(m_server->address());
            QVERIFY(client.waitHello());
            QCOMPARE(errorCode(client.authenticate("appareil-inconnu")), QString("auth_failed"));
        }
        RemoteClient blocked(m_server->address());
        QVERIFY(blocked.waitHello());
        QCOMPARE(errorCode(blocked.authenticate("appareil-inconnu")), QString("rate_limited"));
    }

    // --- Persistance et révocation ---------------------------------------------------------

    void devicesSurviveARestartOfTheStation()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "assistant", "Tablette de l'assistant");

        // Arrêt du serveur, puis nouvelle instance sur la même base : comme une relance de Lyne Studio.
        m_server->stop();
        delete m_server;
        m_server = new LocalControlServer(m_live, m_library, this);
        QCOMPARE(m_server->deviceCount(), 1);
        QVERIFY(m_server->start(0, false));

        const QVariantMap listed = m_server->devices().constFirst().toMap();
        QCOMPARE(listed.value("name").toString(), QString("Tablette de l'assistant"));
        QCOMPARE(listed.value("role").toString(), QString("assistant"));
        QCOMPARE(listed.value("connected").toBool(), false);
        QCOMPARE(m_server->store().openSessionCount(), 0);  // aucune session fantôme

        RemoteClient again(m_server->address(), {}, {}, key);
        QVERIFY(again.waitHello());
        QCOMPARE(again.authenticate(deviceId).value("type").toString(), QString("auth.ok"));
        QCOMPARE(again.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_server->devices().constFirst().toMap().value("connected").toBool(), true);
    }

    void revocationClosesTheSessionAndBlocksTheDevice()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "operator", "Téléphone perdu");
        RemoteClient phone(m_server->address(), {}, {}, key);
        QVERIFY(phone.waitHello());
        QCOMPARE(phone.authenticate(deviceId).value("type").toString(), QString("auth.ok"));

        // Une commande est en file quand l'opérateur retire l'accès : elle n'est jamais appliquée.
        m_server->setQueuePaused(true);
        const qsizetype from = phone.messageCount();
        phone.sendRaw({ { "type", "command" }, { "protocol_version", 2 }, { "command_id", "cmd-en-file" },
                        { "idempotency_key", "cmd-en-file" }, { "sequence", 1 }, { "command", "show.next" } });
        QVERIFY(QTest::qWaitFor([&] {
            for (qsizetype i = from; i < phone.messageCount(); ++i) {
                if (phone.messages().at(i).value("status").toString() == "accepted")
                    return true;
            }
            return false;
        }, 3000));

        QVERIFY(m_server->revokeDevice(deviceId));
        m_server->setQueuePaused(false);
        QVERIFY(!phone.waitFor("revoked", from).isEmpty());
        QVERIFY(phone.waitClosed());
        QCOMPARE(m_live->liveSlide(), 0);  // la commande en file n'a pas été appliquée
        // Elle est consignée comme retirée de la file, sans issue : elle n'a jamais été appliquée.
        QCOMPARE(m_server->store().commandOutcome("cmd-en-file"), QString());
        bool dropped = false;
        for (const ControlAuditEvent &event : m_server->store().auditEvents(50, deviceId))
            dropped = dropped || (event.eventType == "command.dropped" && event.metadata.value("command_id").toString() == "cmd-en-file");
        QVERIFY(dropped);
        QCOMPARE(m_server->sessionCount(), 0);
        QCOMPARE(m_server->deviceCount(), 0);
        QCOMPARE(m_server->store().device(deviceId).authEpoch, 2);
        QVERIFY(!m_server->revokeDevice(deviceId));  // déjà fait

        // Nouvelle connexion avec la même clé : refusée, avec le motif.
        RemoteClient back(m_server->address(), {}, {}, key);
        QVERIFY(back.waitHello());
        QCOMPARE(errorCode(back.authenticate(deviceId)), QString("device_revoked"));
        QVERIFY(back.waitClosed());

        // Et cette clé ne peut pas être jumelée de nouveau.
        RemoteClient retry(m_server->address(), {}, {}, key);
        QVERIFY(retry.waitHello());
        QCOMPARE(errorCode(retry.pairWithSecret(m_server->pairingIdForTests(), m_server->pairingSecretForTests())), QString("key_revoked"));

        // La liste garde l'appareil révoqué jusqu'à ce qu'on l'efface.
        QCOMPARE(m_server->devices().size(), 1);
        QCOMPARE(m_server->devices().constFirst().toMap().value("active").toBool(), false);
        QCOMPARE(m_server->purgeRevokedDevices(), 1);
        QVERIFY(m_server->devices().isEmpty());
    }

    void revokingOneDeviceLeavesTheOthers()
    {
        const EcdsaP256::KeyPair keyA = EcdsaP256::KeyPair::generate();
        const EcdsaP256::KeyPair keyB = EcdsaP256::KeyPair::generate();
        const QString a = pairDevice(keyA, "operator", "Premier");
        const QString b = pairDevice(keyB, "operator", "Second");
        RemoteClient first(m_server->address(), {}, {}, keyA);
        RemoteClient second(m_server->address(), {}, {}, keyB);
        QVERIFY(first.waitHello() && second.waitHello());
        QCOMPARE(first.authenticate(a).value("type").toString(), QString("auth.ok"));
        QCOMPARE(second.authenticate(b).value("type").toString(), QString("auth.ok"));

        QVERIFY(m_server->revokeDevice(a));
        QVERIFY(first.waitClosed());
        QCOMPARE(second.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_server->sessionCount(), 1);

        // Fermer les sessions ne retire aucune autorisation.
        m_server->closeAllSessions();
        QVERIFY(second.waitClosed());
        QCOMPARE(m_server->deviceCount(), 1);
        QCOMPARE(m_server->revokeAllDevices(), 1);
        QCOMPARE(m_server->deviceCount(), 0);
    }

    void alreadyPairedDeviceIsToldSo()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "viewer");
        RemoteClient again(m_server->address(), {}, {}, key);
        QVERIFY(again.waitHello());
        const QJsonObject reply = again.pairWithSecret(m_server->pairingIdForTests(), m_server->pairingSecretForTests());
        QCOMPARE(errorCode(reply), QString("already_registered"));
        QCOMPARE(reply.value("error").toObject().value("device_id").toString(), deviceId);
        QCOMPARE(m_server->deviceCount(), 1);
    }

    // --- Capacités --------------------------------------------------------------------------

    void capabilitiesAreEnforcedByTheStation()
    {
        const EcdsaP256::KeyPair assistantKey = EcdsaP256::KeyPair::generate();
        const EcdsaP256::KeyPair viewerKey = EcdsaP256::KeyPair::generate();
        const QString assistantId = pairDevice(assistantKey, "assistant");
        const QString viewerId = pairDevice(viewerKey, "viewer");
        RemoteClient assistant(m_server->address(), {}, {}, assistantKey);
        RemoteClient viewer(m_server->address(), {}, {}, viewerKey);
        QVERIFY(assistant.waitHello() && viewer.waitHello());
        QCOMPARE(assistant.authenticate(assistantId).value("type").toString(), QString("auth.ok"));
        QCOMPARE(viewer.authenticate(viewerId).value("type").toString(), QString("auth.ok"));

        // Assistant : avancer, reculer, noir, sécurité — et rien d'autre, quoi qu'il envoie.
        QCOMPARE(assistant.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(assistant.command("show.previous").value("status").toString(), QString("applied"));
        QCOMPARE(assistant.command("output.black", { { "on", true } }).value("status").toString(), QString("applied"));
        QVERIFY(m_live->isBlack());
        QCOMPARE(assistant.command("output.black", { { "on", false } }).value("status").toString(), QString("applied"));
        for (const char *name : { "output.clear_text", "output.clear_media", "output.clear_all", "show.start", "media.play", "media.stop" }) {
            const QJsonObject result = assistant.command(name);
            QCOMPARE(result.value("status").toString(), QString("rejected"));
            QCOMPARE(errorCode(result), QString("forbidden"));
            QVERIFY(!assistant.lastCommandWasAccepted());  // refusée avant toute mise en file
        }
        QCOMPARE(errorCode(assistant.command("show.goto", { { "item", 0 }, { "slide", 2 } })), QString("forbidden"));
        QVERIFY(!m_live->isTextCleared() && !m_live->isMediaCleared());
        QCOMPARE(m_live->liveSlide(), 0);

        // Lecture seule : l'état, et rien qui change l'affichage.
        QCOMPARE(viewer.command("state.get").value("status").toString(), QString("applied"));
        QCOMPARE(errorCode(viewer.command("show.next")), QString("forbidden"));
        QCOMPARE(errorCode(viewer.command("output.black")), QString("forbidden"));
        QCOMPARE(m_live->liveSlide(), 0);
        QVERIFY(!m_live->isBlack());

        // L'opérateur accorde une capacité : effet immédiat sur la session ouverte.
        qsizetype from = viewer.messageCount();
        QVERIFY(m_server->setDeviceScope(viewerId, "show.navigate", true));
        QVERIFY(viewer.waitFor("session.updated", from).value("scopes").toArray().contains("show.navigate"));
        QCOMPARE(viewer.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);
        bool custom = false;
        for (const QVariant &device : m_server->devices())
            custom = custom || device.toMap().value("roleLabel").toString().contains("personnalisé");
        QVERIFY(custom);

        // … et la retire : effet immédiat aussi.
        QVERIFY(m_server->setDeviceRole(viewerId, "viewer"));
        QCOMPARE(errorCode(viewer.command("show.next")), QString("forbidden"));
        QVERIFY(!m_server->setDeviceScope(viewerId, "poste.administrer", true));  // capacité inconnue
        QVERIFY(!m_server->setDeviceRole(viewerId, "roi"));

        // Sans « show.read », le déroulé et le texte ne sont plus envoyés.
        from = viewer.messageCount();
        QVERIFY(m_server->setDeviceScope(viewerId, "show.read", false));
        const QJsonObject filtered = viewer.waitFor("state.snapshot", from).value("state").toObject();
        QVERIFY(filtered.contains("slide_index"));
        QVERIFY(!filtered.contains("rundown") && !filtered.contains("slide_text"));
        QVERIFY(filtered.contains("black"));
    }

    void commandScopesCoverEveryCommand()
    {
        for (const char *command : { "state.get", "show.next", "show.previous", "show.goto", "show.start", "output.black", "output.safety",
                                     "output.clear_text", "output.clear_media", "output.clear_all", "media.play", "media.pause",
                                     "media.stop" }) {
            const QString scope = LocalControlServer::requiredScope(command);
            QVERIFY2(LocalControlServer::allScopes().contains(scope), command);
            QVERIFY2(LocalControlServer::defaultScopes("operator").contains(scope), command);
        }
        QVERIFY(LocalControlServer::requiredScope("stream.start").isEmpty());
        // Aucun rôle ne donne plus que le régisseur, et la lecture seule ne commande rien.
        for (const QString &scope : LocalControlServer::defaultScopes("viewer"))
            QVERIFY(scope.endsWith(".read"));
        QVERIFY(LocalControlServer::defaultScopes("inconnu").isEmpty());
    }

    // --- Commandes ----------------------------------------------------------------------------

    void commandsAreAcceptedThenAppliedWithANewRevision()
    {
        RemoteClient remote(m_server->address());
        connectOperator(remote);
        const qint64 before = remote.stateRevision();
        QVERIFY(before >= 1);

        const QJsonObject result = remote.command("show.next");
        QVERIFY(remote.lastCommandWasAccepted());  // « accepted » à la mise en file…
        QCOMPARE(result.value("status").toString(), QString("applied"));  // … « applied » après application réelle
        QCOMPARE(qint64(result.value("applied_state_revision").toDouble()), before + 1);
        QCOMPARE(m_live->liveSlide(), 1);
        QCOMPARE(remote.stateRevision(), before + 1);
        QCOMPARE(remote.state().value("slide_label").toString(), QString("Deux"));

        // Bascule sans argument, puis état explicite.
        QCOMPARE(remote.command("output.safety").value("status").toString(), QString("applied"));
        QVERIFY(m_live->isSafety());
        QCOMPARE(remote.command("output.safety", { { "on", false } }).value("status").toString(), QString("applied"));
        QVERIFY(!m_live->isSafety());
        QCOMPARE(remote.command("output.clear_text", { { "on", true } }).value("status").toString(), QString("applied"));
        QVERIFY(m_live->isTextCleared());
        QCOMPARE(remote.command("show.goto", { { "item", 0 }, { "slide", 2 } }).value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 2);
        QCOMPARE(remote.command("show.start").value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 0);

        const QJsonObject got = remote.command("state.get");
        QCOMPARE(got.value("result").toObject().value("state").toObject().value("slide_index").toInt(), 0);
        QVERIFY(!m_server->lastCommand().isEmpty());
    }

    void aRepeatedCommandIsAppliedOnlyOnce()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "operator");
        RemoteClient remote(m_server->address(), {}, {}, key);
        QVERIFY(remote.waitHello());
        QCOMPARE(remote.authenticate(deviceId).value("type").toString(), QString("auth.ok"));

        CommandOptions options;
        options.idempotencyKey = "appui-unique";
        const QJsonObject first = remote.command("show.next", {}, options);
        QCOMPARE(first.value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);

        // Même clé d'idempotence, nouvel envoi : résultat d'origine, rien n'est rejoué.
        const QJsonObject second = remote.command("show.next", {}, options);
        QCOMPARE(second.value("status").toString(), QString("applied"));
        QCOMPARE(second.value("duplicate").toBool(), true);
        QCOMPARE(second.value("applied_state_revision"), first.value("applied_state_revision"));
        QVERIFY(!remote.lastCommandWasAccepted());
        QCOMPARE(m_live->liveSlide(), 1);

        // Même après une coupure et une reconnexion (cas réel : résultat perdu en route).
        remote.close();
        RemoteClient again(m_server->address(), {}, {}, key);
        QVERIFY(again.waitHello());
        QCOMPARE(again.authenticate(deviceId).value("type").toString(), QString("auth.ok"));
        const QJsonObject third = again.command("show.next", {}, options);
        QCOMPARE(third.value("duplicate").toBool(), true);
        QCOMPARE(third.value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);

        // Une clé neuve, elle, avance bien.
        QCOMPARE(again.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 2);
    }

    void aCommandLostBeforeBeingAppliedCanBePresentedAgain()
    {
        const EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
        const QString deviceId = pairDevice(key, "operator");
        RemoteClient remote(m_server->address(), {}, {}, key);
        QVERIFY(remote.waitHello());
        QCOMPARE(remote.authenticate(deviceId).value("type").toString(), QString("auth.ok"));

        // La commande est en file quand la liaison tombe : elle n'est pas appliquée.
        m_server->setQueuePaused(true);
        const qsizetype from = remote.messageCount();
        remote.sendRaw({ { "type", "command" }, { "protocol_version", 2 }, { "command_id", "cmd-perdue" },
                         { "idempotency_key", "cmd-perdue" }, { "sequence", 1 }, { "command", "show.next" } });
        QVERIFY(QTest::qWaitFor([&] { return remote.messageCount() > from; }, 3000));
        remote.close();
        QTRY_COMPARE(m_server->sessionCount(), 0);
        m_server->setQueuePaused(false);
        QCOMPARE(m_live->liveSlide(), 0);

        // L'appareil revient et représente la MÊME commande : elle est appliquée, une seule fois.
        RemoteClient again(m_server->address(), {}, {}, key);
        QVERIFY(again.waitHello());
        QCOMPARE(again.authenticate(deviceId).value("type").toString(), QString("auth.ok"));
        CommandOptions same;
        same.commandId = "cmd-perdue";
        same.idempotencyKey = "cmd-perdue";
        const QJsonObject result = again.command("show.next", {}, same);
        QCOMPARE(result.value("status").toString(), QString("applied"));
        QVERIFY(!result.value("duplicate").toBool());
        QCOMPARE(m_live->liveSlide(), 1);
        QCOMPARE(again.command("show.next", {}, same).value("duplicate").toBool(), true);
        QCOMPARE(m_live->liveSlide(), 1);
        QCOMPARE(m_server->store().commandOutcome("cmd-perdue"), QString("applied"));
    }

    void staleOrRepeatedSequencesAreRejected()
    {
        RemoteClient remote(m_server->address());
        connectOperator(remote);

        CommandOptions fifth;
        fifth.sequence = 5;
        QCOMPARE(remote.command("show.next", {}, fifth).value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);

        // Même séquence, ou plus ancienne : refusée sans rien toucher.
        QCOMPARE(errorCode(remote.command("show.next", {}, fifth)), QString("stale_sequence"));
        CommandOptions third;
        third.sequence = 3;
        QCOMPARE(errorCode(remote.command("show.next", {}, third)), QString("stale_sequence"));
        QCOMPARE(m_live->liveSlide(), 1);

        CommandOptions sixth;
        sixth.sequence = 6;
        QCOMPARE(remote.command("show.next", {}, sixth).value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 2);
    }

    void expectedRevisionPreventsActingOnAnOutdatedView()
    {
        RemoteClient remote(m_server->address());
        connectOperator(remote);
        const qint64 seen = remote.stateRevision();

        // L'opérateur avance sur le poste pendant que la télécommande s'apprête à envoyer « suivant ».
        QVERIFY(m_live->next());
        QTRY_COMPARE(remote.stateRevision(), seen + 1);

        CommandOptions outdated;
        outdated.expectedRevision = double(seen);
        const QJsonObject refused = remote.command("show.next", {}, outdated);
        QCOMPARE(refused.value("status").toString(), QString("rejected"));
        QCOMPARE(errorCode(refused), QString("state_conflict"));
        QCOMPARE(qint64(refused.value("current_state_revision").toDouble()), seen + 1);
        QCOMPARE(m_live->liveSlide(), 1);  // pas de double avance

        CommandOptions current;
        current.expectedRevision = double(seen + 1);
        QCOMPARE(remote.command("show.next", {}, current).value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 2);
    }

    void tooOldCommandsExpireInsteadOfBeingApplied()
    {
        RemoteClient remote(m_server->address());
        connectOperator(remote);

        CommandOptions old;
        old.idempotencyKey = "commande-en-retard";
        old.ageMs = LocalControlServer::kCommandMaxAgeMs + 1000;
        const QJsonObject result = remote.command("show.next", {}, old);
        QCOMPARE(result.value("status").toString(), QString("expired"));
        QVERIFY(!remote.lastCommandWasAccepted());
        QCOMPARE(m_live->liveSlide(), 0);

        // La même commande renvoyée plus tard reste « expirée » : elle ne revient pas à la vie.
        old.ageMs = 0;
        const QJsonObject again = remote.command("show.next", {}, old);
        QCOMPARE(again.value("status").toString(), QString("expired"));
        QCOMPARE(again.value("duplicate").toBool(), true);
        QCOMPARE(m_live->liveSlide(), 0);
    }

    void refusalsAreReportedNeverFaked()
    {
        RemoteClient remote(m_server->address());
        connectOperator(remote);

        QJsonObject result = remote.command("show.previous");
        QCOMPARE(result.value("status").toString(), QString("rejected"));
        QCOMPARE(errorCode(result), QString("at_start"));
        QVERIFY(m_live->goTo(0, 2));
        QCOMPARE(errorCode(remote.command("show.next")), QString("at_end"));
        QCOMPARE(errorCode(remote.command("show.goto", { { "item", 0 }, { "slide", 99 } })), QString("out_of_range"));
        QCOMPARE(errorCode(remote.command("show.goto", { { "item", 7 } })), QString("out_of_range"));
        QCOMPARE(errorCode(remote.command("show.goto")), QString("bad_arguments"));
        QCOMPARE(errorCode(remote.command("stream.start")), QString("unknown_command"));
        QCOMPARE(m_live->liveSlide(), 2);
        // Aucun média à l'antenne (et pas de lecteur dans cet essai) : refus, pas un faux succès.
        for (const char *name : { "media.play", "media.pause", "media.stop" })
            QCOMPARE(errorCode(remote.command(name)), QString("no_media"));

        // Messages de l'ancien protocole : refus explicite.
        QCOMPARE(errorCode(remote.request({ { "type", "pair" }, { "code", "123456" } })), QString("unsupported_version"));
        QCOMPARE(errorCode(remote.request({ { "type", "auth" }, { "token", "abc" } })), QString("unsupported_version"));
        const QJsonObject legacy = remote.request({ { "type", "command" }, { "id", "1" }, { "name", "slide.next" } });
        QCOMPARE(legacy.value("status").toString(), QString("rejected"));
        QCOMPARE(errorCode(legacy), QString("unsupported_version"));
        QCOMPARE(errorCode(remote.request({ { "type", "danse" } })), QString("unknown_type"));
        QVERIFY(remote.isOpen());

        // Sans service ouvert, les commandes sont refusées, pas simulées.
        m_document->close();
        QCOMPARE(errorCode(remote.command("show.next")), QString("no_service"));
        QCOMPARE(remote.command("state.get").value("status").toString(), QString("applied"));
    }

    void stateChangesAreBroadcastInOrder()
    {
        RemoteClient remote(m_server->address());
        RemoteClient observer(m_server->address());
        connectOperator(remote);
        connectOperator(observer);
        const qint64 start = observer.stateRevision();

        // Changement fait sur le poste, puis par l'autre télécommande : l'observateur suit, dans l'ordre.
        m_live->setBlack(true);
        QTRY_COMPARE(observer.stateRevision(), start + 1);
        QCOMPARE(observer.state().value("black").toBool(), true);
        QCOMPARE(remote.command("show.next").value("status").toString(), QString("applied"));
        QTRY_COMPARE(observer.stateRevision(), start + 2);
        QCOMPARE(observer.state().value("slide_index").toInt(), 1);

        // Un changement qui ne touche pas l'état publié (sélection de l'opérateur) ne crée pas de révision.
        const int broadcasts = observer.countOfType("state.changed");
        m_live->selectSlide(0, 2);
        QTest::qWait(150);
        QCOMPARE(observer.countOfType("state.changed"), broadcasts);
        QCOMPARE(m_server->stateRevision(), start + 2);
    }

    // La télécommande n'apprend « en direct » que si la sortie de la salle affiche réellement.
    void remotesLearnWhetherTheRoomReallySeesTheProgram()
    {
        // La sortie de la salle, telle que la relèverait l'état d'antenne du poste.
        QString room = QStringLiteral("closed");
        AirStatus air([&] {
            AirInputs in;
            in.programLoaded = m_live->isOnAir();
            in.rehearsal = m_live->isRehearsal();
            in.programSince = m_live->programSince();
            in.programTitle = m_live->liveItemTitle();
            in.room = room;
            in.roomScreen = room == QLatin1String("closed") ? QString() : QStringLiteral("Projecteur");
            return in;
        });
        connect(m_live, &LiveSession::changed, &air, &AirStatus::refresh);
        air.refresh();
        m_server->setAirStatus(&air);

        RemoteClient remote(m_server->address());
        connectOperator(remote);
        QVERIFY(m_live->isOnAir() || m_live->start());
        QTRY_COMPARE(remote.state().value("on_air").toBool(), true);
        // Au programme, sortie fermée : pas « live ».
        QCOMPARE(remote.state().value("program_state").toString(), QString("program"));
        QCOMPARE(remote.state().value("room").toString(), QString("closed"));
        QCOMPARE(remote.state().value("stream").toString(), QString("unlinked"));

        // La sortie s'ouvre, puis le moteur confirme : la télécommande suit chaque étape.
        room = QStringLiteral("opening");
        air.refresh();
        QTRY_COMPARE(remote.state().value("room").toString(), QString("opening"));
        QCOMPARE(remote.state().value("program_state").toString(), QString("program"));
        room = QStringLiteral("showing");
        air.refresh();
        QTRY_COMPARE(remote.state().value("program_state").toString(), QString("live"));
        QCOMPARE(remote.state().value("room_screen").toString(), QString("Projecteur"));

        // Écran débranché : « live » tombe, le programme reste.
        room = QStringLiteral("lost");
        air.refresh();
        QTRY_COMPARE(remote.state().value("program_state").toString(), QString("program"));
        QCOMPARE(remote.state().value("room").toString(), QString("lost"));
        QCOMPARE(remote.state().value("on_air").toBool(), true);

        m_server->setAirStatus(nullptr);
        // Sans état d'antenne branché, le poste n'annonce jamais « live ».
        m_live->setBlack(true);
        QTRY_COMPARE(remote.state().value("black").toBool(), true);
        QCOMPARE(remote.state().value("program_state").toString(), QString("program"));
    }

    // --- Origines et noms -------------------------------------------------------------------------

    void foreignOriginsAndHostsAreTurnedAway()
    {
        RemoteClient foreign(m_server->address(), "https://site-inconnu.example");
        QVERIFY(foreign.waitClosed() || !foreign.isOpen());
        QVERIFY(foreign.messages().isEmpty());

        RemoteClient opaque(m_server->address(), "null");
        QVERIFY(opaque.waitClosed() || !opaque.isOpen());
        QVERIFY(opaque.messages().isEmpty());

        // Sans page servie, seule l'origine du serveur de développement local est admise.
        RemoteClient otherPort(m_server->address(), "http://127.0.0.1:9999");
        QVERIFY(otherPort.waitClosed() || !otherPort.isOpen());
        RemoteClient dev(m_server->address(), "http://localhost:5173");
        QVERIFY(dev.waitHello());

        // En-tête Host qui ne désigne pas ce poste (page d'un autre nom pointant ici) : pas de salut.
        QTcpSocket raw;
        raw.connectToHost(QHostAddress::LocalHost, quint16(m_server->port()));
        QVERIFY(raw.waitForConnected(3000));
        raw.write("GET / HTTP/1.1\r\nHost: regie.attaquant.example:" + QByteArray::number(m_server->port())
                  + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n\r\n");
        // Le serveur répond par une trame de fermeture ; cette socket brute n'achève pas
        // la fermeture WebSocket, on lit donc ce qui arrive pendant un instant.
        QByteArray received;
        (void)QTest::qWaitFor([&] {
            received += raw.readAll();
            return raw.state() == QAbstractSocket::UnconnectedState;
        }, 1500);
        received += raw.readAll();
        QVERIFY2(!received.contains("hello") && !received.contains("nonce"), received.constData());
        bool refusalLogged = false;
        for (const Journal::Entry &entry : m_journal->entries())
            refusalLogged = refusalLogged || entry.message.contains("nom d'hôte inattendu");
        QVERIFY(refusalLogged);
        raw.abort();

        // Même requête avec le bon nom : le salut arrive.
        QTcpSocket good;
        good.connectToHost(QHostAddress::LocalHost, quint16(m_server->port()));
        QVERIFY(good.waitForConnected(3000));
        good.write("GET / HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(m_server->port())
                   + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                     "Sec-WebSocket-Version: 13\r\n\r\n");
        QByteArray greeting;
        QVERIFY(QTest::qWaitFor([&] {
            greeting += good.readAll();
            return greeting.contains("nonce");
        }, 4000));
    }

    // --- Liaison chiffrée, sans repli -----------------------------------------------------------------

    void lanRequiresAValidCertificateAndNeverFallsBack()
    {
        m_server->stop();

        // Sans certificat : le réseau local reste fermé, et rien n'écoute « en clair à la place ».
        QVERIFY(!m_server->isLanAvailable());
        QVERIFY(m_server->lanUnavailableReason().contains("jamais"));
        QVERIFY(!m_server->start(0, true));
        QVERIFY(!m_server->isListening());
        QVERIFY(m_server->errorText().contains("Aucune liaison en clair"));

        lynetest::TestPki pki;
        if (!pki.ok())
            QSKIP(qPrintable("Autorité de test impossible à créer : " + pki.error));

        // Certificat que ce poste ne reconnaît pas (autorité de test non déclarée) : refusé dès la configuration.
        QVariantMap configured = m_server->setTlsFiles(pki.path("server.pem"), pki.path("server.key"), "localhost");
        QCOMPARE(configured.value("ok").toBool(), false);
        QVERIFY(configured.value("error").toString().contains("ne valide pas"));
        QVERIFY(!m_server->isLanAvailable());
        QVERIFY(!m_server->start(0, true));
        QVERIFY(!m_server->isListening());

        // Avec l'autorité de test admise pour l'essai : la configuration passe.
        m_server->setAdditionalTrustAnchors(pki.anchors());
        QVERIFY(!m_server->setTlsFiles(pki.path("server.pem"), pki.path("server.key"), "autre.exemple.test").value("ok").toBool());
        configured = m_server->setTlsFiles(pki.path("server.pem"), pki.path("server.key"), "localhost");
        QVERIFY2(configured.value("ok").toBool(), qPrintable(configured.value("error").toString()));
        QVERIFY(m_server->isLanAvailable());
        const QVariantMap status = m_server->tlsStatus();
        QCOMPARE(status.value("hostName").toString(), QString("localhost"));
        QVERIFY(status.value("ok").toBool());
        // Les réglages ne gardent que des chemins, jamais le contenu de la clé.
        const QByteArray stored = QJsonDocument(m_library->settingObject("remote.tls")).toJson();
        QVERIFY(stored.contains("server.key") && !stored.contains("PRIVATE KEY"));

        QVERIFY2(m_server->start(0, true), qPrintable(m_server->errorText()));
        QVERIFY(m_server->isSecure());
        QCOMPARE(m_server->address(), QString("wss://localhost:%1").arg(m_server->port()));

        // Client en clair sur le port chiffré : rien.
        RemoteClient plain(QString("ws://localhost:%1").arg(m_server->port()));
        QVERIFY(!plain.waitHello());
        // Client chiffré qui ne connaît pas l'autorité : il refuse le certificat (comme un téléphone).
        RemoteClient distrustful(m_server->address());
        QVERIFY(!distrustful.waitHello());

        // Client chiffré avec vérification complète : jumelage et commande passent.
        const QString pairingId = m_server->pairingIdForTests();
        RemoteClient phone(m_server->address(), {}, pki.anchors());
        QVERIFY(phone.waitHello());
        QCOMPARE(phone.hello().value("secure").toBool(), true);
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.pairWithSecret(pairingId, m_server->pairingSecretForTests(), "Téléphone chiffré").value("type").toString(),
                 QString("pair.pending"));
        QVERIFY(m_server->approve(pairingId, "operator"));
        QVERIFY(!phone.waitFor("pair.approved", from).isEmpty());
        QCOMPARE(phone.command("show.next").value("status").toString(), QString("applied"));
        QCOMPARE(m_live->liveSlide(), 1);

        // Certificat retiré : au prochain démarrage, le réseau local est de nouveau fermé.
        m_server->stop();
        m_server->clearTls();
        QVERIFY(!m_server->isLanAvailable());
        QVERIFY(!m_server->start(0, true));
        QVERIFY(!m_server->isListening());
        QVERIFY(m_server->start(0, false));  // le mode « ce poste » reste disponible
    }

    // --- Journal et secrets ------------------------------------------------------------------------------

    void nothingSecretIsLoggedOrStored()
    {
        const QString pairingId = m_server->pairingIdForTests();
        const QString secret = m_server->pairingSecretForTests();
        const QString code = m_server->pairingCode();

        RemoteClient wrong(m_server->address());
        QVERIFY(wrong.waitHello());
        wrong.pairWithSecret(pairingId, "secret-faux-mais-reconnaissable");

        RemoteClient phone(m_server->address());
        QVERIFY(phone.waitHello());
        const QString nonce = phone.hello().value("nonce").toString();
        const QJsonObject pairMessage = phone.pairMessage("Téléphone audité");
        const QString signature = pairMessage.value("signature").toString();
        QJsonObject withSecret = pairMessage;
        withSecret.insert("pairing_id", pairingId);
        withSecret.insert("secret", secret);
        const qsizetype from = phone.messageCount();
        QCOMPARE(phone.request(withSecret).value("type").toString(), QString("pair.pending"));
        QVERIFY(m_server->approve(pairingId, "operator"));
        const QString deviceId = phone.waitFor("pair.approved", from).value("device_id").toString();
        QCOMPARE(phone.command("show.next").value("status").toString(), QString("applied"));
        const QString appliedCommand = phone.lastCommandId();
        QCOMPARE(errorCode(phone.command("stream.start")), QString("unknown_command"));
        QVERIFY(m_server->revokeDevice(deviceId));

        // Le journal de contrôle raconte ce qui s'est passé…
        QStringList types;
        const QList<ControlAuditEvent> events = m_server->store().auditEvents(100);
        for (const ControlAuditEvent &event : events)
            types << event.eventType + ":" + event.outcome;
        for (const char *expected : { "pairing.requested:awaiting_approval", "device.paired:approved", "session.opened:ok",
                                      "command:applied", "device.revoked:done" })
            QVERIFY2(types.contains(expected), expected);
        QCOMPARE(m_server->store().commandOutcome(appliedCommand), QString("applied"));

        // … sans aucun secret : ni dans le journal de contrôle, ni dans le journal technique, ni sur le disque.
        QByteArray haystack;
        for (const ControlAuditEvent &event : events)
            haystack += QJsonDocument(event.metadata).toJson() + event.eventType.toUtf8() + event.outcome.toUtf8();
        for (const Journal::Entry &entry : m_journal->entries())
            haystack += entry.message.toUtf8() + '\n';
        QVERIFY(m_journal->entries().size() > 5);
        m_server->stop();
        m_library->close();
        for (const QString &suffix : { QString(), QString("-wal") }) {
            QFile file(m_dir->filePath("lyne-studio.sqlite") + suffix);
            if (file.open(QIODevice::ReadOnly))
                haystack += file.readAll();
        }
        for (const QString &forbidden : { secret, code, nonce, signature, QString("secret-faux-mais-reconnaissable") })
            QVERIFY2(!haystack.contains(forbidden.toUtf8()), qPrintable(forbidden.left(6) + "…"));
        QVERIFY(haystack.contains("Téléphone audité"));  // le contrôle porte bien sur des données réelles
        QVERIFY(m_library->open(m_dir->path()));
    }

private:
    // Jumelage complet d'un appareil (secret, approbation), puis déconnexion. Renvoie son identifiant.
    QString pairDevice(const EcdsaP256::KeyPair &key, const QString &role, const QString &name = "Test")
    {
        const QString pairingId = m_server->pairingIdForTests();
        RemoteClient client(m_server->address(), {}, {}, key);
        if (!client.waitHello())
            return {};
        const qsizetype from = client.messageCount();
        if (client.pairWithSecret(pairingId, m_server->pairingSecretForTests(), name).value("type").toString() != "pair.pending")
            return {};
        if (!m_server->approve(pairingId, role))
            return {};
        const QString deviceId = client.waitFor("pair.approved", from).value("device_id").toString();
        client.close();
        (void)QTest::qWaitFor([this] { return m_server->sessionCount() == 0; }, 3000);
        return deviceId;
    }

    // Jumelle et laisse connecté, avec toutes les capacités.
    void connectOperator(RemoteClient &client)
    {
        const QString pairingId = m_server->pairingIdForTests();
        QVERIFY(client.waitHello());
        const qsizetype from = client.messageCount();
        QCOMPARE(client.pairWithSecret(pairingId, m_server->pairingSecretForTests()).value("type").toString(), QString("pair.pending"));
        QVERIFY(m_server->approve(pairingId, "operator"));
        QVERIFY(!client.waitFor("pair.approved", from).isEmpty());
        QVERIFY(!client.waitFor("state.snapshot", from).isEmpty());
    }

    Journal *m_journal = nullptr;
    QTemporaryDir *m_dir = nullptr;
    Library *m_library = nullptr;
    ServiceDocument *m_document = nullptr;
    LiveSession *m_live = nullptr;
    LocalControlServer *m_server = nullptr;
};

QTEST_GUILESS_MAIN(ControlServerTest)
#include "tst_control_server.moc"
