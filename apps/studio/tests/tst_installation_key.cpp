// Clé du poste : création, signature, persistance, non-exportabilité.
//
// Le magasin réel est essayé dans un trousseau à part, créé dans un dossier
// temporaire : ces essais n'écrivent jamais dans le Trousseau de la session.

#include "cloud/InstallationKey.h"
#include "core/EcdsaP256.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

using namespace lyne;

namespace {

QByteArray keychainSearchList()
{
#ifdef Q_OS_MACOS
    QProcess process;
    process.start("/usr/bin/security", { "list-keychains" });
    process.waitForFinished(10000);
    return process.readAllStandardOutput();
#else
    return {};
#endif
}

void exercise(InstallationKeyStore &store)
{
    const QString label = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(!store.contains(label));
    QVERIFY(store.publicKey(label).isEmpty());
    QString error;
    QVERIFY(store.sign(label, "message", &error).isEmpty());
    QVERIFY(!error.isEmpty());

    error.clear();
    QVERIFY2(store.create(label, &error), qPrintable(error));
    QVERIFY(store.contains(label));
    const QByteArray publicKey = store.publicKey(label);
    QCOMPARE(publicKey.size(), EcdsaP256::kPublicKeySize);
    QVERIFY(EcdsaP256::isValidPublicKey(publicKey));

    // La signature se vérifie avec la clé publique, et seulement pour ce message.
    const QByteArray signature = store.sign(label, "lyne-sync-v1\nessai");
    QCOMPARE(signature.size(), EcdsaP256::kSignatureSize);
    QVERIFY(EcdsaP256::verify(publicKey, "lyne-sync-v1\nessai", signature));
    QVERIFY(!EcdsaP256::verify(publicKey, "lyne-sync-v1\nautre", signature));

    // Une étiquette ne sert qu'une fois ; deux étiquettes, deux clés.
    QVERIFY(!store.create(label, &error));
    const QString other = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(store.create(other));
    QVERIFY(store.publicKey(other) != publicKey);
    QVERIFY(!EcdsaP256::verify(publicKey, "m", store.sign(other, "m")));

    QVERIFY(store.remove(other));
    QVERIFY(!store.contains(other));
    QVERIFY(store.contains(label));
    QVERIFY(store.remove(label));
    QVERIFY(!store.contains(label));
    QVERIFY(!store.remove(label));
    QVERIFY(store.sign(label, "message").isEmpty());
}

} // namespace

class InstallationKeyTest : public QObject
{
    Q_OBJECT

private slots:
    void memoryStoreForTests()
    {
        if (!EcdsaP256::isSupported())
            QSKIP("Pas d'implémentation ECDSA P-256 sur cette plateforme : non vérifié ici.");
        const auto store = InstallationKeyStore::memory();
        QVERIFY(store->isAvailable());
        exercise(*store);
    }

    void keychainStoreInADedicatedKeychain()
    {
        QTemporaryDir directory;
        QString error;
        auto store = InstallationKeyStore::temporaryKeychain(directory.filePath("essai.keychain"), &error);
        if (!store)
            QSKIP(qPrintable("Trousseau d'essai indisponible : non vérifié ici. " + error));
        const QByteArray before = keychainSearchList();
        QVERIFY(store->isAvailable());
        exercise(*store);
        // La liste des trousseaux de l'utilisateur n'a pas bougé.
        QCOMPARE(keychainSearchList(), before);
    }

    void thePrivateKeyCannotLeaveTheKeychain()
    {
        QTemporaryDir directory;
        auto store = InstallationKeyStore::temporaryKeychain(directory.filePath("essai.keychain"));
        if (!store)
            QSKIP("Trousseau d'essai indisponible : non vérifié ici.");
        QVERIFY(store->create("poste"));
        QVERIFY(!store->privateKeyIsExportable("poste"));
        // … et elle signe quand même.
        QVERIFY(EcdsaP256::verify(store->publicKey("poste"), "m", store->sign("poste", "m")));
    }

    void theKeySurvivesClosingTheStore()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("essai.keychain");
        QByteArray publicKey;
        {
            auto store = InstallationKeyStore::temporaryKeychain(path);
            if (!store)
                QSKIP("Trousseau d'essai indisponible : non vérifié ici.");
            QVERIFY(store->create("poste"));
            publicKey = store->publicKey("poste");
        }
        auto reopened = InstallationKeyStore::temporaryKeychain(path);
        QVERIFY(reopened);
        QVERIFY(reopened->contains("poste"));
        QCOMPARE(reopened->publicKey("poste"), publicKey);
        QVERIFY(EcdsaP256::verify(publicKey, "après réouverture", reopened->sign("poste", "après réouverture")));
        QVERIFY(!reopened->create("poste"));
        QVERIFY(reopened->remove("poste"));
    }

    void systemStoreIsDescribedHonestly()
    {
        const auto store = InstallationKeyStore::system();
        QVERIFY(store);
        QVERIFY(!store->description().isEmpty());
#ifdef Q_OS_MACOS
        QVERIFY(store->isAvailable());
        // Lecture seule : une étiquette qui n'existe pas. Rien n'est écrit dans le Trousseau de la session.
        QVERIFY(!store->contains("essai-absent-" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
#else
        // Sans magasin protégé, la clé n'est pas créée du tout.
        QVERIFY(!store->isAvailable());
        QString error;
        QVERIFY(!store->create("poste", &error));
        QVERIFY(!error.isEmpty());
#endif
    }
};

QTEST_GUILESS_MAIN(InstallationKeyTest)
#include "tst_installation_key.moc"
