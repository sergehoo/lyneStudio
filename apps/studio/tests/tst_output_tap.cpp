// Prise d'image d'une sortie : règles de cadence, conversion des pixels, et relecture réelle d'une fenêtre
// rendue par Qt Quick sur ce poste (Metal sur macOS) — ce que montre le cadre de sortie de la régie.

#include "outputs/OutputMirror.h"
#include "outputs/OutputTap.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QtTest>

using namespace lyne;

class OutputTapTest : public QObject
{
    Q_OBJECT

private:
    static QColor centre(const QImage &image) { return image.pixelColor(image.width() / 2, image.height() / 2); }
    static bool near(const QColor &a, const QColor &b) { return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue()) <= 12; }

private slots:
    void pacingCapturesAtMostOneFrameInFlightAndTheLastOne()
    {
        // Une relecture à la fois, pas plus souvent que l'intervalle.
        QVERIFY(OutputTap::shouldCapture(1000, 0, false, 80));
        QVERIFY(!OutputTap::shouldCapture(1000, 960, false, 80));
        QVERIFY(OutputTap::shouldCapture(1040, 960, false, 80));
        QVERIFY(!OutputTap::shouldCapture(5000, 0, true, 80));      // une relecture est déjà en route
        // Des images rendues sans être relues, puis plus rien : on redemande une image, une seule fois.
        QVERIFY(OutputTap::shouldRefresh(2000, 1900, true, false, 80));
        QVERIFY(!OutputTap::shouldRefresh(2000, 1950, true, false, 80));   // la sortie rend encore : on attend
        QVERIFY(!OutputTap::shouldRefresh(2000, 1000, false, false, 80));  // rien de manqué
        QVERIFY(!OutputTap::shouldRefresh(2000, 1000, true, true, 80));    // relecture en cours
        // Image fixe : la relecture en attente est terminée à part, une seule fois, dès que la sortie ne rend
        // plus rien (tant qu'elle rend, la trame suivante la termine d'elle-même).
        QVERIFY(OutputTap::shouldFlush(1050, 1000, 1000, true, false));
        QVERIFY(!OutputTap::shouldFlush(1020, 1000, 1000, true, false));    // trop tôt
        QVERIFY(!OutputTap::shouldFlush(1050, 1000, 1033, true, false));    // la sortie rend encore
        // Une trame a suivi sans terminer la relecture, puis plus rien : on la termine quand même.
        QVERIFY(OutputTap::shouldFlush(1100, 1000, 1033, true, false));
        QVERIFY(!OutputTap::shouldFlush(1050, 1000, 1000, false, false));   // rien en attente
        QVERIFY(!OutputTap::shouldFlush(1050, 1000, 1000, true, true));     // déjà demandée
        // Cadence selon la taille : ~12 i/s jusqu'au 1080p, moins au-delà, jamais moins de 2,5 i/s.
        QCOMPARE(OutputTap::intervalFor(QSize(1280, 720)), 80);
        QCOMPARE(OutputTap::intervalFor(QSize(1920, 1080)), 80);
        QCOMPARE(OutputTap::intervalFor(QSize(3840, 2160)), 320);
        QCOMPARE(OutputTap::intervalFor(QSize(7680, 4320)), 400);
    }

    void pixelsBecomeAnUprightReducedImage()
    {
        // 4×2 pixels BGRA : rangée du haut rouge, rangée du bas bleue.
        QByteArray bgra;
        for (int i = 0; i < 4; ++i) bgra.append("\x00\x00\xff\xff", 4);   // rouge (B,G,R,A)
        for (int i = 0; i < 4; ++i) bgra.append("\xff\x00\x00\xff", 4);   // bleu
        QImage image = OutputTap::toImage(bgra, QSize(4, 2), OutputTap::PixelLayout::Bgra8, false, 0);
        QCOMPARE(image.size(), QSize(4, 2));
        QCOMPARE(image.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(image.pixelColor(0, 1), QColor(Qt::blue));
        // Rendu OpenGL (origine en bas) : l'image est retournée.
        image = OutputTap::toImage(bgra, QSize(4, 2), OutputTap::PixelLayout::Bgra8, true, 0);
        QCOMPARE(image.pixelColor(0, 0), QColor(Qt::blue));
        // RGBA : mêmes couleurs.
        QByteArray rgba;
        for (int i = 0; i < 8; ++i) rgba.append("\x00\xff\x00\xff", 4);   // vert
        QCOMPARE(OutputTap::toImage(rgba, QSize(4, 2), OutputTap::PixelLayout::Rgba8, false, 0).pixelColor(3, 1), QColor(Qt::green));
        // Réduction à la largeur demandée, proportions gardées.
        QByteArray big(1920 * 1080 * 4, '\x40');
        QCOMPARE(OutputTap::toImage(big, QSize(1920, 1080), OutputTap::PixelLayout::Bgra8, false, 960).size(), QSize(960, 540));
        // Illisible : image nulle, jamais une image inventée.
        QVERIFY(OutputTap::toImage(bgra, QSize(4, 2), OutputTap::PixelLayout::Unsupported, false, 0).isNull());
        QVERIFY(OutputTap::toImage(QByteArray(10, 'x'), QSize(4, 2), OutputTap::PixelLayout::Bgra8, false, 0).isNull());
        QVERIFY(OutputTap::toImage({}, QSize(4, 2), OutputTap::PixelLayout::Bgra8, false, 0).isNull());
    }

    // Sur ce poste : une vraie fenêtre Qt Quick, relue par la prise d'image.
    void readsBackWhatTheWindowReallyShows()
    {
        QQuickView view;
        view.setColor(Qt::black);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setGeometry(80, 80, 480, 270);
        QQmlComponent component(view.engine());
        component.setData("import QtQuick\nRectangle { color: \"#d02040\"; property color fill: \"#d02040\"\n"
                          "  Rectangle { objectName: \"square\"; anchors.centerIn: parent; width: parent.width / 3; height: parent.height / 3; color: \"#20c060\" } }",
                          QUrl());
        QQuickItem *root = qobject_cast<QQuickItem *>(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        view.setContent(QUrl(), &component, root);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));

        OutputTap tap;
        QSignalSpy frames(&tap, &OutputTap::frameChanged);
        tap.attach(&view);
        QVERIFY(!tap.isWatching());              // personne ne regarde : rien n'est relu
        QTest::qWait(300);
        QCOMPARE(frames.count(), 0);

        tap.addViewer();
        QVERIFY(tap.isWatching());
        // En cas d'échec, dire ce qui a été observé : une fenêtre qui ne rend plus (écran en veille, fenêtre
        // masquée) ne livre aucune image, et ce n'est pas la même panne qu'une relecture refusée.
        QTRY_VERIFY2_WITH_TIMEOUT(tap.frameSerial() >= 1,
                                  qPrintable(QStringLiteral("aucune image relue : exposée=%1, visible=%2, erreur=« %3 », trames rendues/s=%4")
                                                 .arg(view.isExposed()).arg(view.isVisible()).arg(tap.error()).arg(tap.renderRate())),
                                  4000);
        QVERIFY2(tap.error().isEmpty(), qPrintable(tap.error()));
        // Sous forte charge, le système peut replacer la fenêtre juste après son ouverture : la première image relue
        // peut précéder l'ajustement du contenu (coin encore noir). On attend l'image qui couvre la fenêtre.
        QTRY_VERIFY2_WITH_TIMEOUT(near(centre(tap.frame()), QColor("#20c060")) && near(tap.frame().pixelColor(4, 4), QColor("#d02040")),
                                  qPrintable(QStringLiteral("centre %1, coin %2").arg(centre(tap.frame()).name(), tap.frame().pixelColor(4, 4).name())),
                                  4000);
        QImage first = tap.frame();
        QCOMPARE(tap.sourceSize(), view.size() * view.devicePixelRatio());
        // La même image que celle que Qt Quick dit avoir à l'écran.
        const QImage grabbed = view.grabWindow().scaled(first.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QVERIFY(near(centre(grabbed), centre(first)));

        // Le contenu change : la dernière image est bien relue, même sans autre changement ensuite.
        QQuickItem *square = root->findChild<QQuickItem *>("square");
        QVERIFY(square);
        const int before = tap.frameSerial();
        square->setProperty("color", QColor("#2050e0"));
        QTRY_VERIFY_WITH_TIMEOUT(tap.frameSerial() > before && near(centre(tap.frame()), QColor("#2050e0")), 4000);

        // Plus personne ne regarde : la prise d'image s'arrête.
        tap.removeViewer();
        QVERIFY(!tap.isWatching());
        const int stopped = tap.frameSerial();
        square->setProperty("color", QColor("#e0e020"));
        QTest::qWait(400);
        QCOMPARE(tap.frameSerial(), stopped);

        // Fenêtre lâchée : plus d'image, rien d'inventé.
        tap.addViewer();
        tap.attach(nullptr);
        QVERIFY(!tap.isWatching());
        QVERIFY(tap.frame().isNull());
    }

    void theMirrorAsksForImagesOnlyWhileVisible()
    {
        QQuickView output;
        output.setColor(QColor("#305090"));
        output.setGeometry(100, 100, 320, 180);
        output.show();
        QVERIFY(QTest::qWaitForWindowExposed(&output));
        OutputTap tap;
        tap.attach(&output);

        QQuickView regie;
        regie.setGeometry(460, 100, 320, 180);
        OutputMirror mirror(regie.contentItem());
        mirror.setSize(QSizeF(320, 180));
        mirror.setTap(&tap);
        regie.show();
        QVERIFY(QTest::qWaitForWindowExposed(&regie));
        QVERIFY(tap.isWatching());
        QTRY_VERIFY_WITH_TIMEOUT(mirror.hasFrame(), 4000);
        mirror.setVisible(false);
        QVERIFY(!tap.isWatching());
        mirror.setVisible(true);
        QVERIFY(tap.isWatching());
        mirror.setTap(nullptr);
        QVERIFY(!tap.isWatching());
        QVERIFY(!mirror.hasFrame());
    }
};

QTEST_MAIN(OutputTapTest)
#include "tst_output_tap.moc"
