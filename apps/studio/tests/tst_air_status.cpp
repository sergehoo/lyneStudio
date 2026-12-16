// État d'antenne : « EN DIRECT » seulement si une diapositive est au programme ET que la sortie de l'Assemblée
// affiche réellement. Sortie fermée, en cours d'ouverture ou écran perdu : « AU PROGRAMME ». Le streaming est lu
// à part et ne change rien à la projection.

#include "app/AirStatus.h"
#include "core/Journal.h"

#include <QSignalSpy>
#include <QtTest>

using namespace lyne;

class AirStatusTest : public QObject
{
    Q_OBJECT

private:
    static AirInputs program(const QString &room, const QString &screen = QStringLiteral("Projecteur"))
    {
        AirInputs in;
        in.programLoaded = true;
        in.programSince = 1000;
        in.programTitle = QStringLiteral("Lumière du matin — Couplet 1");
        in.room = room;
        in.roomScreen = room == QLatin1String("closed") ? QString() : screen;
        return in;
    }

private slots:
    void liveOnlyWhenTheRoomOutputReallyShows_data()
    {
        QTest::addColumn<QString>("room");
        QTest::addColumn<bool>("loaded");
        QTest::addColumn<QString>("program");
        QTest::addColumn<QString>("badge");
        QTest::addColumn<QString>("note");

        QTest::newRow("programme, sortie fermée") << "closed" << true << "program" << "AU PROGRAMME" << "sortie fermée";
        QTest::newRow("programme, sortie en cours d'ouverture") << "opening" << true << "program" << "AU PROGRAMME" << "ouverture de la sortie…";
        QTest::newRow("programme, écran déconnecté") << "lost" << true << "program" << "AU PROGRAMME" << "écran déconnecté";
        QTest::newRow("programme, sortie confirmée") << "showing" << true << "live" << "EN DIRECT" << "";
        QTest::newRow("rien, sortie fermée") << "closed" << false << "none" << "EN ATTENTE" << "";
        QTest::newRow("rien, sortie ouverte") << "showing" << false << "none" << "EN ATTENTE" << "";
        QTest::newRow("état de sortie inconnu") << "n'importe quoi" << true << "program" << "AU PROGRAMME" << "sortie fermée";
    }

    void liveOnlyWhenTheRoomOutputReallyShows()
    {
        QFETCH(QString, room);
        QFETCH(bool, loaded);
        AirInputs in = program(room);
        in.programLoaded = loaded;
        const AirView view = AirStatus::evaluate(in);
        QTEST(view.program, "program");
        QTEST(view.programBadge, "badge");
        QTEST(view.programNote, "note");
        // Le rouge plein et les mots « en direct » ne servent qu'au vrai direct.
        QCOMPARE(view.programTone == QLatin1String("live"), view.program == QLatin1String("live"));
        QCOMPARE(view.roomLabel == QLatin1String("en direct"), view.program == QLatin1String("live"));
        QVERIFY(!view.programCaption.isEmpty());
    }

    void theStatusBarSaysWhatTheRoomSees()
    {
        // Sortie fermée : dit explicitement, programme ou non.
        AirView view = AirStatus::evaluate(program("closed"));
        QCOMPARE(view.roomText, QString("Salle : sortie fermée — rien n'est projeté"));
        QCOMPARE(view.roomLabel, QString("sortie fermée"));
        QCOMPARE(view.roomTone, QString("warn"));            // un programme que personne ne voit : à surveiller
        QVERIFY(!view.roomFilled);
        QVERIFY(view.programCaption.contains("la salle ne voit rien"));
        AirInputs idle;
        view = AirStatus::evaluate(idle);
        QCOMPARE(view.roomText, QString("Salle : sortie fermée — rien n'est projeté"));
        QCOMPARE(view.roomTone, QString("dim"));

        view = AirStatus::evaluate(program("opening"));
        QVERIFY(view.roomText.contains("ouverture") && view.roomText.contains("Projecteur"));
        QVERIFY(!view.roomFilled);

        view = AirStatus::evaluate(program("lost"));
        QVERIFY(view.roomText.contains("déconnecté") && view.roomText.contains("rien n'est projeté"));
        QCOMPARE(view.roomTone, QString("error"));

        view = AirStatus::evaluate(program("showing"));
        QCOMPARE(view.roomText, QString("Salle : projection sur « Projecteur »"));
        QVERIFY(view.roomFilled);
        QCOMPARE(view.roomTone, QString("live"));

        // Noir et sécurité : la sortie affiche, mais pas la diapositive — on le dit.
        AirInputs in = program("showing");
        in.black = true;
        view = AirStatus::evaluate(in);
        QCOMPARE(view.roomLabel, QString("noir"));
        QVERIFY(view.roomText.endsWith("noir") && !view.roomFilled);
        in.black = false;
        in.safety = true;
        view = AirStatus::evaluate(in);
        QCOMPARE(view.roomLabel, QString("sécurité"));
        QCOMPARE(view.roomTone, QString("warn"));

        // Retour scène : son propre état, sans effet sur « en direct ».
        in = program("closed");
        in.stage = "showing";
        in.stageScreen = "Moniteur scène";
        view = AirStatus::evaluate(in);
        QCOMPARE(view.program, QString("program"));
        QCOMPARE(view.stageText, QString("Retour scène : sur « Moniteur scène »"));
        in.stage = "lost";
        QCOMPARE(AirStatus::evaluate(in).stageTone, QString("error"));
        QCOMPARE(AirStatus::evaluate(AirInputs {}).stageText, QString("Retour scène : fermé"));
    }

