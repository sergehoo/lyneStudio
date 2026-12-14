#include "presentation/SlideResolver.h"

#include "content/BuiltinThemes.h"
#include "content/RichText.h"
#include "content/Sequence.h"

#include <QDate>
#include <QLocale>
#include <QRectF>
#include <QUrl>

namespace lyne::SlideResolver {

namespace {

struct Placement {
    QRectF rect;
    QString valign;
};

QJsonObject roleStyle(const QJsonObject &themeStyle, const QString &role)
{
    const QJsonObject fallback = fallbackThemeStyle().value(QStringLiteral("text")).toObject();
    const QJsonObject themed = themeStyle.value(QStringLiteral("text")).toObject();
    QJsonObject style = fallback.value(role).toObject();
    if (style.isEmpty())
        style = fallback.value(QStringLiteral("body")).toObject();
    const QJsonObject override = themed.value(role).toObject();
    for (auto it = override.constBegin(); it != override.constEnd(); ++it)
        style.insert(it.key(), it.value());
    return style;
}

// Emplacement d'un objet sans géométrie, selon la mise en page et le thème.
Placement autoPlacement(const QString &layout, const QString &role, const QJsonObject &band, int roleCount)
{
    if (!band.isEmpty()) {
        // Thème à bandeau : tout le texte loge dans le bandeau.
        const double y = band.value(QStringLiteral("y")).toDouble(0.74);
        const double h = band.value(QStringLiteral("height")).toDouble(0.2);
        const double pad = 0.012;
        if (role == QLatin1String("caption"))
            return { QRectF(0.05, y + h - 0.055, 0.90, 0.045), QStringLiteral("bottom") };
        if (role == QLatin1String("title"))
            return { QRectF(0.05, y + pad, 0.90, roleCount > 1 ? h * 0.42 : h - 2 * pad), QStringLiteral("center") };
        if (roleCount > 1)
            return { QRectF(0.05, y + h * 0.42, 0.90, h * 0.36), QStringLiteral("center") };
        return { QRectF(0.05, y + pad, 0.90, h - 0.07), QStringLiteral("center") };
    }

    if (layout == QLatin1String("announcement")) {
        if (role == QLatin1String("title"))
            return { QRectF(0.08, 0.12, 0.84, 0.32), QStringLiteral("bottom") };
        if (role == QLatin1String("caption"))
            return { QRectF(0.08, 0.88, 0.84, 0.07), QStringLiteral("center") };
        return { QRectF(0.10, 0.49, 0.80, 0.38), QStringLiteral("top") };
    }
    if (layout == QLatin1String("countdown")) {
        if (role == QLatin1String("title"))
            return { QRectF(0.05, 0.20, 0.90, 0.46), QStringLiteral("center") };
        return { QRectF(0.08, 0.70, 0.84, 0.16), QStringLiteral("top") };
    }
    if (layout == QLatin1String("scripture")) {
        if (role == QLatin1String("caption"))
            return { QRectF(0.08, 0.82, 0.84, 0.09), QStringLiteral("center") };
        if (role == QLatin1String("title"))
            return { QRectF(0.08, 0.07, 0.84, 0.14), QStringLiteral("center") };
        return { QRectF(0.08, 0.10, 0.84, 0.70), QStringLiteral("center") };
    }

    // Paroles et cas général.
    if (role == QLatin1String("caption"))
        return { QRectF(0.08, 0.89, 0.84, 0.06), QStringLiteral("center") };
    if (role == QLatin1String("title"))
        return { QRectF(0.08, 0.08, 0.84, 0.20), QStringLiteral("center") };
    return { QRectF(0.08, 0.10, 0.84, 0.77), QStringLiteral("center") };
}

// --- Mise en page propre au thème : zones de texte, calques, zones libres ---------------------------------------
// Tout est en fractions de la scène (1920 × 1080). Une valeur hors bornes est ramenée dans la scène.

QRectF clampedRect(const QJsonObject &box, const QRectF &fallback)
{
    const double x = qBound(0.0, box.value(QStringLiteral("x")).toDouble(fallback.x()), 0.99);
    const double y = qBound(0.0, box.value(QStringLiteral("y")).toDouble(fallback.y()), 0.99);
    const double w = qBound(0.01, box.value(QStringLiteral("w")).toDouble(fallback.width()), 1.0 - x);
    const double h = qBound(0.01, box.value(QStringLiteral("h")).toDouble(fallback.height()), 1.0 - y);
    return { x, y, w, h };
}

// Un élément du thème limité à certaines mises en page (« layouts ») ne paraît que sur elles.
bool shownOn(const QJsonObject &entry, const QString &layout)
{
    const QJsonArray layouts = entry.value(QStringLiteral("layouts")).toArray();
    return layouts.isEmpty() || layouts.contains(layout);
}

// La zone que le thème donne à un rôle dans une mise en page : d'abord celle de la mise en page, sinon « * ».
bool themeZone(const QJsonObject &themeStyle, const QString &layout, const QString &role, Placement *placement)
{
    const QJsonObject zones = themeStyle.value(QStringLiteral("zones")).toObject();
    QJsonObject zone = zones.value(layout).toObject().value(role).toObject();
    if (zone.isEmpty())
        zone = zones.value(QStringLiteral("*")).toObject().value(role).toObject();
    if (zone.isEmpty())
        return false;
    QRectF rect = clampedRect(zone, placement->rect);
    // Marge intérieure, en pixels de la scène de référence.
    const double padding = qBound(0.0, zone.value(QStringLiteral("padding")).toDouble(0.0), 200.0);
    if (padding > 0) {
        const double dx = qMin(padding / 1920.0, rect.width() / 2 - 0.005);
        const double dy = qMin(padding / 1080.0, rect.height() / 2 - 0.005);
        rect.adjust(dx, dy, -dx, -dy);
    }
    placement->rect = rect;
    const QString valign = zone.value(QStringLiteral("valign")).toString();
    if (valign == QLatin1String("top") || valign == QLatin1String("center") || valign == QLatin1String("bottom"))
        placement->valign = valign;
    return true;
}

QVariantList resolveThemeLayers(const QJsonObject &themeStyle, const QString &layout, bool ownBackground,
                                const MediaLookup &lookup, QStringList *missing)
{
    QVariantList layers;
    const QJsonArray entries = themeStyle.value(QStringLiteral("layers")).toArray();
    for (qsizetype i = 0; i < entries.size() && layers.size() < 24; ++i) {
        const QJsonObject entry = entries.at(i).toObject();
        const QString type = entry.value(QStringLiteral("type")).toString();
        if ((type != QLatin1String("image") && type != QLatin1String("shape")) || !shownOn(entry, layout))
            continue;
        // Une image du thème tient lieu de fond : elle s'efface devant le fond propre à une diapositive.
        if (type == QLatin1String("image") && ownBackground)
            continue;
        const QRectF rect = clampedRect(entry, QRectF(0, 0, 1, 1));
        QVariantMap layer {
            { QStringLiteral("id"), entry.value(QStringLiteral("id")).toString(QString::number(i)) },
            { QStringLiteral("type"), type },
            { QStringLiteral("x"), rect.x() }, { QStringLiteral("y"), rect.y() },
            { QStringLiteral("w"), rect.width() }, { QStringLiteral("h"), rect.height() },
            { QStringLiteral("opacity"), qBound(0.0, entry.value(QStringLiteral("opacity")).toDouble(1.0), 1.0) },
            { QStringLiteral("overText"), entry.value(QStringLiteral("overText")).toBool(false) },
        };
        if (type == QLatin1String("image")) {
            const QString mediaId = entry.value(QStringLiteral("mediaId")).toString();
            const MediaAsset asset = lookup ? lookup(mediaId) : MediaAsset();
            const bool found = !asset.id.isEmpty() && asset.exists();
            const QString fit = entry.value(QStringLiteral("fit")).toString();
            layer.insert(QStringLiteral("fit"), fit == QLatin1String("contain") || fit == QLatin1String("stretch") ? fit : QStringLiteral("cover"));
            layer.insert(QStringLiteral("mediaId"), mediaId);
            layer.insert(QStringLiteral("source"), found ? QUrl::fromLocalFile(asset.path).toString() : QString());
            layer.insert(QStringLiteral("missing"), !found);
            if (!found)
                missing->append(asset.name.isEmpty() ? mediaId : asset.name);
        } else {
            layer.insert(QStringLiteral("color"), entry.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
            layer.insert(QStringLiteral("radius"), qBound(0.0, entry.value(QStringLiteral("radius")).toDouble(0.0), 540.0));
            layer.insert(QStringLiteral("borderColor"), entry.value(QStringLiteral("borderColor")).toString(QStringLiteral("#ffffff")));
            layer.insert(QStringLiteral("borderWidth"), qBound(0.0, entry.value(QStringLiteral("borderWidth")).toDouble(0.0), 40.0));
        }
        layers.append(layer);
    }
    return layers;
}

// Zones libres du thème : un texte fixe, ou des jetons remplacés à l'affichage — {reference} (le repère de la
// diapositive : la référence d'un passage, le nom d'une section de chant…) et {date} (date du jour, en toutes lettres).
QVariantList resolveThemeTexts(const QJsonObject &themeStyle, const QString &layout, const Slide &slide)
{
    QVariantList texts;
    const QJsonArray entries = themeStyle.value(QStringLiteral("freeTexts")).toArray();
    const QString date = QLocale(QLocale::French).toString(QDate::currentDate(), QStringLiteral("d MMMM yyyy"));
    for (qsizetype i = 0; i < entries.size() && texts.size() < 12; ++i) {
        const QJsonObject entry = entries.at(i).toObject();
        if (!shownOn(entry, layout))
            continue;
        QString value = entry.value(QStringLiteral("text")).toString();
        value.replace(QStringLiteral("{reference}"), slide.label).replace(QStringLiteral("{date}"), date);
        if (value.trimmed().isEmpty())
            continue;
        const QRectF rect = clampedRect(entry, QRectF(0.05, 0.05, 0.3, 0.06));
        const QJsonObject style = entry.value(QStringLiteral("style")).toObject();
        const QString valign = style.value(QStringLiteral("valign")).toString(QStringLiteral("center"));
        texts.append(QVariantMap {
            { QStringLiteral("id"), entry.value(QStringLiteral("id")).toString(QString::number(i)) },
            { QStringLiteral("text"), value },
            { QStringLiteral("x"), rect.x() }, { QStringLiteral("y"), rect.y() },
            { QStringLiteral("w"), rect.width() }, { QStringLiteral("h"), rect.height() },
            { QStringLiteral("font"), style.value(QStringLiteral("font")).toString() },
            { QStringLiteral("size"), qBound(8, style.value(QStringLiteral("size")).toInt(36), 400) },
            { QStringLiteral("weight"), qBound(100, style.value(QStringLiteral("weight")).toInt(500), 900) },
            { QStringLiteral("color"), style.value(QStringLiteral("color")).toString(QStringLiteral("#ffffff")) },
            { QStringLiteral("align"), style.value(QStringLiteral("align")).toString(QStringLiteral("left")) },
            { QStringLiteral("valign"), valign == QLatin1String("top") || valign == QLatin1String("bottom") ? valign : QStringLiteral("center") },
            { QStringLiteral("uppercase"), style.value(QStringLiteral("uppercase")).toBool(false) },
            { QStringLiteral("letterSpacing"), qBound(0.0, style.value(QStringLiteral("letterSpacing")).toDouble(0.0), 60.0) },
            { QStringLiteral("opacity"), qBound(0.0, entry.value(QStringLiteral("opacity")).toDouble(1.0), 1.0) },
        });
    }
    return texts;
}

QVariantMap resolveBackground(const QJsonObject &slideBackground, const QJsonObject &themeStyle,
                              const MediaLookup &lookup, QStringList *missing, const QString &layout)
{
    QJsonObject source = slideBackground;
    const QString type = source.value(QStringLiteral("type")).toString(QStringLiteral("theme"));
    if (type == QLatin1String("theme")) {
        source = themeStyle.value(QStringLiteral("background")).toObject();
        if (source.isEmpty())
            source = fallbackThemeStyle().value(QStringLiteral("background")).toObject();
    }

    QVariantMap background;
    const QString kind = source.value(QStringLiteral("type")).toString();
    if (kind == QLatin1String("gradient")) {
        background.insert(QStringLiteral("kind"), QStringLiteral("gradient"));
        background.insert(QStringLiteral("from"), source.value(QStringLiteral("from")).toString(QStringLiteral("#000000")));
        background.insert(QStringLiteral("to"), source.value(QStringLiteral("to")).toString(QStringLiteral("#000000")));
        background.insert(QStringLiteral("horizontal"), source.value(QStringLiteral("direction")).toString() == QLatin1String("horizontal"));
    } else if (kind == QLatin1String("media")) {
        const QString mediaId = source.value(QStringLiteral("mediaId")).toString();
        const MediaAsset asset = lookup ? lookup(mediaId) : MediaAsset();
        const bool found = !asset.id.isEmpty() && asset.exists();
        // Un média introuvable laisse un fond noir : rien d'inattendu à l'écran.
        background.insert(QStringLiteral("kind"), asset.kind.isEmpty() ? QStringLiteral("color") : asset.kind);
        background.insert(QStringLiteral("color"), QStringLiteral("#000000"));
        background.insert(QStringLiteral("mediaId"), mediaId);
        background.insert(QStringLiteral("mediaName"), asset.name);
        background.insert(QStringLiteral("durationMs"), asset.durationMs);
        background.insert(QStringLiteral("source"), found ? QUrl::fromLocalFile(asset.path).toString() : QString());
        background.insert(QStringLiteral("missing"), !found);
        // Cadrage : un fond remplit l'écran (quitte à être rogné) ; un média présenté pour lui-même est montré en entier.
        resolveFraming(source, layout == QLatin1String("media") ? QStringLiteral("contain") : QStringLiteral("cover"), &background);
        background.insert(QStringLiteral("mediaWidth"), asset.width);
        background.insert(QStringLiteral("mediaHeight"), asset.height);
        // Lecture : point d'entrée et fin du clip, quand ils sont réglés sur le fond.
        if (source.contains(QStringLiteral("startMs")))
            background.insert(QStringLiteral("startMs"), qMax<qint64>(0, source.value(QStringLiteral("startMs")).toInteger()));
        if (isEndAction(source.value(QStringLiteral("endAction")).toString()))
            background.insert(QStringLiteral("endAction"), source.value(QStringLiteral("endAction")).toString());
        background.insert(QStringLiteral("opacity"), qBound(0.05, source.value(QStringLiteral("opacity")).toDouble(1.0), 1.0));
        // Une vidéo en fond tourne en boucle, sauf demande contraire ; le média d'un élément « média » suit son propre réglage.
        if (source.contains(QStringLiteral("loop")))
            background.insert(QStringLiteral("loop"), source.value(QStringLiteral("loop")).toBool());
        else if (layout != QLatin1String("media"))
            background.insert(QStringLiteral("loop"), true);
        if (!found)
            missing->append(asset.name.isEmpty() ? mediaId : asset.name);
    } else {
        background.insert(QStringLiteral("kind"), QStringLiteral("color"));
        background.insert(QStringLiteral("color"), source.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
    }
    // Assombrissement : un voile noir sur le fond, pour que le texte reste lisible sur une image claire.
    background.insert(QStringLiteral("dim"), qBound(0.0, source.value(QStringLiteral("dim")).toDouble(0.0), 0.95));
    return background;
}

} // namespace

QStringList motionInTypes()
{
    return { QStringLiteral("none"), QStringLiteral("fade"), QStringLiteral("rise"), QStringLiteral("slide-left"), QStringLiteral("slide-right"),
             QStringLiteral("zoom"), QStringLiteral("mask"), QStringLiteral("words"), QStringLiteral("lines") };
}

QStringList motionOutTypes()
{
    return { QStringLiteral("none"), QStringLiteral("fade"), QStringLiteral("sink"), QStringLiteral("slide-left"), QStringLiteral("slide-right"),
             QStringLiteral("zoom"), QStringLiteral("mask") };
}

QVariantMap resolveMotion(const QJsonObject &motion)
{
    QString in = motion.value(QStringLiteral("in")).toString(QStringLiteral("none"));
    if (!motionInTypes().contains(in))
        in = QStringLiteral("none");
    QString out = motion.value(QStringLiteral("out")).toString(QStringLiteral("none"));
    if (!motionOutTypes().contains(out))
        out = QStringLiteral("none");
    const int hold = qBound(0, motion.value(QStringLiteral("holdMs")).toInt(0), 600000);
    return {
        { QStringLiteral("in"), in },
        { QStringLiteral("out"), out },
        { QStringLiteral("durationMs"), qBound(100, motion.value(QStringLiteral("durationMs")).toInt(600), 4000) },
        { QStringLiteral("delayMs"), qBound(0, motion.value(QStringLiteral("delayMs")).toInt(0), 10000) },
        { QStringLiteral("holdMs"), hold },
        // Y a-t-il quelque chose à jouer ? Une tenue sans sortie ne retire rien : l'objet reste.
        { QStringLiteral("moves"), in != QLatin1String("none") || (hold > 0 && out != QLatin1String("none")) },
    };
}

QVariantMap resolveTransition(const QJsonObject &transition)
{
    const QString type = transition.value(QStringLiteral("type")).toString(QStringLiteral("cut"));
    return {
        { QStringLiteral("type"), type == QLatin1String("fade") ? type : QStringLiteral("cut") },
        { QStringLiteral("durationMs"), qBound(100, transition.value(QStringLiteral("durationMs")).toInt(400), 3000) },
    };
}

QVariantMap resolveBand(const Slide &slide, QJsonObject themeStyle, const MediaLookup &lookup)
{
    themeStyle.remove(QStringLiteral("zones"));
    themeStyle.remove(QStringLiteral("layers"));
    themeStyle.remove(QStringLiteral("freeTexts"));
    if (themeStyle.value(QStringLiteral("band")).toObject().isEmpty()) {
        themeStyle.insert(QStringLiteral("band"), QJsonObject { { QStringLiteral("y"), 0.74 }, { QStringLiteral("height"), 0.2 },
                                                                { QStringLiteral("color"), QStringLiteral("#000000") },
                                                                { QStringLiteral("opacity"), 0.8 } });
    }
    // Les objets placés à la main gardent leur place ; le bandeau range ceux qui n'en ont pas.
    Slide band = slide;
    QJsonObject content = band.content;
    QJsonArray objects;
    for (const QJsonValue &value : content.value(QStringLiteral("objects")).toArray()) {
        const QString type = value.toObject().value(QStringLiteral("type")).toString(QStringLiteral("text"));
        if (type != QLatin1String("image") && type != QLatin1String("video"))
            objects.append(value);
    }
    content.insert(QStringLiteral("objects"), objects);
    content.remove(QStringLiteral("background"));
    band.content = content;
    QVariantMap result = resolve(band, themeStyle, lookup);
    result.insert(QStringLiteral("id"), QStringLiteral("bandeau-") + slide.id);
    result.insert(QStringLiteral("background"), QVariantMap { { QStringLiteral("kind"), QStringLiteral("transparent") } });
    result.insert(QStringLiteral("themeLayers"), QVariantList {});
    result.insert(QStringLiteral("themeTexts"), QVariantList {});
    return result;
}

QVariantMap resolve(const Slide &slide, const QJsonObject &themeStyle, const MediaLookup &lookup)
{
    QStringList missing;
    QStringList plainText;

    const QJsonObject content = slide.content;
    const QString layout = content.value(QStringLiteral("layout")).toString(QStringLiteral("lyrics"));
    const QJsonObject band = themeStyle.value(QStringLiteral("band")).toObject();
    const bool themeShadow = themeStyle.value(QStringLiteral("shadow")).toBool(true);
    const QJsonArray objects = content.value(QStringLiteral("objects")).toArray();

    // Nombre d'objets texte « principaux », pour partager un bandeau.
    int mainRoles = 0;
    for (const QJsonValue &value : objects) {
        const QString role = value.toObject().value(QStringLiteral("role")).toString();
        if (role == QLatin1String("title") || role == QLatin1String("body"))
            ++mainRoles;
    }

    QVariantList resolvedObjects;
    int motionTotal = 0;   // durée de tout ce qui bouge sur la diapositive, en millisecondes
    for (const QJsonValue &value : objects) {
        const QJsonObject object = value.toObject();
        const QString type = object.value(QStringLiteral("type")).toString(QStringLiteral("text"));
        const QString role = object.value(QStringLiteral("role")).toString(QStringLiteral("body"));

        QVariantMap resolved;
        resolved.insert(QStringLiteral("id"), object.value(QStringLiteral("id")).toString());
        resolved.insert(QStringLiteral("type"), type);
        resolved.insert(QStringLiteral("role"), role);
        resolved.insert(QStringLiteral("opacity"), object.value(QStringLiteral("opacity")).toDouble(1.0));

        // Géométrie : celle de l'objet si elle est complète, sinon la zone que le thème donne à ce rôle, sinon
        // l'emplacement par défaut de la mise en page.
        Placement placement = autoPlacement(layout, role, band, mainRoles);
        if (type == QLatin1String("text") || type == QLatin1String("countdown"))
            themeZone(themeStyle, layout, role, &placement);
        const bool explicitGeometry = object.contains(QStringLiteral("x")) && object.contains(QStringLiteral("y"))
            && object.contains(QStringLiteral("w")) && object.contains(QStringLiteral("h"));
        if (explicitGeometry) {
            placement.rect = QRectF(object.value(QStringLiteral("x")).toDouble(), object.value(QStringLiteral("y")).toDouble(),
                                    object.value(QStringLiteral("w")).toDouble(), object.value(QStringLiteral("h")).toDouble());
        } else if (type == QLatin1String("image") || type == QLatin1String("video") || type == QLatin1String("shape")) {
            placement.rect = QRectF(0.25, 0.25, 0.5, 0.5);
        }
        resolved.insert(QStringLiteral("x"), placement.rect.x());
        resolved.insert(QStringLiteral("y"), placement.rect.y());
        resolved.insert(QStringLiteral("w"), placement.rect.width());
        resolved.insert(QStringLiteral("h"), placement.rect.height());
        resolved.insert(QStringLiteral("autoPlaced"), !explicitGeometry);

        // Mouvement : entrée, tenue, sortie. Sans description, l'objet est simplement là.
        const QVariantMap motion = resolveMotion(object.value(QStringLiteral("motion")).toObject());
        resolved.insert(QStringLiteral("motion"), motion);
        if (motion.value(QStringLiteral("moves")).toBool()) {
            const int duration = motion.value(QStringLiteral("durationMs")).toInt();
            const int hold = motion.value(QStringLiteral("holdMs")).toInt();
            const bool leaves = hold > 0 && motion.value(QStringLiteral("out")).toString() != QLatin1String("none");
            motionTotal = qMax(motionTotal, motion.value(QStringLiteral("delayMs")).toInt() + duration + (leaves ? hold + duration : 0));
        }

        if (type == QLatin1String("text") || type == QLatin1String("countdown")) {
            QJsonObject style = roleStyle(themeStyle, role);
            // Réglages propres à l'objet : ils priment sur le thème.
            for (const char *key : { "font", "size", "weight", "color", "align", "lineHeight" }) {
                const QLatin1String name(key);
                if (object.contains(name))
                    style.insert(name, object.value(name));
            }
            resolved.insert(QStringLiteral("font"), style.value(QStringLiteral("font")).toString());
            resolved.insert(QStringLiteral("size"), style.value(QStringLiteral("size")).toInt(72));
            resolved.insert(QStringLiteral("weight"), style.value(QStringLiteral("weight")).toInt(600));
            resolved.insert(QStringLiteral("color"), style.value(QStringLiteral("color")).toString(QStringLiteral("#ffffff")));
            resolved.insert(QStringLiteral("align"), style.value(QStringLiteral("align")).toString(QStringLiteral("center")));
            resolved.insert(QStringLiteral("lineHeight"), style.value(QStringLiteral("lineHeight")).toDouble(1.2));
            resolved.insert(QStringLiteral("valign"), object.value(QStringLiteral("valign")).toString(placement.valign));
            resolved.insert(QStringLiteral("shadow"), object.contains(QStringLiteral("shadow"))
                                                         ? object.value(QStringLiteral("shadow")).toBool()
                                                         : themeShadow);
            // Lisibilité : contour du texte, fond sombre derrière lui ; puis capitales et espacement des lettres.
            const QJsonObject outline = object.value(QStringLiteral("outline")).toObject();
            resolved.insert(QStringLiteral("outlineWidth"), qBound(0.0, outline.value(QStringLiteral("width")).toDouble(0.0), 12.0));
            resolved.insert(QStringLiteral("outlineColor"), outline.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
            const QJsonObject scrim = object.value(QStringLiteral("scrim")).toObject();
            resolved.insert(QStringLiteral("scrimOpacity"), qBound(0.0, scrim.value(QStringLiteral("opacity")).toDouble(0.0), 1.0));
            resolved.insert(QStringLiteral("scrimColor"), scrim.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
            resolved.insert(QStringLiteral("scrimPadding"), qBound(0, scrim.value(QStringLiteral("padding")).toInt(28), 160));
            resolved.insert(QStringLiteral("uppercase"), object.value(QStringLiteral("uppercase")).toBool(false));
            resolved.insert(QStringLiteral("italic"), object.value(QStringLiteral("italic")).toBool(false));
            resolved.insert(QStringLiteral("underline"), object.value(QStringLiteral("underline")).toBool(false));
            resolved.insert(QStringLiteral("letterSpacing"), qBound(0.0, object.value(QStringLiteral("letterSpacing")).toDouble(0.0), 60.0));
            if (type == QLatin1String("text")) {
                const QString text = object.value(QStringLiteral("text")).toString();
                resolved.insert(QStringLiteral("text"), text);
                // Mise en forme d'une partie du texte : des morceaux qui redonnent exactement le texte, sinon rien
                // (un texte retouché ailleurs sans ses morceaux s'affiche simplement avec le style du bloc).
                const QList<RichText::Run> runs = RichText::fromJson(object.value(QStringLiteral("runs")).toArray());
                if (!runs.isEmpty() && RichText::matches(runs, text)) {
                    const int weight = style.value(QStringLiteral("weight")).toInt(600);
                    const RichText::Block block { weight >= 700, object.value(QStringLiteral("italic")).toBool(false),
                                                  object.value(QStringLiteral("underline")).toBool(false),
                                                  style.value(QStringLiteral("color")).toString() };
                    resolved.insert(QStringLiteral("richText"), RichText::styled(runs, block));
                    resolved.insert(QStringLiteral("richOutline"), RichText::styled(runs, block, false));
                    resolved.insert(QStringLiteral("richWeight"), RichText::baseWeight(weight));
                }
                if (!text.isEmpty())
                    plainText << text;
            } else {
                resolved.insert(QStringLiteral("seconds"), object.value(QStringLiteral("seconds")).toInt());
            }
        } else if (type == QLatin1String("image")) {
            const QString mediaId = object.value(QStringLiteral("mediaId")).toString();
            const MediaAsset asset = lookup ? lookup(mediaId) : MediaAsset();
            const bool found = !asset.id.isEmpty() && asset.exists();
            resolved.insert(QStringLiteral("source"), found ? QUrl::fromLocalFile(asset.path).toString() : QString());
            resolved.insert(QStringLiteral("missing"), !found);
            resolveFraming(object, QStringLiteral("contain"), &resolved);
            resolved.insert(QStringLiteral("mediaWidth"), asset.width);
            resolved.insert(QStringLiteral("mediaHeight"), asset.height);
            if (!found)
                missing.append(asset.name.isEmpty() ? mediaId : asset.name);
        } else if (type == QLatin1String("video")) {
            // Une vidéo posée sur la diapositive : lue par le lecteur du direct, comme un fond vidéo.
            const QString mediaId = object.value(QStringLiteral("mediaId")).toString();
            const MediaAsset asset = lookup ? lookup(mediaId) : MediaAsset();
            const bool found = !asset.id.isEmpty() && asset.exists();
            resolved.insert(QStringLiteral("mediaId"), mediaId);
            resolved.insert(QStringLiteral("mediaName"), asset.name);
            resolved.insert(QStringLiteral("durationMs"), asset.durationMs);
            resolved.insert(QStringLiteral("source"), found ? QUrl::fromLocalFile(asset.path).toString() : QString());
            resolved.insert(QStringLiteral("missing"), !found);
            resolveFraming(object, QStringLiteral("contain"), &resolved);
            resolved.insert(QStringLiteral("mediaWidth"), asset.width);
            resolved.insert(QStringLiteral("mediaHeight"), asset.height);
            resolved.insert(QStringLiteral("loop"), object.value(QStringLiteral("loop")).toBool(true));
            if (!found)
                missing.append(asset.name.isEmpty() ? mediaId : asset.name);
        } else if (type == QLatin1String("shape")) {
            resolved.insert(QStringLiteral("color"), object.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
            resolved.insert(QStringLiteral("radius"), object.value(QStringLiteral("radius")).toDouble(0.0));
        }

        resolvedObjects.append(resolved);
    }

    QVariantMap bandMap;
    bandMap.insert(QStringLiteral("present"), !band.isEmpty());
    bandMap.insert(QStringLiteral("y"), band.value(QStringLiteral("y")).toDouble(0.74));
    bandMap.insert(QStringLiteral("height"), band.value(QStringLiteral("height")).toDouble(0.2));
    bandMap.insert(QStringLiteral("color"), band.value(QStringLiteral("color")).toString(QStringLiteral("#000000")));
    bandMap.insert(QStringLiteral("opacity"), band.value(QStringLiteral("opacity")).toDouble(0.8));

    QVariantMap result;
    result.insert(QStringLiteral("id"), slide.id);
    result.insert(QStringLiteral("label"), slide.label);
    result.insert(QStringLiteral("layout"), layout);
    result.insert(QStringLiteral("background"),
                  resolveBackground(content.value(QStringLiteral("background")).toObject(), themeStyle, lookup, &missing, layout));
    result.insert(QStringLiteral("band"), bandMap);
    result.insert(QStringLiteral("objects"), resolvedObjects);
    // Calques et zones libres du thème : absents d'un thème qui n'en a pas (sa description reste celle d'avant).
    const QString ownBackground = content.value(QStringLiteral("background")).toObject().value(QStringLiteral("type")).toString(QStringLiteral("theme"));
    const QVariantList themeLayers = resolveThemeLayers(themeStyle, layout, ownBackground != QLatin1String("theme"), lookup, &missing);
    if (!themeLayers.isEmpty())
        result.insert(QStringLiteral("themeLayers"), themeLayers);
    const QVariantList themeTexts = resolveThemeTexts(themeStyle, layout, slide);
    if (!themeTexts.isEmpty())
        result.insert(QStringLiteral("themeTexts"), themeTexts);
    result.insert(QStringLiteral("motionMs"), motionTotal);
    result.insert(QStringLiteral("transition"), resolveTransition(content.value(QStringLiteral("transition")).toObject()));
    result.insert(QStringLiteral("plainText"), plainText.join(QLatin1Char('\n')));
    result.insert(QStringLiteral("missingMedia"), missing);
    result.insert(QStringLiteral("empty"), false);

    // Séquence de montage : le montage lui-même, les médias qu'il emploie (lus dans la bibliothèque, absents
    // signalés), et ses couches immobiles au premier instant montré, pour les vignettes.
    if (layout == QLatin1String("sequence")) {
        const Sequence sequence = Sequence::fromJson(content.value(QStringLiteral("sequence")).toObject());
        QVariantMap media;
        QStringList texts;
        QHash<QString, SequenceMediaInfo> infos;
        qint64 firstVisible = -1;
        for (const SequenceTrack &track : sequence.tracks) {
            for (const SequenceClip &clip : track.clips) {
                if (clip.isTextual() && !clip.text.isEmpty())
                    texts << clip.text;
                if (track.kind != QLatin1String("audio") && clip.kind != QLatin1String("audio"))
                    firstVisible = firstVisible < 0 ? clip.start : qMin(firstVisible, clip.start);
                if (!clip.isMedia() || infos.contains(clip.mediaId))
                    continue;
                const MediaAsset asset = lookup ? lookup(clip.mediaId) : MediaAsset();
                const bool found = !asset.id.isEmpty() && asset.exists();
                const SequenceMediaInfo info { asset.kind, asset.name, found ? QUrl::fromLocalFile(asset.path).toString() : QString(),
                                               asset.durationMs, !found };
                infos.insert(clip.mediaId, info);
                media.insert(clip.mediaId, QVariantMap {
                    { QStringLiteral("kind"), info.kind }, { QStringLiteral("name"), info.name }, { QStringLiteral("source"), info.source },
                    { QStringLiteral("durationMs"), info.durationMs }, { QStringLiteral("missing"), info.missing },
                });
                if (!found)
                    missing.append(asset.name.isEmpty() ? clip.mediaId : asset.name);
            }
        }
        result.insert(QStringLiteral("sequence"), sequence.toJson().toVariantMap());
        result.insert(QStringLiteral("sequenceMedia"), media);
        result.insert(QStringLiteral("durationMs"), sequence.duration());
        result.insert(QStringLiteral("posterLayers"),
                      SequenceOps::layersAt(sequence, qMax<qint64>(0, firstVisible) + 1, [&infos](const QString &id) { return infos.value(id); }));
        result.insert(QStringLiteral("plainText"), texts.join(QLatin1Char('\n')));
        result.insert(QStringLiteral("missingMedia"), missing);
    }
    return result;
}

QVariantMap empty()
{
    QVariantMap bandMap;
    bandMap.insert(QStringLiteral("present"), false);

    QVariantMap background;
    background.insert(QStringLiteral("kind"), QStringLiteral("color"));
    background.insert(QStringLiteral("color"), QStringLiteral("#000000"));

    QVariantMap result;
    result.insert(QStringLiteral("id"), QString());
    result.insert(QStringLiteral("label"), QString());
    result.insert(QStringLiteral("layout"), QStringLiteral("blank"));
    result.insert(QStringLiteral("background"), background);
    result.insert(QStringLiteral("band"), bandMap);
    result.insert(QStringLiteral("objects"), QVariantList());
    result.insert(QStringLiteral("plainText"), QString());
    result.insert(QStringLiteral("missingMedia"), QStringList());
    result.insert(QStringLiteral("empty"), true);
    return result;
}

QVariantMap safety(const QString &title, const QString &body, const QJsonObject &themeStyle)
{
    Slide slide;
    slide.id = QStringLiteral("safety");
    slide.label = title;
    QJsonArray objects;
    if (!title.isEmpty())
        objects.append(QJsonObject { { QStringLiteral("id"), QStringLiteral("safety-title") },
                                     { QStringLiteral("type"), QStringLiteral("text") },
                                     { QStringLiteral("role"), QStringLiteral("title") },
                                     { QStringLiteral("text"), title } });
    if (!body.isEmpty())
        objects.append(QJsonObject { { QStringLiteral("id"), QStringLiteral("safety-body") },
                                     { QStringLiteral("type"), QStringLiteral("text") },
                                     { QStringLiteral("role"), QStringLiteral("body") },
                                     { QStringLiteral("text"), body } });
    slide.content = {
        { QStringLiteral("layout"), QStringLiteral("announcement") },
        { QStringLiteral("background"), QJsonObject { { QStringLiteral("type"), QStringLiteral("theme") } } },
        { QStringLiteral("objects"), objects },
    };

    // La diapositive de sécurité n'utilise jamais de bandeau ni de média :
    // elle doit pouvoir s'afficher même si tout le reste manque.
    QJsonObject style = themeStyle;
    style.remove(QStringLiteral("band"));
    if (style.value(QStringLiteral("background")).toObject().value(QStringLiteral("type")).toString() == QLatin1String("media"))
        style.insert(QStringLiteral("background"), fallbackThemeStyle().value(QStringLiteral("background")));
    return resolve(slide, style);
}

bool isFitMode(const QString &fit)
{
    return fit == QLatin1String("contain") || fit == QLatin1String("cover") || fit == QLatin1String("stretch")
        || fit == QLatin1String("blur");
}

bool isEndAction(const QString &action)
{
    return action == QLatin1String("hold") || action == QLatin1String("black") || action == QLatin1String("next");
}

void resolveFraming(const QJsonObject &source, const QString &defaultFit, QVariantMap *resolved)
{
    const QString fit = source.value(QStringLiteral("fit")).toString();
    resolved->insert(QStringLiteral("fit"), isFitMode(fit) ? fit : defaultFit);
    resolved->insert(QStringLiteral("focusX"), qBound(0.0, source.value(QStringLiteral("focusX")).toDouble(0.5), 1.0));
    resolved->insert(QStringLiteral("focusY"), qBound(0.0, source.value(QStringLiteral("focusY")).toDouble(0.5), 1.0));
    resolved->insert(QStringLiteral("zoom"), qBound(1.0, source.value(QStringLiteral("zoom")).toDouble(1.0), 4.0));
}

QVariantMap playableMedia(const QVariantMap &resolved)
{
    const QVariantMap background = resolved.value(QStringLiteral("background")).toMap();
    const QString kind = background.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("video") || kind == QLatin1String("audio")) {
        QVariantMap media { { QStringLiteral("mediaId"), background.value(QStringLiteral("mediaId")) },
                            { QStringLiteral("missing"), background.value(QStringLiteral("missing")).toBool() } };
        for (const char *key : { "loop", "startMs", "endAction" }) {
            if (background.contains(QLatin1String(key)))
                media.insert(QLatin1String(key), background.value(QLatin1String(key)));
        }
        return media;
    }
    const QVariantList objects = resolved.value(QStringLiteral("objects")).toList();
    for (const QVariant &value : objects) {
        const QVariantMap object = value.toMap();
        if (object.value(QStringLiteral("type")).toString() == QLatin1String("video")) {
            return { { QStringLiteral("mediaId"), object.value(QStringLiteral("mediaId")) },
                     { QStringLiteral("missing"), object.value(QStringLiteral("missing")).toBool() },
                     { QStringLiteral("loop"), object.value(QStringLiteral("loop")).toBool() } };
        }
    }
    return {};
}

QString playableMediaId(const QVariantMap &resolved)
{
    const QString fromObject = playableMedia(resolved).value(QStringLiteral("mediaId")).toString();
    if (!fromObject.isEmpty())
        return fromObject;
    const QVariantMap background = resolved.value(QStringLiteral("background")).toMap();
    const QString kind = background.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("video") || kind == QLatin1String("audio"))
        return background.value(QStringLiteral("mediaId")).toString();
    return {};
}

} // namespace lyne::SlideResolver
