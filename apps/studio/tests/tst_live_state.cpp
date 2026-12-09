// État du direct : navigation bornée, sécurités d'affichage, photographie.

#include "presentation/LiveState.h"

#include <QSignalSpy>
#include <QtTest>

using lyne::LiveState;

class LiveStateTest : public QObject
{
    Q_OBJECT

private slots:
    void navigationIsBoundedAndReportsRefusals()
    {
        LiveState live;
        QVERIFY(live.slideCount() >= 2);
        QCOMPARE(live.slideIndex(), 0);
        QVERIFY(!live.previous());  // refus au début
        QCOMPARE(live.slideIndex(), 0);

        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(live.previous());
        QCOMPARE(live.slideIndex(), 0);

        QVERIFY(live.goTo(live.slideCount() - 1));
        QVERIFY(!live.next());  // refus à la fin
        QVERIFY(!live.goTo(live.slideCount()));
        QVERIFY(!live.goTo(-1));
        QCOMPARE(live.slideIndex(), live.slideCount() - 1);
    }

    void blackKeepsContentUnderneath()
    {
        LiveState live;
        live.goTo(2);
        const QString title = live.slideTitle();

        live.toggleBlack();
        QVERIFY(live.isBlack());
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.slideTitle(), title);

        live.toggleBlack();  // réappuyer restaure le contenu précédent
        QVERIFY(!live.isBlack());
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.slideTitle(), title);
    }

    void safetySlideDoesNotChangeTheRundown()
    {
        LiveState live;
        live.goTo(1);
        live.setSafety(true);
        QVERIFY(live.isSafety());
        QCOMPARE(live.slideIndex(), 1);
        live.setSafety(false);
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY(!live.safetyTitle().isEmpty());
    }

    void clearTextIsUndoneByNavigation()
    {
        LiveState live;
        live.setTextCleared(true);
        QVERIFY(live.isTextCleared());
        QVERIFY(live.next());
        QVERIFY(!live.isTextCleared());
    }

    void clearAllEmptiesOutputButKeepsSlides()
    {
        LiveState live;
        const int count = live.slideCount();
        live.goTo(1);
        live.setContentMode("pattern");
        live.setBlack(true);
        live.setSafety(true);

        live.clearAll();
        QVERIFY(live.isTextCleared());
        QVERIFY(!live.isBlack());
        QVERIFY(!live.isSafety());
        QCOMPARE(live.contentMode(), QString("slide"));
        QCOMPARE(live.slideCount(), count);
        QCOMPARE(live.slideIndex(), 1);
    }

    void contentModeRejectsUnknownValues()
    {
        LiveState live;
        QVERIFY(live.setContentMode("video"));
        QVERIFY(!live.setContentMode("hologramme"));
        QCOMPARE(live.contentMode(), QString("video"));
    }

    void changesAreSignalledOnceAndBumpRevision()
    {
        LiveState live;
        QSignalSpy spy(&live, &LiveState::changed);
        const int revision = live.revision();

        live.next();
        QCOMPARE(spy.count(), 1);
        live.setBlack(false);  // déjà faux : aucun signal
        QCOMPARE(spy.count(), 1);
        QVERIFY(live.setSlideText(0, "Titre modifié", "Corps modifié"));
        QCOMPARE(spy.count(), 2);
        QCOMPARE(live.titleAt(0), QString("Titre modifié"));
        QCOMPARE(live.revision(), revision + 2);
        QVERIFY(!live.setSlideText(99, "x", "y"));
    }

    void snapshotDescribesTheLiveState()
    {
        LiveState live;
        live.goTo(1);
        live.setBlack(true);
        const QJsonObject snapshot = live.snapshot();
        QCOMPARE(snapshot.value("slideIndex").toInt(), 1);
        QCOMPARE(snapshot.value("slideCount").toInt(), live.slideCount());
        QCOMPARE(snapshot.value("slideTitle").toString(), live.slideTitle());
        QVERIFY(snapshot.value("black").toBool());
        QVERIFY(snapshot.value("hasNext").toBool());
        QVERIFY(snapshot.value("hasPrevious").toBool());
    }
};

QTEST_GUILESS_MAIN(LiveStateTest)
#include "tst_live_state.moc"
