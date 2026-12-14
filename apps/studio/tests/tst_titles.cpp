// Titres animés : description des mouvements, garde-fou de la sortie, modèles de Lyne.

#include "app/StudioController.h"
#include "content/BuiltinThemes.h"
#include "content/TitleTemplates.h"
#include "media/BackgroundTemplates.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/MotionGuard.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

class TitlesTest : public QObject
{
    Q_OBJECT

private:
    static QVariantMap object(const QVariantMap &slide, int index) { return slide.value("objects").toList().value(index).toMap(); }

private slots:
    // --- Mouvements : ce que le rendu reçoit est toujours jouable -----------------------------

    void aMotionIsBroughtBackToWhatTheRendererCanPlay()
    {
        const QVariantMap usual = SlideResolver::resolveMotion({ { "in", "rise" }, { "out", "fade" }, { "durationMs", 700 }, { "delayMs", 200 } });
        QCOMPARE(usual.value("in").toString(), QString("rise"));
        QCOMPARE(usual.value("out").toString(), QString("fade"));
        QCOMPARE(usual.value("durationMs").toInt(), 700);
        QCOMPARE(usual.value("delayMs").toInt(), 200);
        QVERIFY(usual.value("moves").toBool());

        // Sans description : l'objet est là, immobile.
        const QVariantMap none = SlideResolver::resolveMotion({});
        QCOMPARE(none.value("in").toString(), QString("none"));
        QVERIFY(!none.value("moves").toBool());

        // Type inconnu, durées aberrantes : ramenés à du jouable, jamais transmis tels quels.
        const QVariantMap wild = SlideResolver::resolveMotion({ { "in", "explosion" }, { "out", "words" }, { "durationMs", 999999 },
                                                                { "delayMs", -50 }, { "holdMs", -1 } });
        QCOMPARE(wild.value("in").toString(), QString("none"));
        QCOMPARE(wild.value("out").toString(), QString("none"));        // « mot à mot » n'est pas une sortie
        QCOMPARE(wild.value("durationMs").toInt(), 4000);
        QCOMPARE(wild.value("delayMs").toInt(), 0);
        QCOMPARE(wild.value("holdMs").toInt(), 0);
        QVERIFY(!wild.value("moves").toBool());

        // Une tenue suivie d'une sortie est un mouvement, même sans entrée.
        QVERIFY(SlideResolver::resolveMotion({ { "out", "fade" }, { "holdMs", 5000 } }).value("moves").toBool());
        QVERIFY(!SlideResolver::resolveMotion({ { "holdMs", 5000 } }).value("moves").toBool());

        QCOMPARE(SlideResolver::resolveTransition({}).value("type").toString(), QString("cut"));
        QCOMPARE(SlideResolver::resolveTransition({ { "type", "fade" }, { "durationMs", 1 } }).value("durationMs").toInt(), 100);
        QCOMPARE(SlideResolver::resolveTransition({ { "type", "tornade" } }).value("type").toString(), QString("cut"));
        QVERIFY(SlideResolver::motionInTypes().contains("words") && !SlideResolver::motionOutTypes().contains("words"));
    }

    void aSlideKnowsHowLongItsMotionsLast()
    {
        Slide slide;
        slide.id = "s";
        slide.content = {
            { "layout", "title" },
            { "background", QJsonObject { { "type", "color" }, { "color", "#000000" } } },
            { "transition", QJsonObject { { "type", "fade" }, { "durationMs", 400 } } },
            { "objects", QJsonArray {
                QJsonObject { { "id", "a" }, { "type", "text" }, { "text", "Titre" },
                              { "motion", QJsonObject { { "in", "rise" }, { "durationMs", 500 }, { "delayMs", 100 } } },
                              { "outline", QJsonObject { { "width", 99 }, { "color", "#112233" } } },
                              { "scrim", QJsonObject { { "opacity", 0.5 } } }, { "uppercase", true }, { "letterSpacing", 8 } },
                QJsonObject { { "id", "b" }, { "type", "text" }, { "text", "Bandeau" },
                              { "motion", QJsonObject { { "in", "fade" }, { "out", "fade" }, { "durationMs", 300 }, { "holdMs", 4000 } } } },
                QJsonObject { { "id", "c" }, { "type", "text" }, { "text", "Immobile" } },
            } },
        };
        const QVariantMap resolved = SlideResolver::resolve(slide, {});
        // Le plus long : 300 d'entrée + 4000 de tenue + 300 de sortie.
        QCOMPARE(resolved.value("motionMs").toInt(), 4600);
        QCOMPARE(resolved.value("transition").toMap().value("type").toString(), QString("fade"));
        QCOMPARE(object(resolved, 0).value("outlineWidth").toDouble(), 12.0);                // borné
        QCOMPARE(object(resolved, 0).value("outlineColor").toString(), QString("#112233"));
        QCOMPARE(object(resolved, 0).value("scrimOpacity").toDouble(), 0.5);
        QVERIFY(object(resolved, 0).value("uppercase").toBool());
        QCOMPARE(object(resolved, 0).value("letterSpacing").toDouble(), 8.0);
        QVERIFY(!object(resolved, 2).value("motion").toMap().value("moves").toBool());
        QCOMPARE(object(resolved, 2).value("outlineWidth").toDouble(), 0.0);

        // Une diapositive ordinaire reste ce qu'elle était : rien ne bouge, transition franche.
        slide.content.remove("transition");
        slide.content.insert("objects", QJsonArray { QJsonObject { { "id", "c" }, { "type", "text" }, { "text", "Paroles" } } });
        const QVariantMap plain = SlideResolver::resolve(slide, {});
        QCOMPARE(plain.value("motionMs").toInt(), 0);
        QCOMPARE(plain.value("transition").toMap().value("type").toString(), QString("cut"));
    }

