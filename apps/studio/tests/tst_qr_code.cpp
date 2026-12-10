// QR codes de jumelage : structure conforme et, sur macOS, relecture par le
// décodeur du système.

#include "core/QrCode.h"

#include <QtTest>

using lyne::QrCode;

#ifdef LYNE_HAVE_SYSTEM_QR_DECODER
QString decodeQrWithSystem(const QImage &image);
#endif

class QrCodeTest : public QObject
{
    Q_OBJECT

private slots:
    void choosesTheSmallestVersionThatFits()
    {
        QCOMPARE(QrCode::encode(QByteArray(1, 'a')).version(), 1);
        QCOMPARE(QrCode::encode(QByteArray(14, 'a')).version(), 1);   // capacité de la version 1-M
        QCOMPARE(QrCode::encode(QByteArray(15, 'a')).version(), 2);
        QCOMPARE(QrCode::encode(QByteArray(26, 'a')).version(), 2);
        QCOMPARE(QrCode::encode(QByteArray(27, 'a')).version(), 3);
        QCOMPARE(QrCode::encode(QByteArray(122, 'a')).version(), 7);  // première version avec information de version
        QCOMPARE(QrCode::encode(QByteArray(QrCode::kMaxBytes, 'a')).version(), 9);

        const QrCode tooLong = QrCode::encode(QByteArray(QrCode::kMaxBytes + 1, 'a'));
        QVERIFY(!tooLong.isValid());   // au-delà de la capacité : pas de code, plutôt qu'un code faux
        QVERIFY(tooLong.toImage().isNull());
        QVERIFY(QrCode::encode(QByteArray()).isValid());
    }

    void hasTheMandatoryPatterns()
    {
        for (int length : { 5, 40, 100, 170 }) {
            const QrCode code = QrCode::encode(QByteArray(length, 'x'));
            QVERIFY(code.isValid());
            const int size = code.size();
            QCOMPARE(size, 17 + 4 * code.version());

            // Motifs de repérage aux trois coins : anneau sombre, anneau clair, cœur sombre.
            const QList<QPoint> corners { { 0, 0 }, { size - 7, 0 }, { 0, size - 7 } };
            for (const QPoint &corner : corners) {
                for (int i = 0; i < 7; ++i) {
                    QVERIFY(code.module(corner.x() + i, corner.y()));
                    QVERIFY(code.module(corner.x() + i, corner.y() + 6));
                    QVERIFY(code.module(corner.x(), corner.y() + i));
                    QVERIFY(code.module(corner.x() + 6, corner.y() + i));
                }
                for (int i = 1; i < 6; ++i) {
                    QVERIFY(!code.module(corner.x() + i, corner.y() + 1));
                    QVERIFY(!code.module(corner.x() + i, corner.y() + 5));
                }
                QVERIFY(code.module(corner.x() + 3, corner.y() + 3));
            }

            // Lignes de synchronisation alternées entre les motifs.
            for (int i = 8; i < size - 8; ++i) {
                QCOMPARE(code.module(i, 6), i % 2 == 0);
                QCOMPARE(code.module(6, i), i % 2 == 0);
            }
            QVERIFY(code.module(8, size - 8));  // module toujours sombre
        }
    }

    void imageHasQuietZone()
    {
        const QrCode code = QrCode::encode(QStringLiteral("http://192.168.1.20:48621/?code=123456"));
        const QImage image = code.toImage(6);
        QCOMPARE(image.width(), (code.size() + 8) * 6);
        QCOMPARE(image.height(), image.width());
        for (int i = 0; i < image.width(); ++i) {
            QCOMPARE(image.pixelColor(i, 0), QColor(Qt::white));
            QCOMPARE(image.pixelColor(0, i), QColor(Qt::white));
            QCOMPARE(image.pixelColor(i, 4 * 6 - 1), QColor(Qt::white));
        }
        QCOMPARE(image.pixelColor(4 * 6, 4 * 6), QColor(Qt::black));  // coin du premier motif de repérage
    }

    void systemDecoderReadsOurCodes_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("adresse de jumelage") << "http://192.168.1.20:48621/?code=123456";
        QTest::newRow("un caractère") << "A";
        QTest::newRow("limite version 1") << "12345678901234";
        QTest::newRow("accents") << QString::fromUtf8("Régie de l'église — écran d'été");
        QTest::newRow("version 4, deux blocs") << QString(60, QChar('k'));
        QTest::newRow("version 7, information de version") << QString(120, QChar('q'));
        QTest::newRow("version 8, blocs inégaux") << "https://exemple.invalid/chemin/tres/long?" + QString(105, QChar('z'));
        QTest::newRow("capacité maximale") << QString(180, QChar('m'));
        QTest::newRow("texte varié") << "Lyne Presenter 0.1 :: jumelage :: 0123456789 :: AbCdEf :: %$#@!&*()-_=+[]{};:,.<>/?";
    }

    void systemDecoderReadsOurCodes()
    {
#ifdef LYNE_HAVE_SYSTEM_QR_DECODER
        QFETCH(QString, text);
        const QrCode code = QrCode::encode(text);
        QVERIFY(code.isValid());
        const QString decoded = decodeQrWithSystem(code.toImage(8));
        QVERIFY2(!decoded.isEmpty(), "le décodeur du système n'a trouvé aucun QR code dans l'image");
        QCOMPARE(decoded, text);
#else
        QSKIP("Pas de décodeur QR système sur cette plateforme : relecture non vérifiée ici.");
#endif
    }
};

QTEST_MAIN(QrCodeTest)
#include "tst_qr_code.moc"
