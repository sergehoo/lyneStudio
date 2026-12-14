// Mise en page des thèmes : ce que les thèmes d'aujourd'hui donnent ne doit pas bouger quand le modèle s'étend
// (zones de texte, calques, zones libres), et ce que le modèle étendu ajoute est vérifié ici.

#include "app/StudioController.h"
#include "content/BuiltinThemes.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"
#include "presentation/TextFit.h"

#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QtTest>

using namespace lyne;

namespace {

QJsonObject text(const QString &id, const QString &role, const QString &value)
{
    return { { "id", id }, { "type", "text" }, { "role", role }, { "text", value } };
}

Slide slide(const QString &id, const QString &layout, const QJsonArray &objects, const QJsonObject &background = {})
{
    Slide s;
    s.id = id;
    s.label = id;
    s.content = { { "layout", layout }, { "objects", objects } };
    if (!background.isEmpty())
        s.content.insert("background", background);
    return s;
}

// Une diapositive de chaque mise en page, avec ses rôles habituels ; identifiants fixes.
QList<Slide> referenceSlides()
{
    return {
        slide("paroles", "lyrics", { text("p1", "body", "Première ligne\nDeuxième ligne") }),
        slide("paroles-titre", "lyrics", { text("p2", "title", "Titre"), text("p3", "body", "Corps"), text("p4", "caption", "Légende") }),
        slide("verset", "scripture", { text("v1", "body", "16 Texte du verset"), text("v2", "caption", "Jean 3:16 — X") }),
        slide("verset-titre", "scripture", { text("v3", "title", "Référence"), text("v4", "body", "Texte") }),
        slide("annonce", "announcement", { text("a1", "title", "Repas"), text("a2", "body", "Dimanche à midi"), text("a3", "caption", "Accueil") }),
        slide("compte", "countdown", { QJsonObject { { "id", "c1" }, { "type", "countdown" }, { "role", "title" }, { "seconds", 300 } },
                                       text("c2", "body", "Le culte commence bientôt") }),
        slide("titre", "title", { QJsonObject { { "id", "t1" }, { "type", "text" }, { "role", "title" }, { "text", "Placé" },
                                                { "x", 0.1 }, { "y", 0.2 }, { "w", 0.5 }, { "h", 0.1 } } }),
        slide("media", "media", { text("m1", "caption", "Légende du média") },
              QJsonObject { { "type", "media" }, { "mediaId", "absent" } }),
        slide("vide", "blank", {}),
    };
}

QJsonObject snapshot()
{
    QList<QPair<QString, QJsonObject>> styles { { "repli", fallbackThemeStyle() } };
    for (const Theme &theme : builtinThemes())
        styles.append({ theme.id, theme.style });
    QJsonObject all;
    for (const auto &[themeId, style] : std::as_const(styles)) {
        for (const Slide &s : referenceSlides())
            all.insert(themeId + "/" + s.id, QJsonObject::fromVariantMap(SlideResolver::resolve(s, style)));
    }
    return all;
}

const QString kGolden = QStringLiteral(LYNE_REPO_DIR "/apps/studio/tests/golden/theme-resolution.json");

} // namespace

class ThemeLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void todaysThemesResolveExactlyAsBefore()
    {
        const QJsonObject now = snapshot();
        if (qEnvironmentVariableIsSet("LYNE_RECORD_GOLDEN")) {
            QFile out(kGolden);
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
            out.write(QJsonDocument(now).toJson(QJsonDocument::Indented));
            QSKIP("référence enregistrée");
        }
        QFile in(kGolden);
        QVERIFY2(in.open(QIODevice::ReadOnly), qPrintable(kGolden));
        const QJsonObject before = QJsonDocument::fromJson(in.readAll()).object();
        QVERIFY(!before.isEmpty());
        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            const QJsonValue current = now.value(it.key());
            QVERIFY2(current == it.value(), qPrintable(QStringLiteral("%1 a changé :\navant %2\naprès %3").arg(
                it.key(), QString::fromUtf8(QJsonDocument(it.value().toObject()).toJson(QJsonDocument::Compact)).left(900),
                QString::fromUtf8(QJsonDocument(current.toObject()).toJson(QJsonDocument::Compact)).left(900))));
        }
        QCOMPARE(now.size(), before.size());
    }

    void aThemeZonePlacesARoleAndTheRestKeepsItsPlace()
    {
        QJsonObject style = fallbackThemeStyle();
        style.insert("zones", QJsonObject {
            { "scripture", QJsonObject { { "body", QJsonObject { { "x", 0.1 }, { "y", 0.15 }, { "w", 0.8 }, { "h", 0.5 }, { "valign", "top" } } } } },
            { "*", QJsonObject { { "caption", QJsonObject { { "x", -1 }, { "y", 0.9 }, { "w", 5 }, { "h", 0.05 } } } } },
        });
        const QVariantList verse = SlideResolver::resolve(referenceSlides().at(2), style).value("objects").toList();
        const QVariantMap body = verse.at(0).toMap();
        QCOMPARE(body.value("x").toDouble(), 0.1);
        QCOMPARE(body.value("y").toDouble(), 0.15);
        QCOMPARE(body.value("h").toDouble(), 0.5);
        QCOMPARE(body.value("valign").toString(), QString("top"));
        QVERIFY(body.value("autoPlaced").toBool());
        // « * » vaut pour toutes les mises en page ; les valeurs hors de la scène y sont ramenées.
        const QVariantMap caption = verse.at(1).toMap();
        QCOMPARE(caption.value("x").toDouble(), 0.0);
        QCOMPARE(caption.value("w").toDouble(), 1.0);
        const QVariantMap lyricsCaption = SlideResolver::resolve(referenceSlides().at(1), style).value("objects").toList().at(2).toMap();
        QCOMPARE(lyricsCaption.value("y").toDouble(), 0.9);
        // Sans zone, un rôle garde l'emplacement par défaut ; un objet placé à la main garde le sien.
        const QVariantMap lyricsBody = SlideResolver::resolve(referenceSlides().at(1), style).value("objects").toList().at(1).toMap();
        const QVariantMap defaultBody = SlideResolver::resolve(referenceSlides().at(1), fallbackThemeStyle()).value("objects").toList().at(1).toMap();
        QCOMPARE(lyricsBody.value("y"), defaultBody.value("y"));
        QCOMPARE(SlideResolver::resolve(referenceSlides().at(6), style).value("objects").toList().at(0).toMap().value("y").toDouble(), 0.2);
        // Marge intérieure : 96 px de la scène de 1920 rentrent la zone de 0,05 de chaque côté.
        style.insert("zones", QJsonObject { { "*", QJsonObject { { "body", QJsonObject { { "x", 0.1 }, { "y", 0.1 }, { "w", 0.8 }, { "h", 0.8 }, { "padding", 96 } } } } } });
        const QVariantMap padded = SlideResolver::resolve(referenceSlides().at(0), style).value("objects").toList().at(0).toMap();
        QVERIFY(qAbs(padded.value("x").toDouble() - 0.15) < 1e-9 && qAbs(padded.value("w").toDouble() - 0.7) < 1e-9);
    }

    void aZoneWinsOverTheBandAndTheVerseFrameFollowsIt()
    {
        const Theme band = [] { for (const Theme &t : builtinThemes()) if (t.id == themes::kLowerThird) return t; return Theme(); }();
        QJsonObject style = band.style;
        style.insert("zones", QJsonObject { { "*", QJsonObject { { "body", QJsonObject { { "x", 0.1 }, { "y", 0.2 }, { "w", 0.8 }, { "h", 0.3 } } } } } });
        const QVariantMap body = SlideResolver::resolve(referenceSlides().at(0), style).value("objects").toList().at(0).toMap();
        QCOMPARE(body.value("y").toDouble(), 0.2);
        // Le découpage des versets mesure la zone : plus basse, moins de texte par diapositive.
        QJsonObject tall = fallbackThemeStyle();
        QJsonObject shortZone = fallbackThemeStyle();
        shortZone.insert("zones", QJsonObject { { "scripture", QJsonObject { { "body", QJsonObject { { "x", 0.1 }, { "y", 0.4 }, { "w", 0.8 }, { "h", 0.25 } } } } } });
        const SlideBuilder::Options options;
        QVERIFY(TextFit::scriptureFrame(shortZone, options).box.height() < TextFit::scriptureFrame(tall, options).box.height());
    }

    // En bandeau : fond transparent, texte dans le bandeau du thème (ou un bandeau par défaut), sans zones ni calques ni
    // textes libres du thème, sans image ni vidéo (un média ne passe jamais au-dessus d'un texte).
    void aSlideInABandLeavesTheBaseVisibleAndKeepsOnlyItsText()
    {
        QJsonObject style = fallbackThemeStyle();
        style.insert("zones", QJsonObject { { "*", QJsonObject { { "body", QJsonObject { { "x", 0.1 }, { "y", 0.1 }, { "w", 0.8 }, { "h", 0.3 } } } } } });
        style.insert("layers", QJsonArray { QJsonObject { { "id", "cadre" }, { "type", "shape" }, { "x", 0 }, { "y", 0 }, { "w", 1 }, { "h", 1 } } });
        style.insert("freeTexts", QJsonArray { QJsonObject { { "id", "date" }, { "text", "{date}" } } });
        const Slide verse = slide("jean-3-16", "scripture",
                                  { text("v", "body", "Texte fictif du verset"),
                                    QJsonObject { { "id", "img" }, { "type", "image" }, { "mediaId", "photo" }, { "x", 0 }, { "y", 0 }, { "w", 1 }, { "h", 1 } } },
                                  QJsonObject { { "kind", "color" }, { "color", "#ff0000" } });
        const QVariantMap band = SlideResolver::resolveBand(verse, style);
        QCOMPARE(band.value("id").toString(), QString("bandeau-jean-3-16"));
        QCOMPARE(band.value("background").toMap().value("kind").toString(), QString("transparent"));
        QVERIFY(band.value("band").toMap().value("present").toBool());
        QVERIFY(band.value("themeLayers").toList().isEmpty());
        QVERIFY(band.value("themeTexts").toList().isEmpty());
        const QVariantList objects = band.value("objects").toList();
        QCOMPARE(objects.size(), 1);
        const QVariantMap body = objects.at(0).toMap();
        QCOMPARE(body.value("type").toString(), QString("text"));
        QVERIFY(body.value("y").toDouble() >= 0.74);                                 // dans le bandeau, pas dans la zone
        // Le bandeau du thème, s'il en a un, est gardé.
        QJsonObject themed = fallbackThemeStyle();
        themed.insert("band", QJsonObject { { "y", 0.8 }, { "height", 0.15 }, { "color", "#102030" }, { "opacity", 0.5 } });
        QCOMPARE(SlideResolver::resolveBand(verse, themed).value("band").toMap().value("y").toDouble(), 0.8);
        // La diapositive elle-même ne change pas.
        QVERIFY(SlideResolver::resolve(verse, style).value("background").toMap().value("kind").toString() != QLatin1String("transparent"));
    }

    void themeLayersAreResolvedInOrderAndAnImageGivesWayToAnOwnBackground()
    {
        QJsonObject style = fallbackThemeStyle();
        style.insert("layers", QJsonArray {
            QJsonObject { { "id", "photo" }, { "type", "image" }, { "mediaId", "absent" }, { "fit", "contain" }, { "opacity", 0.6 } },
            QJsonObject { { "id", "cadre" }, { "type", "shape" }, { "x", 0.05 }, { "y", 0.7 }, { "w", 0.9 }, { "h", 0.2 },
                          { "color", "#102030" }, { "radius", 24 }, { "borderColor", "#f2a31b" }, { "borderWidth", 99 } },
            QJsonObject { { "id", "logo" }, { "type", "shape" }, { "overText", true }, { "layouts", QJsonArray { "scripture" } } },
            QJsonObject { { "id", "inconnu" }, { "type", "video" } },
        });
        const QVariantMap lyrics = SlideResolver::resolve(referenceSlides().at(0), style);
        const QVariantList layers = lyrics.value("themeLayers").toList();
        QCOMPARE(layers.size(), 2);                                                   // le logo est réservé aux versets, « video » ignoré
        QCOMPARE(layers.at(0).toMap().value("id").toString(), QString("photo"));
        QCOMPARE(layers.at(0).toMap().value("fit").toString(), QString("contain"));
        QVERIFY(layers.at(0).toMap().value("missing").toBool());                      // média introuvable : signalé
        QVERIFY(lyrics.value("missingMedia").toStringList().contains("absent"));
        QCOMPARE(layers.at(1).toMap().value("borderWidth").toDouble(), 40.0);         // ramené à 40
        QCOMPARE(layers.at(1).toMap().value("radius").toDouble(), 24.0);
        const QVariantList verseLayers = SlideResolver::resolve(referenceSlides().at(2), style).value("themeLayers").toList();
        QCOMPARE(verseLayers.size(), 3);
        QVERIFY(verseLayers.at(2).toMap().value("overText").toBool());
        // La diapositive « média » a son propre fond : l'image du thème s'efface, le cadre reste.
        const QVariantList mediaLayers = SlideResolver::resolve(referenceSlides().at(7), style).value("themeLayers").toList();
        QCOMPARE(mediaLayers.size(), 1);
        QCOMPARE(mediaLayers.at(0).toMap().value("id").toString(), QString("cadre"));
    }

    void freeTextsReplaceTheirTokensAndFollowTheirLayouts()
    {
        QJsonObject style = fallbackThemeStyle();
        style.insert("freeTexts", QJsonArray {
            QJsonObject { { "id", "ref" }, { "text", "{reference}" }, { "layouts", QJsonArray { "scripture" } },
                          { "x", 0.05 }, { "y", 0.04 }, { "w", 0.5 }, { "h", 0.06 }, { "style", QJsonObject { { "size", 999 }, { "color", "#f2a31b" } } } },
            QJsonObject { { "id", "date" }, { "text", "Culte du {date}" } },
            QJsonObject { { "id", "vide" }, { "text", "   " } },
        });
        const QVariantList onVerse = SlideResolver::resolve(referenceSlides().at(2), style).value("themeTexts").toList();
        QCOMPARE(onVerse.size(), 2);
        QCOMPARE(onVerse.at(0).toMap().value("text").toString(), QString("verset"));     // le repère de la diapositive
        QCOMPARE(onVerse.at(0).toMap().value("size").toInt(), 400);
        QVERIFY(onVerse.at(1).toMap().value("text").toString().startsWith("Culte du "));
        QVERIFY(!onVerse.at(1).toMap().value("text").toString().contains('{'));
        QCOMPARE(SlideResolver::resolve(referenceSlides().at(0), style).value("themeTexts").toList().size(), 1);
    }

    void aPersonalThemeGetsABackgroundImageOverItsGradient()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        StudioController studio(&library, &document, &live);
        QFile png(dir.filePath("fond.png"));
        QVERIFY(png.open(QIODevice::WriteOnly));
        png.write(QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="));
        png.close();
        MediaAsset image;
        image.name = "Photo";
        image.kind = "image";
        image.path = dir.filePath("fond.png");
        QVERIFY(library.saveMedia(image));
        MediaAsset sound;
        sound.name = "Son";
        sound.kind = "audio";
        sound.path = dir.filePath("fond.png");
        QVERIFY(library.saveMedia(sound));

        // Un thème fourni ne se modifie pas.
        QVERIFY(!studio.setThemeBackgroundImage(themes::kNight, image.id));
        const QString theme = studio.duplicateTheme(themes::kNight, "Thème photo");
        QVERIFY(!theme.isEmpty());
        QVERIFY(!studio.setThemeBackgroundImage(theme, "inconnu"));
        QVERIFY(!studio.setThemeBackgroundImage(theme, sound.id));                  // pas une image
        QVERIFY(!studio.setThemeBackgroundImageOption(theme, "fit", "contain"));   // pas encore d'image
        QVERIFY(studio.setThemeBackgroundImage(theme, image.id));
        QVERIFY(studio.setThemeBackgroundImageOption(theme, "fit", "contain"));
        QVERIFY(studio.setThemeBackgroundImageOption(theme, "opacity", 0.0));      // ramené à 0,05
        QVERIFY(!studio.setThemeBackgroundImageOption(theme, "fit", "mosaïque"));
        QVariantMap details = studio.themeDetails(theme);
        const QVariantMap backgroundImage = details.value("backgroundImage").toMap();
        QCOMPARE(backgroundImage.value("mediaId").toString(), image.id);
        QCOMPARE(backgroundImage.value("fit").toString(), QString("contain"));
        QCOMPARE(backgroundImage.value("opacity").toDouble(), 0.05);
        QVERIFY(!backgroundImage.value("missing").toBool());
        // Le dégradé du thème reste, sous l'image ; l'image passe sous les autres calques.
        QJsonObject style = library.theme(theme).style;
        QCOMPARE(style.value("background").toObject().value("type").toString(), QString("gradient"));
        style.insert("layers", QJsonArray { style.value("layers").toArray().at(0),
                                            QJsonObject { { "id", "cadre" }, { "type", "shape" } } });
        Theme saved = library.theme(theme);
        saved.style = style;
        QVERIFY(library.saveTheme(saved));
        QVERIFY(studio.setThemeBackgroundImage(theme, image.id));                   // remplacer garde l'ordre et les réglages
        QJsonArray layers = library.theme(theme).style.value("layers").toArray();
        QCOMPARE(layers.size(), 2);
        QCOMPARE(layers.at(0).toObject().value("id").toString(), QString("fond"));
        QCOMPARE(layers.at(0).toObject().value("fit").toString(), QString("contain"));
        const QVariantMap resolved = SlideResolver::resolve(referenceSlides().at(0), library.theme(theme).style,
                                                            [&](const QString &id) { return library.mediaAsset(id); });
        QCOMPARE(resolved.value("background").toMap().value("kind").toString(), QString("gradient"));
        QCOMPARE(resolved.value("themeLayers").toList().at(0).toMap().value("fit").toString(), QString("contain"));
        // Retirer l'image laisse le cadre.
        QVERIFY(studio.setThemeBackgroundImage(theme, QString()));
        layers = library.theme(theme).style.value("layers").toArray();
        QCOMPARE(layers.size(), 1);
        QVERIFY(!studio.themeDetails(theme).contains("backgroundImage"));
        // Le choix ne propose que des images.
        const QVariantList choices = studio.imageChoices();
        QCOMPARE(choices.size(), 1);
        QCOMPARE(choices.at(0).toMap().value("mediaId").toString(), image.id);
    }

    void framesAreAddedSetStackedAndRemovedOnAPersonalThemeOnly()
    {
        QTemporaryDir dir;
        Library library;
        QVERIFY(library.open(dir.filePath("bibliotheque")));
        ServiceDocument document(&library);
        LiveSession live(&document, &library);
        StudioController studio(&library, &document, &live);
        QVERIFY(studio.addThemeShape(themes::kNight).isEmpty());                  // thème fourni : refusé
        const QString theme = studio.duplicateTheme(themes::kNight, "Thème à cadres");
        const QString first = studio.addThemeShape(theme);
        const QString second = studio.addThemeShape(theme);
        QVERIFY(!first.isEmpty() && !second.isEmpty() && first != second);
        // Réglages ramenés dans leurs bornes, couleurs vérifiées.
        QVERIFY(studio.setThemeShapeValue(theme, first, "x", -2));
        QVERIFY(studio.setThemeShapeValue(theme, first, "w", 3));
        QVERIFY(studio.setThemeShapeValue(theme, first, "color", "#F2A31B"));
        QVERIFY(!studio.setThemeShapeValue(theme, first, "color", "orange"));
        QVERIFY(studio.setThemeShapeValue(theme, first, "borderWidth", 90));
        QVERIFY(studio.setThemeShapeValue(theme, first, "overText", true));
        QVERIFY(studio.setThemeShapeValue(theme, first, "layout", "scripture"));
        QVERIFY(!studio.setThemeShapeValue(theme, first, "layout", "inconnue"));
        QVERIFY(!studio.setThemeShapeValue(theme, first, "épaisseur", 2));
        QVERIFY(!studio.setThemeShapeValue(theme, "absent", "x", 0.1));
        QVariantList shapes = studio.themeDetails(theme).value("shapes").toList();
        QCOMPARE(shapes.size(), 2);
        QVariantMap one = shapes.at(0).toMap();
        QCOMPARE(one.value("id").toString(), first);
        QCOMPARE(one.value("number").toInt(), 1);
        QCOMPARE(one.value("x").toDouble(), 0.0);
        QCOMPARE(one.value("w").toDouble(), 1.0);
        QCOMPARE(one.value("color").toString(), QString("#f2a31b"));
        QCOMPARE(one.value("borderWidth").toDouble(), 40.0);
        QVERIFY(one.value("overText").toBool());
        QCOMPARE(one.value("layout").toString(), QString("scripture"));
        QVERIFY(studio.setThemeShapeValue(theme, first, "layout", ""));
        QVERIFY(studio.themeDetails(theme).value("shapes").toList().at(0).toMap().value("layout").toString().isEmpty());

        // Ordre : le premier monte au-dessus du second ; jamais sous l'image de fond.
        QVERIFY(!studio.moveThemeShape(theme, first, -1));                         // déjà tout en bas
        QVERIFY(studio.moveThemeShape(theme, first, +1));
        shapes = studio.themeDetails(theme).value("shapes").toList();
        QCOMPARE(shapes.at(0).toMap().value("id").toString(), second);
        QVERIFY(!studio.moveThemeShape(theme, first, +1));                         // déjà tout en haut
        Theme withImage = library.theme(theme);
        QJsonArray layers = withImage.style.value("layers").toArray();
        layers.prepend(QJsonObject { { "id", "fond" }, { "type", "image" }, { "mediaId", "x" } });
        withImage.style.insert("layers", layers);
        QVERIFY(library.saveTheme(withImage));
        QVERIFY(!studio.moveThemeShape(theme, second, -1));                        // l'image de fond reste dessous
        // Rendu : l'ordre d'empilement est celui de la liste.
        const QVariantList resolved = SlideResolver::resolve(referenceSlides().at(2), library.theme(theme).style).value("themeLayers").toList();
        QCOMPARE(resolved.at(1).toMap().value("id").toString(), second);
        QCOMPARE(resolved.at(2).toMap().value("id").toString(), first);
        // Retrait.
        QVERIFY(studio.removeThemeShape(theme, second));
        QVERIFY(!studio.removeThemeShape(theme, second));
        QCOMPARE(studio.themeDetails(theme).value("shapes").toList().size(), 1);
    }
};

QTEST_MAIN(ThemeLayoutTest)
#include "tst_theme_layout.moc"