    // U2 : une seule lecture des scènes. Le résumé dit la base et les superpositions ; la barre d'état les relie à
    // la salle ; le badge du moniteur dit le signal réel, et une caméra muette n'est jamais « image fixe ».
    void scenesAndSignalAreReadOnce()
    {
        AirInputs in = program(QStringLiteral("showing"), QStringLiteral("HP 527sf"));
        in.live.base = QStringLiteral("Caméra « Ogah »");
        in.live.kind = QStringLiteral("camera");
        in.live.overlays = { QStringLiteral("Bandeau"), QStringLiteral("PiP « Mire »") };
        in.live.delivering = 1;
        in.roomRate = 29.6;
        in.roomLines = 1080;
        AirView view = AirStatus::evaluate(in);
        QCOMPARE(view.programSummary, QString("Caméra « Ogah » + Bandeau + PiP « Mire »"));
        QCOMPARE(view.antennaText, QString("ANTENNE : Caméra « Ogah » + Bandeau + PiP « Mire » → Salle : projection sur « HP 527sf »"));
        QCOMPARE(view.programSignal, QString("SIGNAL ACTIF 1080p30"));
        QCOMPARE(view.programSignalTone, QString("ok"));
        // Cadence hors des standards : dite à part.
        in.roomRate = 6.2;
        QCOMPARE(AirStatus::evaluate(in).programSignal, QString("SIGNAL ACTIF 1080p · 6 i/s"));
        in.roomRate = 21;   // mesuré sur l'essai réel : jamais arrondi à 24
        QCOMPARE(AirStatus::evaluate(in).programSignal, QString("SIGNAL ACTIF 1080p · 21 i/s"));

        // La caméra n'envoie plus rien : la sortie montre une image figée, qui n'est pas « image fixe ».
        in.live.delivering = 0;
        in.roomRate = 0;
        view = AirStatus::evaluate(in);
        QCOMPARE(view.programSignal, QString("AUCUN SIGNAL"));
        QCOMPARE(view.programSignalTone, QString("error"));
        QVERIFY(view.programSignalHint.contains("Caméra « Ogah » n'envoie pas d'image"));
        // Caméra du poste (état inconnu) mais sortie immobile : même conclusion.
        in.live.delivering = -1;
        QCOMPARE(AirStatus::evaluate(in).programSignal, QString("AUCUN SIGNAL"));

        // Une diapositive immobile : « image fixe », sans alarme.
        in.live = AirScene { QStringLiteral("Diapo « Lumière du matin — Couplet 1 »"), QStringLiteral("slide"), {}, -1 };
        view = AirStatus::evaluate(in);
        QCOMPARE(view.programSignal, QString("IMAGE FIXE 1080p"));
        QCOMPARE(view.programSignalTone, QString("dim"));
        // Cadence pas mesurée (moniteur caché) : on ne prétend pas qu'elle est fixe.
        in.roomRate = -1;
        QCOMPARE(AirStatus::evaluate(in).programSignal, QString("SIGNAL ACTIF 1080p"));

        // Noir et sécurité : dits tels quels, la scène dessous rappelée.
        in.black = true;
        view = AirStatus::evaluate(in);
        QCOMPARE(view.programSignal, QString("NOIR"));
        QVERIFY(view.antennaText.startsWith("ANTENNE : NOIR (dessous : Diapo « Lumière du matin — Couplet 1 »)"));
        in.black = false;

        // Sortie fermée : aucun signal, et la barre d'état dit que rien n'est projeté.
        in.room = QStringLiteral("closed");
        in.roomScreen.clear();
        view = AirStatus::evaluate(in);
        QCOMPARE(view.programSignal, QString("AUCUN SIGNAL"));
        QVERIFY(view.antennaText.endsWith("→ Salle : sortie fermée — rien n'est projeté"));
        QCOMPARE(view.programSignalTone, QString("warn"));

        // Rien au programme, rien de préparé.
        AirInputs empty;
        view = AirStatus::evaluate(empty);
        QCOMPARE(view.programSummary, QString("Rien au programme"));
        QCOMPARE(view.previewSummary, QString("Rien de préparé"));
        QCOMPARE(view.previewSignal, QString("AUCUN SIGNAL"));

        // PREVIEW : caméra qui envoie, muette, pas encore ouverte ; vidéo ; diapositive.
        AirInputs preview;
        preview.preview = AirScene { QStringLiteral("Caméra « Ogah »"), QStringLiteral("camera"), { QStringLiteral("Bandeau") }, 1 };
        QCOMPARE(AirStatus::evaluate(preview).previewSignal, QString("SIGNAL ACTIF"));
        QCOMPARE(AirStatus::evaluate(preview).previewSummary, QString("Caméra « Ogah » + Bandeau"));
        preview.preview.delivering = 0;
        QCOMPARE(AirStatus::evaluate(preview).previewSignal, QString("AUCUN SIGNAL"));
        preview.preview.delivering = -1;
        QCOMPARE(AirStatus::evaluate(preview).previewSignal, QString("CAMÉRA"));
        preview.preview.kind = QStringLiteral("video");
        QCOMPARE(AirStatus::evaluate(preview).previewSignal, QString("VIDÉO"));
        preview.preview.kind = QStringLiteral("slide");
        QCOMPARE(AirStatus::evaluate(preview).previewSignal, QString("IMAGE FIXE"));
    }

