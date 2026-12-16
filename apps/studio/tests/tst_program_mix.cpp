// Le programme en canaux (M1) : chaque canal s'affiche et s'efface seul, les gestes du direct gardent leurs règles,
// et le format garde ce qu'il ne connaît pas encore.

#include "presentation/ProgramMix.h"

#include <QJsonArray>
#include <QtTest>

using namespace lyne;

class ProgramMixTest : public QObject
{
    Q_OBJECT

private slots:
    void byDefaultEverythingOrdinaryIsShown()
    {
        const ProgramMix mix;
        QCOMPARE(Mix::channels(), QStringList({ "background", "pip", "content", "band", "ticker", "announcements", "safety", "black" }));
        QVERIFY(Mix::isShown(mix, "background") && Mix::isShown(mix, "content"));
        QVERIFY(!Mix::isShown(mix, "announcements") && !Mix::isShown(mix, "safety") && !Mix::isShown(mix, "black"));
        QVERIFY(Mix::summary(mix).isEmpty());
        QCOMPARE(mix.background.mode, QString("slide"));
    }

    void eachChannelMovesAloneAndAnUnknownNameChangesNothing()
    {
        for (const QString &channel : Mix::channels()) {
            ProgramMix base;
            base.ticker.messages = { "Bienvenue" };       // une bande sans message ne s'affiche pas
            base.band.itemId = "jean-3";                  // ni un bandeau sans diapositive
            base.pip.mediaId = "camera-2";                // ni une incrustation sans média
            const bool was = Mix::isShown(base, channel);
            const ProgramMix toggled = Mix::withChannel(base, channel, !was);
            QCOMPARE(Mix::isShown(toggled, channel), !was);
            for (const QString &other : Mix::channels()) {
                if (other != channel)
                    QVERIFY2(Mix::isShown(toggled, other) == Mix::isShown(base, other), qPrintable(channel + " → " + other));
            }
        }
        QVERIFY(Mix::withChannel(ProgramMix(), "inconnu", true) == ProgramMix());
        QVERIFY(!Mix::isChannel("inconnu") && Mix::isChannel("black"));
    }

    void clearAllEmptiesTheOutputAndLiftsTheSafeties()
    {
        ProgramMix mix;
        mix.black = mix.safety = mix.overlay.announcements = true;
        mix = Mix::clearedAll(mix);
        QVERIFY(mix.content.cleared && mix.background.cleared);
        QVERIFY(!mix.overlay.announcements && !mix.safety && !mix.black && !mix.ticker.shown);
        QCOMPARE(Mix::summary(mix), QStringList({ "texte effacé", "média effacé" }));
    }

    void liveGesturesKeepTheirRules()
    {
        ProgramMix mix = Mix::clearedAll(ProgramMix());
        mix.black = true;
        // Une autre diapositive réaffiche le texte, rien d'autre.
        const ProgramMix nextSlide = Mix::after(mix, Mix::Event::SlideChanged);
        QVERIFY(!nextSlide.content.cleared && nextSlide.background.cleared && nextSlide.black);
        // Un nouvel envoi réaffiche le média, rien d'autre.
        const ProgramMix applied = Mix::after(mix, Mix::Event::ProgramApplied);
        QVERIFY(!applied.background.cleared && applied.content.cleared && applied.black);
        // Un autre service repart de zéro.
        QVERIFY(Mix::after(mix, Mix::Event::ServiceOpened) == ProgramMix());
    }

    void theFormatRoundTripsAndKeepsWhatItDoesNotKnow()
    {
        ProgramMix mix;
        mix.black = true;
        mix.content.cleared = true;
        mix.overlay.announcements = true;
        QJsonObject json = mix.toJson();
        // Une version plus récente aura d'autres canaux : ils traversent sans être perdus.
        json.insert("pips", QJsonArray { QJsonObject { { "id", "pip-1" }, { "sourceId", "camera-2" } } });
        json.insert("logo", QJsonObject { { "shown", true }, { "corner", "top-right" } });
        const ProgramMix read = ProgramMix::fromJson(json);
        QVERIFY(read.black && read.content.cleared && read.overlay.announcements && !read.safety);
        QCOMPARE(read.toJson(), json);
        // Abîmé ou vide : l'état ordinaire.
        QVERIFY(ProgramMix::fromJson({}) == ProgramMix());
        QVERIFY(ProgramMix::fromJson(QJsonObject { { "black", "oui" }, { "content", 3 } }) == ProgramMix());
    }