    // --- Garde-fou : une animation ne vaut jamais une sortie qui saccade ------------------------

    void sustainedSlowFramesSwitchToStaticAndTheOperatorIsTold()
    {
        MotionGuard guard;
        QSignalSpy notices(&guard, &MotionGuard::notice);
        QVERIFY(guard.isActive());
        QVERIFY(!guard.isAnimating());

        // Hors animation, rien n'est mesuré.
        for (int i = 0; i < 100; ++i)
            guard.reportFrame(0.3);
        QVERIFY(!guard.isDegraded());

        guard.animationStarted();
        QVERIFY(guard.isAnimating());
        // Des images fluides, avec un à-coup isolé de temps en temps : pas de quoi s'inquiéter.
        for (int i = 0; i < 300; ++i)
            guard.reportFrame(i % 10 == 0 ? 0.12 : 0.016);
        QVERIFY(!guard.isDegraded());
        QCOMPARE(notices.count(), 0);

        // La sortie peine durablement : secours statique, une seule annonce.
        for (int i = 0; i < 20; ++i)
            guard.reportFrame(0.09);
        QVERIFY(guard.isDegraded());
        QVERIFY(!guard.isActive());
        QCOMPARE(notices.count(), 1);
        QCOMPARE(notices.at(0).at(0).toString(), QString("warning"));
        QVERIFY(guard.statusText().contains("statique"));
        for (int i = 0; i < 50; ++i)
            guard.reportFrame(0.09);
        QCOMPARE(notices.count(), 1);
        guard.animationFinished();
        QVERIFY(!guard.isAnimating());
        guard.animationFinished();                                              // un appel de trop ne dérègle rien
        QVERIFY(!guard.isAnimating());

        // L'opérateur réessaie : les animations reviennent, jugées sur de nouvelles images.
        guard.restore();
        QVERIFY(guard.isActive());
        guard.animationStarted();
        for (int i = 0; i < 11; ++i)
            guard.reportFrame(0.09);
        QVERIFY(!guard.isDegraded());                                           // onze images lentes : pas encore
        guard.reportFrame(0.09);
        QVERIFY(guard.isDegraded());
    }

