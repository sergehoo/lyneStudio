// Signatures ECDSA P-256 / SHA-256 : vecteurs de référence de la RFC 6979
// (contrôlés aussi avec une implémentation indépendante), refus de toute
// altération, et conversions de format.

#include "core/EcdsaP256.h"

#include <QtTest>

using namespace lyne;

namespace {

// RFC 6979, annexe A.2.5 : clé publique de la courbe P-256.
const QByteArray kPublicKey = QByteArray::fromHex(
    "04"
    "60FED4BA255A9D31C961EB74C6356D68C049B8923B61FA6CE669622E60F29FB6"
    "7903FE1008B8BC99A41AE9E95628BC64F2F1B20C2D7E9F5177A3C294D4462299");

// Signatures SHA-256 des messages « sample » et « test » (r ‖ s).
const QByteArray kSampleSignature = QByteArray::fromHex(
    "EFD48B2AACB6A8FD1140DD9CD45E81D69D2C877B56AAF991C34D0EA84EAF3716"
    "F7CB1C942D657C41D436C7A1B6E29F65F3E900DBB9AFF4064DC4AB2F843ACDA8");
const QByteArray kTestSignature = QByteArray::fromHex(
    "F1ABB023518351CD71D881567B1EA663ED3EFCF6C5132B354F28D3B0B7D38367"
    "019F4113742A2B14BD25926B49C649155F267E60D3814B4C0CC84250E46F0083");

} // namespace

class EcdsaTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!EcdsaP256::isSupported())
            QSKIP("Pas d'implémentation ECDSA P-256 sur cette plateforme : non vérifié ici.");
    }

    void acceptsReferenceVectors()
    {
        QCOMPARE(kPublicKey.size(), EcdsaP256::kPublicKeySize);
        QVERIFY(EcdsaP256::isValidPublicKey(kPublicKey));
        QVERIFY(EcdsaP256::verify(kPublicKey, "sample", kSampleSignature));
        QVERIFY(EcdsaP256::verify(kPublicKey, "test", kTestSignature));
    }

    void rejectsAnyAlteration()
    {
        // Autre message, signature d'un autre message, signature tronquée ou vide.
        QVERIFY(!EcdsaP256::verify(kPublicKey, "sample ", kSampleSignature));
        QVERIFY(!EcdsaP256::verify(kPublicKey, "sample", kTestSignature));
        QVERIFY(!EcdsaP256::verify(kPublicKey, "sample", kSampleSignature.left(63)));
        QVERIFY(!EcdsaP256::verify(kPublicKey, "sample", QByteArray()));
        QVERIFY(!EcdsaP256::verify(kPublicKey, "sample", QByteArray(64, '\0')));
        QVERIFY(!EcdsaP256::verify(kPublicKey, QByteArray(), kSampleSignature));

        // Un seul bit changé, à chaque octet de la signature.
        for (int i = 0; i < kSampleSignature.size(); ++i) {
            QByteArray altered = kSampleSignature;
            altered[i] = char(altered.at(i) ^ 0x01);
            QVERIFY2(!EcdsaP256::verify(kPublicKey, "sample", altered), qPrintable(QString::number(i)));
        }

        // Une autre clé ne valide pas la signature.
        const EcdsaP256::KeyPair other = EcdsaP256::KeyPair::generate();
        QVERIFY(other.isValid());
        QVERIFY(!EcdsaP256::verify(other.publicKey(), "sample", kSampleSignature));
    }

    void rejectsMalformedPublicKeys()
    {
        QByteArray offCurve = kPublicKey;
        offCurve[40] = char(offCurve.at(40) ^ 0x01);  // le point n'est plus sur la courbe
        QVERIFY(!EcdsaP256::isValidPublicKey(offCurve));
        QVERIFY(!EcdsaP256::verify(offCurve, "sample", kSampleSignature));

        QByteArray compressed = kPublicKey.left(33);
        compressed[0] = 0x02;
        for (const QByteArray &key : { QByteArray(), kPublicKey.left(64), kPublicKey + QByteArray(1, 'x'), compressed,
                                       QByteArray(65, '\0'), QByteArray(1, '\x04') + QByteArray(64, '\0') }) {
            QVERIFY(!EcdsaP256::isValidPublicKey(key));
            QVERIFY(!EcdsaP256::verify(key, "sample", kSampleSignature));
        }
    }

    void generatedKeysSignAndVerify()
    {
        const EcdsaP256::KeyPair phone = EcdsaP256::KeyPair::generate();
        const EcdsaP256::KeyPair tablet = EcdsaP256::KeyPair::generate();
        QVERIFY(phone.isValid() && tablet.isValid());
        QCOMPARE(phone.publicKey().size(), EcdsaP256::kPublicKeySize);
        QCOMPARE(phone.publicKey().at(0), char(0x04));
        QVERIFY(phone.publicKey() != tablet.publicKey());
        QVERIFY(EcdsaP256::isValidPublicKey(phone.publicKey()));

        const QByteArray message = "lyne-auth-v2\ninstallation\nappareil\nconnexion\nnonce\n2026-12-10T10:00:00Z";
        const QByteArray signature = phone.sign(message);
        QCOMPARE(signature.size(), EcdsaP256::kSignatureSize);
        QVERIFY(EcdsaP256::verify(phone.publicKey(), message, signature));
        QVERIFY(!EcdsaP256::verify(tablet.publicKey(), message, signature));   // autre appareil
        QVERIFY(!EcdsaP256::verify(phone.publicKey(), message + "x", signature));
        QVERIFY(phone.sign(message) != signature);  // ECDSA n'est pas déterministe ici : pas de rejeu par comparaison

        QVERIFY(!EcdsaP256::KeyPair().isValid());
        QVERIFY(EcdsaP256::KeyPair().sign(message).isEmpty());
    }

    void signatureFormatsRoundTrip()
    {
        const QByteArray der = EcdsaP256::rawToDer(kSampleSignature);
        QVERIFY(!der.isEmpty());
        QCOMPARE(der.at(0), char(0x30));
        QCOMPARE(EcdsaP256::derToRaw(der), kSampleSignature);

        // r et s courts (zéros en tête) ou à bit de poids fort levé.
        const QByteArray tricky = QByteArray::fromHex("0000") + QByteArray(30, '\x7f') + QByteArray(1, '\xff') + QByteArray(31, '\x01');
        QCOMPARE(tricky.size(), 64);
        QCOMPARE(EcdsaP256::derToRaw(EcdsaP256::rawToDer(tricky)), tricky);

        QVERIFY(EcdsaP256::rawToDer(kSampleSignature.left(63)).isEmpty());
        QVERIFY(EcdsaP256::derToRaw(QByteArray()).isEmpty());
        QVERIFY(EcdsaP256::derToRaw("pas du DER").isEmpty());
        QVERIFY(EcdsaP256::derToRaw(der.left(der.size() - 1)).isEmpty());
        QVERIFY(EcdsaP256::derToRaw(der + QByteArray(1, '\0')).isEmpty());
    }
};

QTEST_GUILESS_MAIN(EcdsaTest)
#include "tst_ecdsa.moc"