    void rehearsalNeverReadsAsLive()
    {
        AirInputs in = program("showing");
        in.rehearsal = true;
        const AirView view = AirStatus::evaluate(in);
        QCOMPARE(view.program, QString("rehearsal"));
        QCOMPARE(view.programBadge, QString("RÉPÉTITION"));
        QCOMPARE(view.programTone, QString("preview"));
        QVERIFY(view.programCaption.contains("les sorties publiques ne bougent pas"));
    }

    void streamingIsReadApartFromProjection()
    {
        // Non relié : rien n'est su, et la projection n'y change rien.
        AirView view = AirStatus::evaluate(program("showing"));
        QCOMPARE(view.stream, QString("unlinked"));
        QCOMPARE(view.streamLabel, QString("non relié"));
        QCOMPARE(view.streamText, QString("Streaming : non relié"));
        QVERIFY(!view.streamFilled);
        QCOMPARE(view.program, QString("live"));

        AirInputs in = program("closed");
        in.encoderFailed = true;
        QCOMPARE(AirStatus::evaluate(in).stream, QString("failed"));
        QCOMPARE(AirStatus::evaluate(in).streamTone, QString("error"));

        // En diffusion alors que la sortie de salle est fermée : deux états distincts, jamais « en direct ».
        in = program("closed");
        in.encoderLinked = true;
        in.streamKnown = true;
        in.streamActive = true;
        in.streamTimecode = "00:12:34.567";
        in.encoderName = "OBS";
        view = AirStatus::evaluate(in);
        QCOMPARE(view.stream, QString("live"));
        QCOMPARE(view.streamLabel, QString("en diffusion 00:12:34"));
        QVERIFY(view.streamFilled);
        QCOMPARE(view.program, QString("program"));
        QCOMPARE(view.programBadge, QString("AU PROGRAMME"));

        in.streamActive = false;
        QCOMPARE(AirStatus::evaluate(in).stream, QString("idle"));
        in.streamKnown = false;
        QCOMPARE(AirStatus::evaluate(in).stream, QString("unknown"));
        // Un simulateur est toujours dit comme tel.
        in.simulator = true;
        in.streamKnown = true;
        in.streamActive = true;
        view = AirStatus::evaluate(in);
        QVERIFY(view.streamLabel.endsWith("simulateur"));
        QVERIFY(view.streamHint.contains("SIMULATEUR"));
    }

