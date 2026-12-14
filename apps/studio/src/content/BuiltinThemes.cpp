#include "content/BuiltinThemes.h"

#include <QCoreApplication>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Themes", text);
}

QJsonObject textStyle(int size, int weight, const QString &color, const QString &align = QStringLiteral("center"),
                      double lineHeight = 1.2)
{
    return {
        { QStringLiteral("font"), QString() },
        { QStringLiteral("size"), size },
        { QStringLiteral("weight"), weight },
        { QStringLiteral("color"), color },
        { QStringLiteral("align"), align },
        { QStringLiteral("lineHeight"), lineHeight },
    };
}

QJsonObject gradient(const QString &from, const QString &to)
{
    return { { QStringLiteral("type"), QStringLiteral("gradient") }, { QStringLiteral("from"), from }, { QStringLiteral("to"), to } };
}

QJsonObject gradient(const QString &from, const QString &to, bool horizontal)
{
    QJsonObject background = gradient(from, to);
    // Même écriture que l'inspecteur et l'import PowerPoint : « direction ».
    background.insert(QStringLiteral("direction"), horizontal ? QStringLiteral("horizontal") : QStringLiteral("vertical"));
    return background;
}

QJsonObject solid(const QString &color)
{
    return { { QStringLiteral("type"), QStringLiteral("color") }, { QStringLiteral("color"), color } };
}

Theme make(const QString &id, const QString &name, const QJsonObject &style)
{
    Theme theme;
    theme.id = id;
    theme.name = name;
    theme.style = style;
    theme.builtin = true;
    return theme;
}

} // namespace

QJsonObject fallbackThemeStyle()
{
    return {
        { QStringLiteral("background"), gradient(QStringLiteral("#0f2742"), QStringLiteral("#07101c")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(112, 700, QStringLiteral("#ffffff")) },
            { QStringLiteral("body"), textStyle(78, 600, QStringLiteral("#ffffff")) },
            { QStringLiteral("caption"), textStyle(40, 500, QStringLiteral("#b9c6d8")) },
        } },
        { QStringLiteral("shadow"), true },
    };
}

