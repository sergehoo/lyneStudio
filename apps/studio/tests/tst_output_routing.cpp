// Machine à états de la sortie : ouverture, perte de l'écran cible, retour.

#include "outputs/OutputRouting.h"

#include <QtTest>

using lyne::OutputRouting;
using Action = OutputRouting::Action;
using State = OutputRouting::State;

class OutputRoutingTest : public QObject
{
    Q_OBJECT

private slots:
    void startsIdle()
    {
        OutputRouting routing;
        QCOMPARE(routing.state(), State::Idle);
        QVERIFY(routing.targetId().isEmpty());
    }

    void opensOnAvailableScreen()
    {
        OutputRouting routing;
        QCOMPARE(routing.requestOpen("led", { "laptop", "led" }), Action::Show);
        QCOMPARE(routing.state(), State::Active);
        QCOMPARE(routing.targetId(), QString("led"));
    }

    void refusesUnknownScreenAndKeepsPreviousOutput()
    {
        OutputRouting routing;
        QCOMPARE(routing.requestOpen("absent", { "laptop" }), Action::None);
        QCOMPARE(routing.state(), State::Idle);

        routing.requestOpen("laptop", { "laptop" });
        QCOMPARE(routing.requestOpen("absent", { "laptop" }), Action::None);
        QCOMPARE(routing.state(), State::Active);
        QCOMPARE(routing.targetId(), QString("laptop"));
    }

    void losingTargetHidesOutputAndWaits()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "laptop", "led" });
        QCOMPARE(routing.screenRemoved("led"), Action::Hide);
        QCOMPARE(routing.state(), State::TargetLost);
        QCOMPARE(routing.targetId(), QString("led"));  // la cible n'est pas oubliée
    }

    void targetComingBackRestoresOutput()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "laptop", "led" });
        routing.screenRemoved("led");
        QCOMPARE(routing.screenAdded("led"), Action::Restore);
        QCOMPARE(routing.state(), State::Active);
    }

    void otherScreensDoNotDisturbTheOutput()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "laptop", "led", "retour" });
        QCOMPARE(routing.screenRemoved("retour"), Action::None);
        QCOMPARE(routing.screenAdded("retour"), Action::None);
        QCOMPARE(routing.state(), State::Active);

        routing.screenRemoved("led");
        QCOMPARE(routing.screenAdded("retour"), Action::None);  // un autre écran ne remplace pas la cible
        QCOMPARE(routing.state(), State::TargetLost);
    }

    void repeatedUnplugAndReplugCycles()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "led" });
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(routing.screenRemoved("led"), Action::Hide);
            QCOMPARE(routing.screenRemoved("led"), Action::None);  // signal en double ignoré
            QCOMPARE(routing.screenAdded("led"), Action::Restore);
            QCOMPARE(routing.screenAdded("led"), Action::None);
        }
        QCOMPARE(routing.state(), State::Active);
    }

    void closingWhileLostForgetsTheTarget()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "led" });
        routing.screenRemoved("led");
        QCOMPARE(routing.requestClose(), Action::None);  // plus rien à masquer
        QCOMPARE(routing.state(), State::Idle);
        QCOMPARE(routing.screenAdded("led"), Action::None);  // pas de réouverture surprise
        QCOMPARE(routing.state(), State::Idle);
    }

    void closingActiveOutputHidesIt()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "led" });
        QCOMPARE(routing.requestClose(), Action::Hide);
        QCOMPARE(routing.state(), State::Idle);
        QVERIFY(routing.targetId().isEmpty());
    }

    void movingOutputToAnotherScreen()
    {
        OutputRouting routing;
        routing.requestOpen("led", { "laptop", "led" });
        QCOMPARE(routing.requestOpen("laptop", { "laptop", "led" }), Action::Show);
        QCOMPARE(routing.targetId(), QString("laptop"));
        QCOMPARE(routing.screenRemoved("led"), Action::None);  // l'ancienne cible ne compte plus
    }
};

QTEST_APPLESS_MAIN(OutputRoutingTest)
#include "tst_output_routing.moc"
