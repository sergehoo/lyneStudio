#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QVariant>

// Mise en forme d'une partie d'un texte. Un objet texte garde son texte brut (`text` : recherche, retour scène,
// essais) et, s'il a une mise en forme mixte, ses morceaux (`runs`) : à la suite, ils redonnent exactement le
// texte, et chacun ne porte que ce qui diffère du style du bloc — gras, italique, souligné, couleur.
//
//     "runs": [ { "text": "Jésus est " }, { "text": "la lumière", "bold": true, "color": "#fff2a31b" }, … ]
//
// Un attribut absent suit le bloc ; présent, il s'impose (« bold": false » dans un bloc gras : ce morceau
// n'est pas gras).
namespace lyne::RichText {

struct Run {
    QString text;
    QVariant bold;        // invalide : comme le bloc
    QVariant italic;
    QVariant underline;
    QString color;        // vide : comme le bloc ; « #RRGGBB » ou « #AARRGGBB »
    bool sameStyle(const Run &other) const;
    bool operator==(const Run &) const = default;
};

struct Block {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    QString color;
};

QList<Run> fromJson(const QJsonArray &array);
QJsonArray toJson(const QList<Run> &runs);

// Les morceaux redonnent-ils exactement ce texte ?
bool matches(const QList<Run> &runs, const QString &text);
// Fusionne les voisins de même style, retire les morceaux vides ; vide si plus rien ne diffère du bloc.
QList<Run> normalized(const QList<Run> &runs);
bool hasStyle(const Run &run);

// Pose un attribut (bold, italic, underline, color) sur [start, end[ du texte : seuls ces caractères changent.
QList<Run> apply(const QString &text, const QList<Run> &runs, int start, int end, const QString &key, const QVariant &value);
// Retire l'attribut de tous les morceaux : il suit de nouveau le bloc (mise en forme sans sélection).
QList<Run> strip(const QList<Run> &runs, const QString &key);

// Texte stylé pour le Text de QML (format StyledText : <b>, <i>, <u>, <font color>), chaque morceau avec son
// style effectif (le sien, sinon celui du bloc). Le Text qui l'affiche prend un style de base neutre (voir
// baseWeight). `colors` faux : sans couleur, pour les copies qui dessinent le contour.
QString styled(const QList<Run> &runs, const Block &block, bool colors = true);
// Graisse de base du Text qui affiche un texte stylé : celle du bloc s'il n'est pas gras (le gras vient des balises).
int baseWeight(int blockWeight);

}  // namespace lyne::RichText
