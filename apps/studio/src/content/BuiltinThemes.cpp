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

    return list;
}

} // namespace lyne
