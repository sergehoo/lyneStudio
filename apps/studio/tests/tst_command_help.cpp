// Les commandes désactivées s'expliquent : au survol dans la barre d'état, au clic par un message.

#include "app/CommandHelp.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>

using namespace lyne;

class CommandHelpTest : public QObject
{
    Q_OBJECT

private:
    // Une petite scène comme la régie : des boutons actifs ou non, une liste découpée, un voile de dialogue.
    static QByteArray scene()
    {
        return R"(
import QtQuick
import QtQuick.Controls.Basic

Window {
    width: 480
    height: 260
    visible: true

    Button {
        objectName: "play"
        x: 10; y: 10; width: 120; height: 40
        text: "Lecture"
        enabled: false
        property string disabledReason: "Aucun média à l’antenne"
    }
    Button {
        objectName: "next"
        x: 150; y: 10; width: 120; height: 40
        text: "Suivant"
        property string disabledReason: "Fin du déroulé"
    }
    Button {
        objectName: "silent"
        x: 290; y: 10; width: 120; height: 40
        text: "Sans raison"
        enabled: false
        property string disabledReason: ""
    }
    Item {
        objectName: "group"
        x: 10; y: 70; width: 400; height: 40
        enabled: false
        Button {
            x: 0; y: 0; width: 120; height: 40
            text: "Publier"
            property string disabledReason: "Ce poste n’est relié à aucune organisation"
        }
    }
    // Une liste défilée : le bouton du bas dépasse de la zone visible.
    Item {
        x: 10; y: 130; width: 200; height: 40
        clip: true
        Button {
            x: 0; y: 60; width: 120; height: 40
            text: "Hors de vue"
            enabled: false
            property string disabledReason: "ne doit jamais être montré"
        }
    }
    Rectangle {
        objectName: "veil"
        anchors.fill: parent
        visible: false
        z: 10
        color: "#80000000"
    }
    // Une infobulle ouverte ailleurs, et un dialogue modal : les deux vivent dans le calque de la fenêtre.
    ToolTip {
        objectName: "tip"
        x: 300; y: 200
        text: "Infobulle"
        timeout: -1
    }
    Popup {
        objectName: "dialog"
        x: 150; y: 100; width: 180; height: 80
        modal: true
        closePolicy: Popup.NoAutoClose
    }
}
)";
    }

    QQmlEngine m_engine;
    std::unique_ptr<QQuickWindow> m_window;

private slots:
    void init()
    {
        QQmlComponent component(&m_engine);
        component.setData(scene(), QUrl(QStringLiteral("qrc:/essai/Scene.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        m_window.reset(qobject_cast<QQuickWindow *>(component.create()));
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }

    void cleanup() { m_window.reset(); }

    void aDisabledCommandSaysWhy()
    {
        QString label;
        QCOMPARE(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30), &label), QString("Aucun média à l’antenne"));
        QCOMPARE(label, QString("Lecture"));
        // Désactivée par son groupe : elle s'explique tout autant.
        QCOMPARE(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 90), &label), QString("Ce poste n’est relié à aucune organisation"));
        QCOMPARE(label, QString("Publier"));
    }

    void anActiveCommandOrAnEmptyAreaSaysNothing()
    {
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(200, 30)).isEmpty());   // bouton actif
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(350, 30)).isEmpty());   // désactivé, mais sans raison écrite
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(440, 230)).isEmpty());  // zone vide
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(-5, -5)).isEmpty());    // hors de la fenêtre
    }

    void whatIsNotOnScreenIsNeverExplained()
    {
        // Le bouton « Hors de vue » occupe géométriquement (10..130, 190..230), mais sa liste le découpe.
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 210)).isEmpty());
        // Sous le voile d'un dialogue, plus rien n'est expliqué : l'opérateur ne voit que le dialogue.
        m_window->findChild<QQuickItem *>("veil")->setVisible(true);
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30)).isEmpty());
        // Un contrôle caché non plus.
        m_window->findChild<QQuickItem *>("veil")->setVisible(false);
        m_window->findChild<QQuickItem *>("play")->setVisible(false);
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30)).isEmpty());
    }

    void anOpenTooltipHidesNothingButAModalDialogDoes()
    {
        // Une infobulle ouverte quelque part n'empêche pas d'expliquer une commande ailleurs.
        QObject *tip = m_window->findChild<QObject *>("tip");
        QVERIFY(QMetaObject::invokeMethod(tip, "open"));
        QTRY_VERIFY(tip->property("opened").toBool());
        QCOMPARE(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30)), QString("Aucun média à l’antenne"));
        QVERIFY(QMetaObject::invokeMethod(tip, "close"));

        // Un dialogue modal, lui, met la régie derrière son voile : plus rien n'y est expliqué.
        QObject *dialog = m_window->findChild<QObject *>("dialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30)).isEmpty());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(CommandHelp::reasonAt(m_window->contentItem(), QPointF(60, 30)), QString("Aucun média à l’antenne"));
    }

    void hoveringShowsTheReasonAndLeavingClearsIt()
    {
        CommandHelp help;
        help.watch(m_window.get());
        QSignalSpy refused(&help, &CommandHelp::refused);

        QTest::mouseMove(m_window.get(), QPoint(60, 30));
        QTRY_COMPARE(help.hint(), QString("Aucun média à l’antenne"));
        QCOMPARE(help.hintLabel(), QString("Lecture"));
        QCOMPARE(refused.count(), 0);                      // survoler n'est pas demander

        QTest::mouseMove(m_window.get(), QPoint(200, 30)); // commande active
        QTRY_VERIFY(help.hint().isEmpty());
        QVERIFY(help.hintLabel().isEmpty());

        QTest::mouseMove(m_window.get(), QPoint(60, 30));
        QTRY_VERIFY(!help.hint().isEmpty());
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(m_window.get(), &leave);
        QVERIFY(help.hint().isEmpty());
    }

    void clickingADisabledCommandIsAnsweredAndChangesNothingElse()
    {
        CommandHelp help;
        help.watch(m_window.get());
        QSignalSpy refused(&help, &CommandHelp::refused);
        QObject *next = m_window->findChild<QObject *>("next");
        QSignalSpy clicked(next, SIGNAL(clicked()));

        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, QPoint(60, 30));
        QCOMPARE(refused.count(), 1);
        QCOMPARE(refused.at(0).at(0).toString(), QString("Lecture"));
        QCOMPARE(refused.at(0).at(1).toString(), QString("Aucun média à l’antenne"));

        // Une commande active fonctionne exactement comme avant : l'observateur ne consomme rien.
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, QPoint(200, 30));
        QCOMPARE(clicked.count(), 1);
        QCOMPARE(refused.count(), 1);
        // Le clic droit n'est pas une demande.
        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, QPoint(60, 30));
        QCOMPARE(refused.count(), 1);
    }
};

QTEST_MAIN(CommandHelpTest)
#include "tst_command_help.moc"