    // Le son de l'incrustation : coupé par défaut ; réglé, il est gardé avec les canaux (reprise après arrêt), borné.
    void thePipSoundIsKeptWithTheChannels()
    {
        ProgramMix mix;
        QVERIFY(!mix.pip.audio);
        QCOMPARE(mix.pip.volume, 1.0);
        mix.pip.mediaId = "video-1";
        mix.pip.shown = true;
        mix.pip.audio = true;
        mix.pip.volume = 0.4;
        const ProgramMix back = ProgramMix::fromJson(mix.toJson());
        QVERIFY(back.pip.audio);
        QCOMPARE(back.pip.volume, 0.4);
        QJsonObject json = mix.toJson();
        QJsonObject pip = json.value("pip").toObject();
        pip.insert("volume", 7.0);
        json.insert("pip", pip);
        QCOMPARE(ProgramMix::fromJson(json).pip.volume, 1.0);
        // Un ancien enregistrement, sans réglage de son : coupé.
        pip.remove("audio");
        json.insert("pip", pip);
        QVERIFY(!ProgramMix::fromJson(json).pip.audio);
    }

    void aPinnedBackgroundStaysThroughTheLiveGestures()
    {
        ProgramMix mix = Mix::pinned(ProgramMix(), "video-1");
        QVERIFY(mix.background.isPinned());
        QCOMPARE(mix.background.mediaId, QString("video-1"));
        QVERIFY(Mix::summary(mix).contains("fond épinglé"));
        // Effacé par l'opérateur, il ne revient pas tout seul avec le verset suivant.
        mix = Mix::withChannel(mix, "background", false);
        QVERIFY(Mix::after(mix, Mix::Event::ProgramApplied).background.cleared);
        QVERIFY(Mix::after(mix, Mix::Event::SlideChanged).background.isPinned());
        // « Effacer tout » le masque mais ne le détache pas ; un autre service, si.
        const ProgramMix cleared = Mix::clearedAll(Mix::pinned(ProgramMix(), "video-1"));
        QVERIFY(cleared.background.isPinned() && cleared.background.cleared);
        QVERIFY(!Mix::after(cleared, Mix::Event::ServiceOpened).background.isPinned());
        // Épingler le réaffiche ; détacher rend le fond de la diapositive.
        QVERIFY(!Mix::pinned(cleared, "video-2").background.cleared);
        QCOMPARE(Mix::unpinned(mix).background.mode, QString("slide"));
        QVERIFY(Mix::unpinned(mix).background.mediaId.isEmpty());
        QVERIFY(!Mix::pinned(ProgramMix(), "").background.isPinned());
        // Le format le garde ; un mode « pinned » sans média n'épingle rien.
        QVERIFY(ProgramMix::fromJson(Mix::pinned(ProgramMix(), "video-1").toJson()) == Mix::pinned(ProgramMix(), "video-1"));
        QVERIFY(!ProgramMix::fromJson(QJsonObject { { "background", QJsonObject { { "mode", "pinned" } } } }).background.isPinned());
    }

    void theTickerIsAChannelWithItsSettingsKeptInBounds()
    {
        ProgramMix mix;
        QVERIFY(!Mix::withChannel(mix, "ticker", true).ticker.shown);              // rien à faire défiler
        mix.ticker.messages = { "Bienvenue", "Repas partagé dimanche" };
        mix = Mix::withChannel(mix, "ticker", true);
        QVERIFY(mix.ticker.shown && Mix::summary(mix).contains("bande défilante"));
        QVERIFY(Mix::after(mix, Mix::Event::SlideChanged).ticker.shown);            // les diapositives ne la touchent pas
        QVERIFY(!Mix::clearedAll(mix).ticker.shown);
        QJsonObject json = mix.toJson();
        QJsonObject ticker = json.value("ticker").toObject();
        ticker.insert("speed", 5000);
        ticker.insert("size", 2);
        ticker.insert("position", "milieu");
        ticker.insert("messages", QJsonArray { "  Bienvenue ", "", "Repas" });
        json.insert("ticker", ticker);
        const ProgramMix read = ProgramMix::fromJson(json);
        QCOMPARE(read.ticker.speed, 800.0);
        QCOMPARE(read.ticker.size, 16);
        QCOMPARE(read.ticker.position, QString("bottom"));
        QCOMPARE(read.ticker.messages, QStringList({ "Bienvenue", "Repas" }));
        QVERIFY(read.ticker.shown);
    }
};

QTEST_MAIN(ProgramMixTest)
#include "tst_program_mix.moc"
