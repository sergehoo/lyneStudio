#pragma once

#include "content/SlideBuilder.h"

#include <QFont>
#include <QJsonObject>
#include <QSizeF>
#include <QString>
#include <QVariantMap>

#include <functional>

// Mesure d'un texte tel que SlideLayer.qml le dessine : même police, même taille, même interligne,
// retour à la ligne aux mots, dans la boîte de l'objet sur la scène de 1920 × 1080. Sert à découper un
// passage pour qu'aucune diapositive n'ait à réduire son texte (le rendu le réduirait sinon, jusqu'à
// le rendre illisible).
namespace lyne::TextFit {

struct Frame {
    QFont font;
    double lineHeight = 1.2;
    QSizeF box;          // pixels de la scène
    int size = 72;       // taille du thème, pixels de la scène
    bool valid = false;
};

// La police et la boîte d'un objet texte résolu (SlideResolver::resolve).
Frame frameOf(const QVariantMap &resolvedText);

// Hauteur du texte, en pixels de la scène ; -1 si un mot seul dépasse la largeur de la boîte.
double textHeight(const Frame &frame, const QString &text);
bool fits(const Frame &frame, const QString &text);

// Le cadre du corps d'un passage biblique pour ce thème et ces options (légende comprise).
Frame scriptureFrame(const QJsonObject &themeStyle, const SlideBuilder::Options &options);

// Prédicat pour SlideBuilder : « ce corps tient-il sur une diapositive de ce thème ? »
std::function<bool(const QString &)> scriptureFitter(const QJsonObject &themeStyle, const SlideBuilder::Options &options);

// Nombre de diapositives d'un élément dont le corps déborde à la taille du thème (le rendu le réduirait).
int overflowingSlides(const QList<Slide> &slides, const QJsonObject &themeStyle);

}  // namespace lyne::TextFit