    void theOperatorCanTurnAnimationsOffAndTheChoiceIsKept()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        {
            MotionGuard guard(&library);
            QVERIFY(guard.isEnabled());
            guard.setEnabled(false);
            QVERIFY(!guard.isActive());
            QVERIFY(guard.statusText().contains("désactivées"));
            guard.animationStarted();
            for (int i = 0; i < 40; ++i)
                guard.reportFrame(0.2);
            QVERIFY(!guard.isDegraded());                                       // éteintes : rien à juger
        }
        MotionGuard again(&library);                                            // comme au redémarrage
        QVERIFY(!again.isEnabled());
        again.setEnabled(true);
        QVERIFY(again.isActive());
    }

    // --- Modèles de Lyne --------------------------------------------------------------------------

    void everyTemplateBuildsASlideThatMovesAndStaysEditable()
    {
        QVERIFY(titleTemplates().size() >= 16);
        QSet<QString> categories;
        QSet<QString> ids;
        for (const TitleTemplate &model : titleTemplates()) {
            QVERIFY2(!ids.contains(model.id), qPrintable(model.id));
            ids.insert(model.id);
            categories.insert(model.category);
            QVERIFY(!model.name.isEmpty() && !model.description.isEmpty() && !model.fields.isEmpty());
            QVERIFY(titleCategoryLabel(model.category) != titleCategoryLabel("inconnue"));

            // Avec les textes d'exemple : une diapositive, dont au moins un objet bouge.
            const ServiceItem item = buildTitleItem(model.id, {}, true);
            QCOMPARE(item.kind, QString("title"));
            QCOMPARE(item.slides.size(), 1);
            QVERIFY(!item.title.isEmpty());
            const QVariantMap resolved = SlideResolver::resolve(item.slides.constFirst(), {});
            QVERIFY2(resolved.value("motionMs").toInt() >= 300, qPrintable(model.id));
            QSet<QString> objectIds;
            for (const QVariant &entry : resolved.value("objects").toList()) {
                const QVariantMap o = entry.toMap();
                QVERIFY(!o.value("autoPlaced").toBool());                       // chaque objet a sa place, retouchable
                QVERIFY(o.value("x").toDouble() >= 0 && o.value("x").toDouble() + o.value("w").toDouble() <= 1.0001);
                QVERIFY(o.value("y").toDouble() >= 0 && o.value("y").toDouble() + o.value("h").toDouble() <= 1.0001);
                QVERIFY(!o.value("id").toString().isEmpty() && !objectIds.contains(o.value("id").toString()));
                objectIds.insert(o.value("id").toString());
            }
        }
        // Les huit familles demandées.
        for (const char *category : { "lyrics", "subtitle", "lower-third", "announcement", "scripture", "countdown", "bumper", "sermon",
                                      "quote", "welcome", "prayer", "giving" })
            QVERIFY2(categories.contains(category), category);
        // Les points clés : un point par ligne, qui apparaissent ligne à ligne.
        const QJsonArray points = buildTitleItem("key-points", {}, true).slides.constFirst().content.value("objects").toArray();
        bool lines = false;
        for (const QJsonValue &object : points)
            lines = lines || (object.toObject().value("text").toString().count('\n') == 2
                              && object.toObject().value("motion").toObject().value("in").toString() == QLatin1String("lines"));
        QVERIFY(lines);
        QVERIFY(titleTemplate("lower-third") != nullptr);
        QVERIFY(titleTemplate("inconnu") == nullptr);
        QVERIFY(buildTitleItem("inconnu", {}, true).slides.isEmpty());
    }

    void everyLyneBackgroundIsDrawnTheSameEveryTimeAndLooksAsAnnounced()
    {
        QCOMPARE(backgroundTemplates().size(), 14);
        QSet<QByteArray> seen;
        for (const BackgroundTemplate &entry : backgroundTemplates()) {
            const QImage image = renderBackground(entry.id, QSize(480, 270));
            QCOMPARE(image.size(), QSize(480, 270));
            QCOMPARE(renderBackground(entry.id, QSize(480, 270)), image);   // même fond à chaque fois, à l'octet près
            const QImage small = image.scaled(48, 27).convertToFormat(QImage::Format_RGB32);
            double sum = 0;
            for (int y = 0; y < small.height(); ++y) {
                for (int x = 0; x < small.width(); ++x)
                    sum += qGray(small.pixel(x, y));
            }
            const double mean = sum / (small.width() * small.height());
            // Un fond sombre garde un texte clair lisible, un fond clair un texte sombre.
            QVERIFY2(entry.light ? mean > 190 : mean < 110, qPrintable(QString("%1 : luminance %2").arg(entry.id).arg(mean)));
            const QByteArray key(reinterpret_cast<const char *>(small.constBits()), small.sizeInBytes());
            QVERIFY2(!seen.contains(key), qPrintable(entry.id));
            seen.insert(key);
            QVERIFY(!entry.name.isEmpty() && !entry.category.isEmpty());
        }
        QCOMPARE(renderBackground(QStringLiteral("aurore"), QSize(1920, 1080)).size(), QSize(1920, 1080));
        QVERIFY(renderBackground(QStringLiteral("inconnu"), QSize(10, 10)).isNull());
        QVERIFY(backgroundTemplate(QStringLiteral("inconnu")) == nullptr);
    }

    void theModernThemesAreBuiltIn()
    {
        QStringList ids;
        for (const Theme &theme : builtinThemes())
            ids << theme.id;
        for (const QString &id : { themes::kAurora, themes::kOcean, themes::kSlate, themes::kPaper, themes::kSubtitles, themes::kContrast })
            QVERIFY2(ids.contains(id), qPrintable(id));
        QCOMPARE(QSet<QString>(ids.begin(), ids.end()).size(), ids.size());
    }

    void whatTheOperatorTypesIsWhatGoesOnTheSlideAndNothingElse()
    {
        const ServiceItem item = buildTitleItem("lower-third", { { "name", "  Awa Koné " }, { "role", "" } });
        QCOMPARE(item.title, QString("Awa Koné"));
        QStringList texts;
        for (const QJsonValue &object : item.slides.constFirst().content.value("objects").toArray()) {
            if (object.toObject().value("type").toString() == "text")
                texts << object.toObject().value("text").toString();
        }
        QCOMPARE(texts, QStringList({ "Awa Koné" }));                            // la fonction, vide, n'est pas inventée
        // Rien de saisi : pas de diapositive vide au déroulé (le texte d'exemple ne sert qu'à l'aperçu).
        QVERIFY(buildTitleItem("lower-third", {}).slides.isEmpty());
        QVERIFY(buildTitleItem("subtitle", { { "text", "   " } }).slides.isEmpty());
        // Le compte à rebours, lui, vaut par sa durée.
        const ServiceItem countdown = buildTitleItem("countdown", { { "minutes", "3" } });
        QCOMPARE(countdown.slides.size(), 1);
        QCOMPARE(countdown.slides.constFirst().content.value("objects").toArray().at(0).toObject().value("seconds").toInt(), 180);
        QCOMPARE(buildTitleItem("countdown", { { "minutes", "abc" } }).slides.constFirst().content.value("objects").toArray()
                     .at(0).toObject().value("seconds").toInt(), 300);
    }

    void aTitleIsAddedToTheRundownAndPreviewedWithTheServiceTheme()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        StudioController studio(&library, &document, &live);

        const QVariantList templates = studio.titleTemplates();
        QVERIFY(templates.size() >= 8);
        QVERIFY(!templates.at(0).toMap().value("fields").toList().isEmpty());
        QVERIFY(!templates.at(0).toMap().value("categoryLabel").toString().isEmpty());

        // L'aperçu montre les textes d'exemple tant que rien n'est saisi, puis ce qui est saisi.
        const QVariantMap sample = studio.titlePreview("announcement", {});
        QCOMPARE(sample.value("objects").toList().size(), 3);
        QVERIFY(sample.value("motionMs").toInt() > 0);
        const QVariantMap typed = studio.titlePreview("announcement", { { "title", "Vente de gâteaux" } });
        QCOMPARE(object(typed, 0).value("text").toString(), QString("Vente de gâteaux"));
        QVERIFY(studio.titlePreview("inconnu", {}).isEmpty());

        QCOMPARE(studio.addTitle("bumper", { { "title", "Un nouveau départ" } }), -1);     // pas de service ouvert
        QVERIFY(studio.newService("Culte"));
        QCOMPARE(studio.addTitle("inconnu", {}), -1);
        QCOMPARE(studio.addTitle("bumper", {}), -1);                                       // vide : refusé
        QCOMPARE(studio.addTitle("bumper", { { "title", "Un nouveau départ" } }), 0);
        const ServiceItem &item = document.service().items.at(0);
        QCOMPARE(item.kind, QString("title"));
        QCOMPARE(itemKindLabel(item.kind), QString("Titre"));
        QCOMPARE(item.title, QString("Un nouveau départ"));
        QVERIFY(live.goToItem(0));
        QVERIFY(live.programSlide().value("motionMs").toInt() > 0);

        // Le mouvement d'un objet se retouche comme le reste, et la transition de la diapositive aussi.
        const QString objectId = item.slides.at(0).content.value("objects").toArray().at(2).toObject().value("id").toString();
        QVERIFY(studio.updateObject(0, 0, objectId, { { "motion", QVariantMap { { "in", "fade" }, { "durationMs", 300 } } } }));
        QVERIFY(studio.setSlideField(0, 0, "transition", QVariantMap { { "type", "cut" } }));
        const QVariantMap after = live.resolvedSlide(0, 0);
        QCOMPARE(object(after, 2).value("motion").toMap().value("in").toString(), QString("fade"));
        QCOMPARE(after.value("transition").toMap().value("type").toString(), QString("cut"));
        QVERIFY(studio.undo());                                                            // annulable, comme toute retouche
        QCOMPARE(live.resolvedSlide(0, 0).value("transition").toMap().value("type").toString(), QString("fade"));

        QCOMPARE(studio.motionChoices(false).size(), SlideResolver::motionInTypes().size());
        QVERIFY(studio.motionChoices(true).size() < studio.motionChoices(false).size());
        QVERIFY(!studio.motionChoices(false).at(1).toMap().value("label").toString().isEmpty());
    }
};

QTEST_MAIN(TitlesTest)
#include "tst_titles.moc"