QList<Theme> builtinThemes()
{
    QList<Theme> list;

    // Nuit — paroles et versets, texte clair sur dégradé bleu profond.
    list << make(themes::kNight, tr("Nuit"), fallbackThemeStyle());

    // Clair — salle lumineuse, texte sombre sur fond clair.
    list << make(themes::kLight, tr("Clair"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#f6f3ec"), QStringLiteral("#e3dccd")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(112, 700, QStringLiteral("#1b2430")) },
            { QStringLiteral("body"), textStyle(78, 600, QStringLiteral("#1b2430")) },
            { QStringLiteral("caption"), textStyle(40, 500, QStringLiteral("#5a6675")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    // Bandeau — tiers inférieur, pour incruster un nom ou un verset sur une image.
    list << make(themes::kLowerThird, tr("Bandeau"), {
        { QStringLiteral("background"), solid(QStringLiteral("#000000")) },
        { QStringLiteral("band"), QJsonObject {
            { QStringLiteral("y"), 0.74 },
            { QStringLiteral("height"), 0.2 },
            { QStringLiteral("color"), QStringLiteral("#12233a") },
            { QStringLiteral("opacity"), 0.92 },
        } },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(64, 700, QStringLiteral("#ffffff"), QStringLiteral("left")) },
            { QStringLiteral("body"), textStyle(52, 600, QStringLiteral("#ffffff"), QStringLiteral("left"), 1.15) },
            { QStringLiteral("caption"), textStyle(34, 500, QStringLiteral("#f2a31b"), QStringLiteral("left")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    // Annonce — titre fort, accent chaud.
    list << make(themes::kAnnouncement, tr("Annonce"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#3a1d0f"), QStringLiteral("#120a06")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(124, 800, QStringLiteral("#ffd9a0")) },
            { QStringLiteral("body"), textStyle(66, 500, QStringLiteral("#fff4e3"), QStringLiteral("center"), 1.25) },
            { QStringLiteral("caption"), textStyle(40, 500, QStringLiteral("#d9b98c")) },
        } },
        { QStringLiteral("shadow"), true },
    });

    // Compte à rebours — chiffres très grands, fond sobre.
    list << make(themes::kCountdown, tr("Compte à rebours"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#101418"), QStringLiteral("#000000")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(300, 700, QStringLiteral("#ffffff")) },
            { QStringLiteral("body"), textStyle(64, 500, QStringLiteral("#c9d2de")) },
            { QStringLiteral("caption"), textStyle(40, 500, QStringLiteral("#8d99a8")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    // --- Thèmes modernes ---------------------------------------------------------------------------------
    // Aurore — dégradé violet vers prune, texte blanc, légende rosée : chants de louange.
    list << make(themes::kAurora, tr("Aurore"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#3b1c6e"), QStringLiteral("#7a2550"), true) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(116, 800, QStringLiteral("#ffffff")) },
            { QStringLiteral("body"), textStyle(76, 600, QStringLiteral("#ffffff"), QStringLiteral("center"), 1.25) },
            { QStringLiteral("caption"), textStyle(38, 500, QStringLiteral("#f7c6dc")) },
        } },
        { QStringLiteral("shadow"), true },
    });

    // Océan — bleu profond vers sarcelle, calme et lisible.
    list << make(themes::kOcean, tr("Océan"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#0b3a4a"), QStringLiteral("#05141f")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(112, 700, QStringLiteral("#e8fbff")) },
            { QStringLiteral("body"), textStyle(76, 600, QStringLiteral("#ffffff"), QStringLiteral("center"), 1.25) },
            { QStringLiteral("caption"), textStyle(38, 500, QStringLiteral("#7fd6e6")) },
        } },
        { QStringLiteral("shadow"), true },
    });

    // Ardoise — gris anthracite, sobre, accent ambre : prédication, versets.
    list << make(themes::kSlate, tr("Ardoise"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#2a2f37"), QStringLiteral("#14171c")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(108, 700, QStringLiteral("#f4f5f7"), QStringLiteral("left")) },
            { QStringLiteral("body"), textStyle(70, 500, QStringLiteral("#eef0f3"), QStringLiteral("left"), 1.3) },
            { QStringLiteral("caption"), textStyle(38, 600, QStringLiteral("#f2a31b"), QStringLiteral("left")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    // Papier — fond crème, encre sombre : salles très éclairées.
    list << make(themes::kPaper, tr("Papier"), {
        { QStringLiteral("background"), gradient(QStringLiteral("#fbf8f1"), QStringLiteral("#efe7d6")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(108, 700, QStringLiteral("#2b2118")) },
            { QStringLiteral("body"), textStyle(74, 500, QStringLiteral("#2b2118"), QStringLiteral("center"), 1.3) },
            { QStringLiteral("caption"), textStyle(38, 600, QStringLiteral("#9a5b2e")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    // Sous-titres — paroles en bas de l'image, sur un bandeau discret : par-dessus une vidéo ou une caméra.
    list << make(themes::kSubtitles, tr("Sous-titres"), {
        { QStringLiteral("background"), solid(QStringLiteral("#000000")) },
        { QStringLiteral("band"), QJsonObject {
            { QStringLiteral("y"), 0.76 },
            { QStringLiteral("height"), 0.2 },
            { QStringLiteral("color"), QStringLiteral("#000000") },
            { QStringLiteral("opacity"), 0.55 },
        } },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(60, 700, QStringLiteral("#ffffff")) },
            { QStringLiteral("body"), textStyle(54, 600, QStringLiteral("#ffffff"), QStringLiteral("center"), 1.15) },
            { QStringLiteral("caption"), textStyle(32, 500, QStringLiteral("#d6dbe3")) },
        } },
        { QStringLiteral("shadow"), true },
    });

    // Contraste — noir pur, texte très grand et très lisible : malvoyants, grandes salles.
    list << make(themes::kContrast, tr("Contraste fort"), {
        { QStringLiteral("background"), solid(QStringLiteral("#000000")) },
        { QStringLiteral("text"), QJsonObject {
            { QStringLiteral("title"), textStyle(124, 800, QStringLiteral("#ffe45c")) },
            { QStringLiteral("body"), textStyle(88, 700, QStringLiteral("#ffffff"), QStringLiteral("center"), 1.2) },
            { QStringLiteral("caption"), textStyle(44, 600, QStringLiteral("#ffe45c")) },
        } },
        { QStringLiteral("shadow"), false },
    });

    return list;
}

} // namespace lyne
