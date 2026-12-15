// Régie à deux pistes : une scène = une base (Piste 1) + des superpositions (Piste 2). Le texte reste toujours
// au-dessus des médias, PREVIEW est l'antenne plus les changements préparés, et l'ancien format des canaux se relit.

#include "presentation/ProgramMix.h"
#include "presentation/Scene.h"

#include <QJsonArray>
#include <QtTest>

using namespace lyne;

namespace {

SceneBase slideBase(const QString &itemId = QStringLiteral("chant"), int slide = 0)
{
    SceneBase base;
    base.kind = SceneBase::Kind::Slide;
    base.itemId = itemId;
    base.slide = slide;
    return base;
}

SceneBase mediaBase(const QString &mediaId = QStringLiteral("fond"))
{
    SceneBase base;
    base.kind = SceneBase::Kind::Media;
    base.mediaId = mediaId;
    return base;
}

SceneBase cameraBase()
{
    SceneBase base;
    base.kind = SceneBase::Kind::Camera;
    base.deviceId = QStringLiteral("camera-1");
    return base;
}

SceneOverlay pip(const QString &id = QStringLiteral("pip"), bool on = true)
{
    return { id, QStringLiteral("pip"), on,
             { { QStringLiteral("source"), QJsonObject { { QStringLiteral("kind"), QStringLiteral("media") },
                                                         { QStringLiteral("mediaId"), QStringLiteral("video-2") } } } } };
}

SceneOverlay band(bool on = true)
{
    return { QStringLiteral("bandeau"), QStringLiteral("band"), on,
             { { QStringLiteral("itemId"), QStringLiteral("romains") }, { QStringLiteral("slide"), 2 } } };
}

SceneOverlay ticker(bool on = true)
{
    return { Scenes::kTickerId, QStringLiteral("ticker"), on,
             { { QStringLiteral("messages"), QJsonArray { QStringLiteral("Bienvenue") } } } };
}

QStringList ids(const QList<Layer> &layers)
{
    QStringList list;
    for (const Layer &layer : layers)
        list << layer.id;
    return list;
}

} // namespace

class SceneTest : public QObject
{
    Q_OBJECT

private slots:
    // La règle impérative : sur toutes les combinaisons de base, d'effacements, de superpositions (dans les deux
    // ordres de la Piste 2), de secours et de noir, aucun calque de texte n'est sous un calque de média.
    void textIsAlwaysAboveEveryMedia()
    {
        const QList<SceneBase> bases { SceneBase {}, slideBase(), mediaBase(), cameraBase() };
        const QList<SceneOverlay> all {
            pip(), { QStringLiteral("logo"), QStringLiteral("logo"), true, { { QStringLiteral("mediaId"), QStringLiteral("logo") } } },
            band(), { QStringLiteral("titre"), QStringLiteral("title"), true, { { QStringLiteral("itemId"), QStringLiteral("awa") } } },
            ticker(), { Scenes::kAnnouncementsId, QStringLiteral("announcement"), true, {} },
        };
        int checked = 0;
        for (const SceneBase &base : bases) {
            for (int flags = 0; flags < 8; ++flags) {
                for (int subset = 0; subset < (1 << all.size()); ++subset) {
                    for (bool reversed : { false, true }) {
                        for (int urgent = 0; urgent < 4; ++urgent) {
                            Program program;
                            program.scene.base = base;
                            program.scene.textCleared = flags & 1;
                            program.scene.mediaCleared = flags & 2;
                            program.scene.pinnedBackground = (flags & 4) ? QStringLiteral("boucle") : QString();
                            for (qsizetype i = 0; i < all.size(); ++i) {
                                const qsizetype at = reversed ? all.size() - 1 - i : i;
                                if (subset & (1 << at))
                                    program.scene.overlays.append(all.at(at));
                            }
                            program.safety = urgent & 1;
                            program.black = urgent & 2;
                            const QList<Layer> layers = Scenes::stack(program);
                            int highestMedia = -1;
                            int lowestText = layers.size();
                            for (int i = 0; i < layers.size(); ++i) {
                                if (Scenes::isMedia(layers.at(i).layerClass))
                                    highestMedia = qMax(highestMedia, i);
                                if (Scenes::isText(layers.at(i).layerClass))
                                    lowestText = qMin(lowestText, i);
                                if (i > 0)
                                    QVERIFY(layers.at(i - 1).layerClass <= layers.at(i).layerClass);
                            }
                            QVERIFY2(highestMedia < lowestText, qPrintable(ids(layers).join(QStringLiteral(" < "))));
                            ++checked;
                        }
                    }
                }
            }
        }
        QCOMPARE(checked, 4 * 8 * 64 * 2 * 4);
    }