    void badgesFollowTheOutputAsItOpensClosesAndComesBack()
    {
        Journal journal;
        AirInputs now;
        AirStatus air([&now] { return now; });
        QSignalSpy changed(&air, &AirStatus::changed);
        QSignalSpy notices(&air, &AirStatus::notice);
        const auto lastLine = [&journal] { return journal.entries().isEmpty() ? QString() : journal.entries().constLast().message; };
        air.refresh();
        QCOMPARE(air.program(), QString("none"));
        QVERIFY(!air.isLive());

        // Envoi au programme, sortie fermée : pas « en direct », et le journal le dit.
        now = program("closed");
        air.refresh();
        QCOMPARE(air.programBadge(), QString("AU PROGRAMME"));
        QVERIFY(!air.isLive());
        QCOMPARE(lastLine(), QString("Au programme (sortie fermée) : Lumière du matin — Couplet 1"));
        QCOMPARE(changed.count(), 1);

        // Sortie demandée : toujours pas en direct tant que le moteur n'a rien confirmé.
        now = program("opening");
        air.refresh();
        QCOMPARE(air.program(), QString("program"));
        QCOMPARE(air.programNote(), QString("ouverture de la sortie…"));
        QCOMPARE(notices.count(), 0);

        // Confirmation du moteur : en direct, et l'opérateur le voit passer.
        now = program("showing");
        air.refresh();
        QVERIFY(air.isLive());
        QCOMPARE(air.programBadge(), QString("EN DIRECT"));
        QCOMPARE(notices.count(), 1);
        QCOMPARE(notices.last().at(0).toString(), QString("info"));
        QVERIFY(lastLine().contains("est en direct"));

        // Diapositive suivante pendant le direct.
        now.programSince = 2000;
        now.programTitle = "Lumière du matin — Refrain";
        air.refresh();
        QCOMPARE(lastLine(), QString("En direct : Lumière du matin — Refrain"));

        // Écran débranché : le badge tombe, le programme reste. (Le bandeau et le journal viennent de la sortie.)
        now.room = "lost";
        air.refresh();
        QCOMPARE(air.programBadge(), QString("AU PROGRAMME"));
        QCOMPARE(air.programNote(), QString("écran déconnecté"));
        QCOMPARE(air.inputs().programTitle, QString("Lumière du matin — Refrain"));
        QCOMPARE(notices.count(), 1);

        // Écran revenu, puis confirmé.
        now.room = "opening";
        air.refresh();
        QVERIFY(!air.isLive());
        now.room = "showing";
        air.refresh();
        QVERIFY(air.isLive());
        QCOMPARE(notices.count(), 2);

        // Fermeture par l'opérateur : avertissement, programme conservé.
        now.room = "closed";
        now.roomScreen.clear();
        air.refresh();
        QVERIFY(!air.isLive());
        QCOMPARE(air.programBadge(), QString("AU PROGRAMME"));
        QCOMPARE(notices.count(), 3);
        QCOMPARE(notices.last().at(0).toString(), QString("warning"));
        QVERIFY(notices.last().at(1).toString().contains("la salle ne voit plus rien"));
        QCOMPARE(journal.entries().constLast().level, Journal::Level::Warning);

        // Envoi suivant, sortie toujours fermée.
        now.programSince = 3000;
        now.programTitle = "Annonce — Repas";
        air.refresh();
        QCOMPARE(lastLine(), QString("Au programme (sortie fermée) : Annonce — Repas"));

        // Rien ne change : aucun signal, aucune ligne de journal en plus.
        const int signalCount = int(changed.count());
        const int lines = journal.count();
        air.refresh();
        QCOMPARE(int(changed.count()), signalCount);
        QCOMPARE(journal.count(), lines);

        // Ce que reçoit la télécommande : des clés, jamais « live » sans sortie confirmée.
        QCOMPARE(air.remoteState().value("program").toString(), QString("program"));
        QCOMPARE(air.remoteState().value("room").toString(), QString("closed"));
        QCOMPARE(air.remoteState().value("stream").toString(), QString("unlinked"));
    }
};

QTEST_MAIN(AirStatusTest)
#include "tst_air_status.moc"
