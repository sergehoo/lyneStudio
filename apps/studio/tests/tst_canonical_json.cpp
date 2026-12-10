// Forme canonique JSON : mêmes octets, donc même empreinte, que le serveur.
//
// Les vecteurs de docs/api/canonical-json-vectors.json sont lus ici et par
// les essais de l'API. Pour les régénérer après un changement voulu :
//   LYNE_REGENERATE_VECTORS=1 tst_canonical_json

#include "core/CanonicalJson.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace lyne;

namespace {

const QString kVectorsPath = QStringLiteral(LYNE_REPO_DIR "/docs/api/canonical-json-vectors.json");

QJsonValue parse(const QString &text)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError)
        return QJsonValue(QJsonValue::Undefined);
    return document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object());
}

} // namespace

class CanonicalJsonTest : public QObject
{
    Q_OBJECT

private slots:
    void sharedVectors()
    {
        QFile file(kVectorsPath);
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(kVectorsPath));
        QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonArray vectors = root.value("vectors").toArray();
        QVERIFY(vectors.size() >= 15);

        const bool regenerate = qEnvironmentVariableIsSet("LYNE_REGENERATE_VECTORS");
        for (int i = 0; i < vectors.size(); ++i) {
            QJsonObject vector = vectors.at(i).toObject();
            const QByteArray name = vector.value("name").toString().toUtf8();
            const QJsonValue input = parse(vector.value("input").toString());
            QVERIFY2(!input.isUndefined(), name.constData());
            const QString canonical = QString::fromUtf8(CanonicalJson::serialize(input));
            const QString checksum = CanonicalJson::checksum(input);
            if (regenerate) {
                vector.insert("canonical", canonical);
                vector.insert("checksum", checksum);
                vectors.replace(i, vector);
                continue;
            }
            QVERIFY2(canonical == vector.value("canonical").toString(), name.constData());
            QVERIFY2(checksum == vector.value("checksum").toString(), name.constData());
            // Relire la forme canonique puis la réécrire ne change rien.
            QVERIFY2(CanonicalJson::serialize(parse(canonical)) == canonical.toUtf8(), name.constData());
        }
        if (regenerate) {
            root.insert("vectors", vectors);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
            QSKIP("Vecteurs régénérés : relancez sans LYNE_REGENERATE_VECTORS, puis les essais de l'API.");
        }
    }

    void keysAreSortedByCodePointAndNothingIsPadded()
    {
        const QJsonObject object { { "b", 1 }, { "a", QJsonArray { 1, 2 } }, { "é", true }, { "Z", QJsonValue() } };
        QCOMPARE(CanonicalJson::serialize(object), QByteArray("{\"Z\":null,\"a\":[1,2],\"b\":1,\"\xC3\xA9\":true}"));
        QCOMPARE(CanonicalJson::serialize(QJsonObject()), QByteArray("{}"));
        QCOMPARE(CanonicalJson::serialize(QJsonArray()), QByteArray("[]"));
    }

    void stringsEscapeOnlyWhatJsonRequires()
    {
        const QString text = QString::fromUtf8("é\"\\\n\t") + QChar(0x01) + QChar(0x7f) + QChar(0x2028) + QString::fromUcs4(U"\U0001F600");
        QCOMPARE(CanonicalJson::serialize(QJsonValue(text)),
                 QByteArray("\"\xC3\xA9\\\"\\\\\\n\\t\\u0001\x7F\xE2\x80\xA8\xF0\x9F\x98\x80\""));
        // Un substitut isolé ne peut pas être encodé en UTF-8 : il ne sort jamais tel quel, et le texte produit reste valide.
        const QByteArray lone = CanonicalJson::serialize(QJsonValue(QString(QChar(0xD800)) + QStringLiteral("a")));
        QVERIFY(lone.endsWith("a\""));
        QCOMPARE(QString::fromUtf8(lone).toUtf8(), lone);
        QVERIFY(!lone.contains("\xED\xA0\x80"));
    }

    void numbersAreWrittenTheWayTheServerRewritesThem()
    {
        QCOMPARE(CanonicalJson::serialize(QJsonValue(1.0)), QByteArray("1"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(-0.0)), QByteArray("0"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(qint64(9007199254740993))), QByteArray("9007199254740993"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(0.1)), QByteArray("0.1"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(54.5)), QByteArray("54.5"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(1.0 / 3.0)), QByteArray("0.3333333333333333"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(0.00001)), QByteArray("1e-05"));
        // Qt écrirait « 1e-04 » ; le serveur réécrit « 0.0001 ».
        QCOMPARE(CanonicalJson::serialize(QJsonValue(0.0001)), QByteArray("0.0001"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(-0.00075)), QByteArray("-0.00075"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(1.2345e-05)), QByteArray("1.2345e-05"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(2.5e-10)), QByteArray("2.5e-10"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(123456789.123)), QByteArray("123456789.123"));
        // 2^51 + 0,5 : le plus grand ordre de grandeur où un double porte encore une demie.
        QCOMPARE(CanonicalJson::serialize(QJsonValue(2251799813685248.5)), QByteArray("2251799813685248.5"));
        QCOMPARE(CanonicalJson::serialize(QJsonValue(1e19)), QByteArray("10000000000000000000"));
    }

    void checksumIsTheSha256OfTheCanonicalForm()
    {
        // SHA-256 de « {} » et de « {"a":1} », calculés indépendamment.
        QCOMPARE(CanonicalJson::checksum(QJsonObject()), QString("44136fa355b3678a1146ad16f7e8649e94fb4fc21fe77e8310c060f61caaff8a"));
        QCOMPARE(CanonicalJson::checksum(QJsonObject { { "a", 1 } }), QString("015abd7f5cc57a2dd94b7590f04ad8084273905ee33ec5cebeae62276a97f862"));
        // L'ordre de saisie des clés ne compte pas ; le contenu, si.
        QCOMPARE(CanonicalJson::checksum(parse("{\"b\":1,\"a\":2}")), CanonicalJson::checksum(parse("{\"a\":2,\"b\":1}")));
        QVERIFY(CanonicalJson::checksum(parse("{\"a\":2}")) != CanonicalJson::checksum(parse("{\"a\":3}")));
    }
};

QTEST_GUILESS_MAIN(CanonicalJsonTest)
#include "tst_canonical_json.moc"