    void theStackShowsWhatIsVisible()
    {
        Scene scene;
        QVERIFY(Scenes::stack(scene).isEmpty());
        scene = Scenes::withBase(scene, slideBase());
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "base-media", "base-text" }));
        QCOMPARE(Scenes::stack(scene).at(0).kind, QString("slide"));
        scene.pinnedBackground = QStringLiteral("boucle");
        QCOMPARE(Scenes::stack(scene).at(0).kind, QString("pinned"));
        // Une PiP passe sous le texte de la base, quel que soit son rang dans la Piste 2.
        scene = Scenes::withOverlay(scene, band());
        scene = Scenes::withOverlay(scene, pip());
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "base-media", "pip", "base-text", "bandeau" }));
        // Deux PiP gardent entre elles l'ordre de la piste.
        scene = Scenes::withOverlay(scene, pip(QStringLiteral("pip-2")));
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "base-media", "pip", "pip-2", "base-text", "bandeau" }));
        // Une base média ou caméra n'a pas de texte ; le fond épinglé ne s'y ajoute pas.
        scene = Scenes::withBase(scene, cameraBase());
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "base-media", "pip", "pip-2", "bandeau" }));
        QCOMPARE(Scenes::stack(scene).at(0).kind, QString("camera"));
        // Effacer le média retire le fond ; éteindre une superposition la retire.
        scene = Scenes::cleared(scene, QStringLiteral("media"));
        scene = Scenes::toggled(scene, QStringLiteral("pip"), false);
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "pip-2", "bandeau" }));
        // Un type inconnu (version plus récente) reste dans la piste mais n'est pas dessiné.
        scene.overlays.append({ QStringLiteral("hologramme"), QStringLiteral("hologram"), true, {} });
        QCOMPARE(ids(Scenes::stack(scene)), QStringList({ "pip-2", "bandeau" }));
        Program program { scene, true, true, {} };
        QCOMPARE(ids(Scenes::stack(program)).mid(2), QStringList({ "safety", "black" }));
    }

    void overlaysAreCheckedAndKeptInBounds()
    {
        QString why;
        QVERIFY(!Scenes::accepts({ QString(), QStringLiteral("pip"), true, {} }, &why));
        QVERIFY(!why.isEmpty());
        QVERIFY(!Scenes::accepts({ QStringLiteral("x"), QStringLiteral("hologram"), true, {} }, &why));
        QVERIFY(why.contains(QStringLiteral("hologram")));
        QVERIFY(!Scenes::accepts({ QStringLiteral("pip"), QStringLiteral("pip"), true, {} }, &why));
        QVERIFY(why.contains(QStringLiteral("source")));
        QVERIFY(!Scenes::accepts({ QStringLiteral("logo"), QStringLiteral("logo"), true, {} }));
        QVERIFY(!Scenes::accepts({ QStringLiteral("b"), QStringLiteral("band"), true, { { QStringLiteral("text"), QStringLiteral("  ") } } }));
        QVERIFY(Scenes::accepts({ QStringLiteral("b"), QStringLiteral("band"), true, { { QStringLiteral("text"), QStringLiteral("Bienvenue") } } }));
        QVERIFY(!Scenes::accepts({ QStringLiteral("t"), QStringLiteral("title"), true, {} }));
        // Une bande sans message se règle, mais ne s'allume pas.
        QVERIFY(Scenes::accepts({ Scenes::kTickerId, QStringLiteral("ticker"), false, {} }));
        QVERIFY(!Scenes::accepts({ Scenes::kTickerId, QStringLiteral("ticker"), true, {} }, &why));
        Scene scene = Scenes::withOverlay({}, { Scenes::kTickerId, QStringLiteral("ticker"), true, {} });
        QVERIFY(scene.overlays.isEmpty());

        // Cadre ramené dans l'image, taille minimale ; réglages inconnus gardés.
        SceneOverlay framed = pip();
        framed.params.insert(QStringLiteral("rect"), QJsonObject { { QStringLiteral("x"), 0.9 }, { QStringLiteral("y"), -1 },
                                                                   { QStringLiteral("w"), 0.5 }, { QStringLiteral("h"), 0.001 } });
        framed.params.insert(QStringLiteral("bordure"), QStringLiteral("arrondie"));
        const QJsonObject rect = Scenes::normalized(framed).params.value(QStringLiteral("rect")).toObject();
        QCOMPARE(rect.value(QStringLiteral("w")).toDouble(), 0.5);
        QCOMPARE(rect.value(QStringLiteral("x")).toDouble(), 0.5);
        QCOMPARE(rect.value(QStringLiteral("y")).toDouble(), 0.0);
        QCOMPARE(rect.value(QStringLiteral("h")).toDouble(), 0.05);
        QCOMPARE(Scenes::normalized(framed).params.value(QStringLiteral("bordure")).toString(), QString("arrondie"));
        // Un cadre absent prend sa place par défaut (en haut à droite).
        QVERIFY(Scenes::normalized(pip()).params.value(QStringLiteral("rect")).toObject().value(QStringLiteral("x")).toDouble() > 0.5);
        // Bande : mêmes bornes que le canal d'avant.
        SceneOverlay fast = ticker();
        fast.params.insert(QStringLiteral("speed"), 5000);
        fast.params.insert(QStringLiteral("position"), QStringLiteral("milieu"));
        const SceneOverlay bounded = Scenes::normalized(fast);
        QCOMPARE(bounded.params.value(QStringLiteral("speed")).toDouble(), 800.0);
        QCOMPARE(bounded.params.value(QStringLiteral("position")).toString(), QString("bottom"));
        QVERIFY(!bounded.params.contains(QStringLiteral("shown")));
        // Base invalide refusée.
        SceneBase noItem;
        noItem.kind = SceneBase::Kind::Slide;
        QVERIFY(!noItem.isValid());
        QCOMPARE(Scenes::withBase(Scenes::withBase({}, mediaBase()), noItem).base, mediaBase());
    }

    // PREVIEW = l'antenne + les changements préparés : un geste direct à l'antenne se voit en PREVIEW tant que la
    // préparation n'y touche pas ; passer à l'antenne rend exactement PREVIEW.
    void thePreviewIsTheLiveSceneWithPreparedChanges()
    {
        Scene live = Scenes::withOverlay(Scenes::withBase({}, slideBase(QStringLiteral("chant"), 1)), ticker());
        SceneChanges changes;
        QVERIFY(changes.isEmpty());
        QCOMPARE(Scenes::composed(live, changes), live);

        changes = Scenes::preparedBase(changes, slideBase(QStringLiteral("chant"), 2));
        changes = Scenes::preparedOverlay(changes, band());
        Scene preview = Scenes::composed(live, changes);
        QCOMPARE(preview.base.slide, 2);
        QVERIFY(preview.overlay(QStringLiteral("bandeau"))->on);
        QVERIFY(preview.overlay(Scenes::kTickerId)->on);
        QVERIFY(!live.overlay(QStringLiteral("bandeau")));                    // l'antenne n'a pas bougé

        // Direct à l'antenne : la bande s'éteint ; PREVIEW suit, puisque la préparation n'y touche pas.
        live = Scenes::toggled(live, Scenes::kTickerId, false);
        preview = Scenes::composed(live, changes);
        QVERIFY(!preview.overlay(Scenes::kTickerId)->on);
        // Un bandeau préparé éteint reste éteint en PREVIEW même s'il s'allume à l'antenne.
        live = Scenes::withOverlay(live, band(true));
        changes = Scenes::preparedOverlay(changes, band(false));
        QVERIFY(!Scenes::composed(live, changes).overlay(QStringLiteral("bandeau"))->on);

        // L'antenne effacée : une nouvelle base préparée revient entière ; une préparation sans base garde l'effacement.
        live = Scenes::cleared(live, QStringLiteral("text"));
        QVERIFY(!Scenes::composed(live, changes).textCleared);
        QVERIFY(Scenes::composed(live, Scenes::preparedOverlay({}, pip())).textCleared);

        // Prendre : l'antenne devient PREVIEW.
        const Scene taken = Scenes::composed(live, changes);
        const Scenes::Diff difference = Scenes::diff(live, taken);
        QVERIFY(difference.baseChanged);
        QVERIFY(difference.textChanged);
        QCOMPARE(difference.turnedOff, QStringList({ "bandeau" }));
    }

    void clearingActsOnOneLayerOnly()
    {
        Program program;
        program.scene = Scenes::withOverlay(Scenes::withOverlay(Scenes::withBase({}, slideBase()), pip()), ticker());
        program.black = true;
        Scene scene = Scenes::cleared(program.scene, QStringLiteral("text"));
        QVERIFY(scene.textCleared && !scene.mediaCleared);
        QVERIFY(scene.overlay(QStringLiteral("pip"))->on);
        scene = Scenes::cleared(scene, QStringLiteral("pip"));
        QVERIFY(!scene.overlay(QStringLiteral("pip"))->on);
        QVERIFY(scene.overlay(Scenes::kTickerId)->on);
        QCOMPARE(Scenes::cleared(scene, QStringLiteral("inconnu")), scene);
        QCOMPARE(Scenes::toggled(scene, QStringLiteral("inconnu"), true), scene);
        scene = Scenes::cleared(scene, QStringLiteral("base"));
        QCOMPARE(scene.base.kind, SceneBase::Kind::None);
        QCOMPARE(scene.overlays.size(), 2);
        // Nouvelle base : texte et fond reviennent.
        scene = Scenes::cleared(Scenes::withBase(scene, slideBase()), QStringLiteral("media"));
        QVERIFY(scene.mediaCleared);
        QVERIFY(!Scenes::withBase(scene, slideBase(QStringLiteral("chant"), 3)).mediaCleared);
        // « Effacer tout » : rien ne reste visible sauf le noir et le secours levés ; la base et la Piste 2 restent.
        const Program clearedProgram = Scenes::clearedAll(program);
        QVERIFY(!clearedProgram.black && !clearedProgram.safety);
        QVERIFY(Scenes::stack(clearedProgram).isEmpty());
        QCOMPARE(clearedProgram.scene.base, slideBase());
        QCOMPARE(clearedProgram.scene.overlays.size(), 2);
        // Retirer de la piste.
        QVERIFY(!Scenes::without(program.scene, QStringLiteral("pip")).overlay(QStringLiteral("pip")));
    }

    void theDiffNamesWhatChanged()
    {
        const Scene before = Scenes::withOverlay(Scenes::withOverlay(Scenes::withBase({}, slideBase()), ticker()), pip());
        QVERIFY(Scenes::diff(before, before).isEmpty());
        SceneOverlay faster = ticker();
        faster.params.insert(QStringLiteral("speed"), 300);
        Scene after = Scenes::withOverlay(before, faster);
        after = Scenes::toggled(after, QStringLiteral("pip"), false);
        after = Scenes::withOverlay(after, band());
        after.pinnedBackground = QStringLiteral("boucle");
        const Scenes::Diff difference = Scenes::diff(before, after);
        QVERIFY(!difference.baseChanged);
        QVERIFY(difference.mediaChanged);
        QCOMPARE(difference.turnedOn, QStringList({ "bandeau" }));
        QCOMPARE(difference.turnedOff, QStringList({ "pip" }));
        QCOMPARE(difference.retuned, QStringList({ Scenes::kTickerId }));
    }

    void theProgramRoundTripsAndReadsTheOldChannels()
    {
        Program program;
        program.scene = Scenes::withOverlay(Scenes::withOverlay(Scenes::withBase({}, slideBase(QStringLiteral("chant"), 4)), pip()), ticker());
        program.scene.pinnedBackground = QStringLiteral("boucle");
        program.scene.mediaCleared = true;
        program.scene.overlays.append({ QStringLiteral("hologramme"), QStringLiteral("hologram"), true, { { QStringLiteral("z"), 3 } } });
        program.scene.unknown.insert(QStringLiteral("futur"), 1);
        program.safety = true;
        program.unknown.insert(QStringLiteral("autre"), QStringLiteral("x"));
        QCOMPARE(Program::fromJson(program.toJson()), program);
        QCOMPARE(program.toJson().value(QStringLiteral("version")).toInt(), 2);

        // Entrées abîmées : doublons et superpositions sans identifiant ignorés ; une allumée mais incomplète s'éteint.
        QJsonObject json = program.toJson();
        QJsonObject sceneJson = json.value(QStringLiteral("scene")).toObject();
        QJsonArray overlays = sceneJson.value(QStringLiteral("overlays")).toArray();
        overlays.append(pip().toJson());                                          // doublon
        overlays.append(QJsonObject { { QStringLiteral("kind"), QStringLiteral("pip") } });
        overlays.append(SceneOverlay { QStringLiteral("logo"), QStringLiteral("logo"), true, {} }.toJson());
        sceneJson.insert(QStringLiteral("overlays"), overlays);
        sceneJson.insert(QStringLiteral("base"), QJsonObject { { QStringLiteral("kind"), QStringLiteral("slide") } });
        json.insert(QStringLiteral("scene"), sceneJson);
        const Program damaged = Program::fromJson(json);
        QCOMPARE(damaged.scene.overlays.size(), 4);
        QVERIFY(!damaged.scene.overlay(QStringLiteral("logo"))->on);
        QCOMPARE(damaged.scene.base.kind, SceneBase::Kind::None);
        QCOMPARE(Program::fromJson({}), Program {});

        // Ancien format (session.mix avant les deux pistes) : fond épinglé, effacements, annonces, bande, urgences.
        ProgramMix mix;
        mix = Mix::pinned(mix, QStringLiteral("boucle"));
        mix.content.cleared = true;
        mix.overlay.announcements = true;
        mix.ticker.messages = QStringList { QStringLiteral("Repas dimanche") };
        mix.ticker.shown = true;
        mix.ticker.speed = 200;
        mix.black = true;
        mix.band = { true, QStringLiteral("jean-3"), 1 };
        mix.pip.shown = true;
        mix.pip.mediaId = QStringLiteral("video-2");
        mix.pip = Mix::withPipRect(mix.pip, 0.9, 0.9, 0.3, 0.3);
        mix.unknown.insert(QStringLiteral("logo"), true);
        const Program old = Program::fromJson(mix.toJson());
        QCOMPARE(old.scene.base.kind, SceneBase::Kind::None);
        QCOMPARE(old.scene.pinnedBackground, QString("boucle"));
        QVERIFY(old.scene.textCleared && !old.scene.mediaCleared);
        QVERIFY(old.black && !old.safety);
        QVERIFY(old.scene.overlay(Scenes::kAnnouncementsId)->on);
        const SceneOverlay *band = old.scene.overlay(Scenes::kTickerId);
        QVERIFY(band && band->on);
        QCOMPARE(band->params.value(QStringLiteral("speed")).toDouble(), 200.0);
        QCOMPARE(band->params.value(QStringLiteral("messages")).toArray().size(), 1);
        QVERIFY(old.unknown.contains(QStringLiteral("logo")));
        QVERIFY(old.scene.overlay(Scenes::kBandId)->on);
        const SceneOverlay *pipOverlay = old.scene.overlay(Scenes::kPipId);
        QVERIFY(pipOverlay && pipOverlay->on);
        QCOMPARE(pipOverlay->params.value(QStringLiteral("rect")).toObject().value(QStringLiteral("x")).toDouble(), 0.7);   // ramené dans l'image
        QVERIFY(Scenes::stack(old.scene).indexOf(Layer { Scenes::kPipId, QStringLiteral("pip"), LayerClass::Picture }) >= 0);
        QCOMPARE(old.scene.overlay(Scenes::kBandId)->params.value(QStringLiteral("slide")).toInt(), 1);
        QCOMPARE(Scenes::stack(old.scene).last().id, Scenes::kAnnouncementsId);   // bandeau sous le défilant et les annonces
        // La base vient de la position enregistrée, à part.
        QCOMPARE(Scenes::fromMix(mix, slideBase(QStringLiteral("chant"), 2)).base, slideBase(QStringLiteral("chant"), 2));
        // Une caméra incrustée : source caméra.
        ProgramMix camera;
        camera.pip.shown = true;
        camera.pip.cameraId = QStringLiteral("cam-1");
        QCOMPARE(Scenes::fromMix(camera).overlay(Scenes::kPipId)->params.value(QStringLiteral("source")).toObject().value(QStringLiteral("kind")).toString(),
                 QString("camera"));
        QVERIFY(Scenes::fromMix(camera).overlay(Scenes::kPipId)->on);
        QCOMPARE(ProgramMix::fromJson(camera.toJson()).pip.cameraId, QString("cam-1"));
        // Une bande réglée mais éteinte garde ses messages ; sans message, pas de bande.
        mix.ticker.shown = false;
        QVERIFY(!Scenes::fromMix(mix).overlay(Scenes::kTickerId)->on);
        mix.ticker.messages.clear();
        QVERIFY(!Scenes::fromMix(mix).overlay(Scenes::kTickerId));
    }
};

QTEST_APPLESS_MAIN(SceneTest)
#include "tst_scene.moc"
