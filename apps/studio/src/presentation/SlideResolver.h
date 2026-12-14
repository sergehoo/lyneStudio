#pragma once

#include "data/Model.h"

#include <QVariantMap>

#include <functional>

namespace lyne {

// Transforme une diapositive stockée en description prête à dessiner : le
// style du thème est fusionné, les objets sans géométrie sont mis en page,
// les médias sont résolus en adresses de fichiers et les médias manquants
// sont signalés. Le rendu QML (SlideView) ne fait plus qu'afficher.
//
// Résultat :
//   id, label, layout, plainText
//   background : { kind: gradient|color|image|video|audio, from, to, color, source, mediaId, mediaName, missing }
//   band       : { present, y, height, color, opacity }
//   objects    : [ { id, type, role, text, x, y, w, h, font, size, weight, color, align, valign,
//                    lineHeight, opacity, shadow, source, fit, missing, radius, seconds } ]
//   missingMedia : noms des médias introuvables (pour avertir l'opérateur)
namespace SlideResolver {

using MediaLookup = std::function<MediaAsset(const QString &mediaId)>;

QVariantMap resolve(const Slide &slide, const QJsonObject &themeStyle, const MediaLookup &lookup = {});
// La même diapositive en bandeau, par-dessus une autre base : fond transparent, tout le texte dans le bandeau du thème
// (un bandeau par défaut si le thème n'en a pas), sans les zones, calques ni textes libres du thème, sans image ni vidéo
// (un média ne passe jamais au-dessus d'un texte).
QVariantMap resolveBand(const Slide &slide, QJsonObject themeStyle, const MediaLookup &lookup = {});

// Mouvement d'un objet, ramené à ce que le rendu sait jouer : entrée (« in »), sortie (« out »),
// durée, délai et tenue en millisecondes. Un type inconnu devient « none », une durée hors bornes
// est bornée : une diapositive mal décrite s'affiche, immobile, plutôt que de surprendre.
QVariantMap resolveMotion(const QJsonObject &motion);
// Entrées et sorties connues du rendu, dans l'ordre où l'interface les propose.
QStringList motionInTypes();
QStringList motionOutTypes();
// Transition d'une diapositive à la suivante : « cut » (franche) ou « fade » (fondu enchaîné).
QVariantMap resolveTransition(const QJsonObject &transition);

// Diapositive vide (noir) : utilisée quand rien n'est à l'antenne.
QVariantMap empty();

// Diapositive de sécurité aux couleurs du thème donné.
QVariantMap safety(const QString &title, const QString &body, const QJsonObject &themeStyle);

// Identifiant du média vidéo ou audio porté par le fond, s'il y en a un.
QString playableMediaId(const QVariantMap &resolved);
// Le média que lit la diapositive — fond vidéo ou son, sinon son objet vidéo : { mediaId, missing, loop? }.
// Le direct n'a qu'un lecteur : une diapositive lit au plus un média.
QVariantMap playableMedia(const QVariantMap &resolved);
// Mise à l'échelle d'un média : contain (Ajuster), cover (Remplir), stretch (Étirer), blur (Remplir avec flou).
bool isFitMode(const QString &fit);
// Ajoute à `resolved` le cadrage d'un média : fit (ou `defaultFit`), focusX, focusY (0 à 1), zoom (1 à 4).
void resolveFraming(const QJsonObject &source, const QString &defaultFit, QVariantMap *resolved);
// Que faire à la fin d'un clip : hold (garder la dernière image), black (noir), next (passer au suivant).
bool isEndAction(const QString &action);

} // namespace SlideResolver

} // namespace lyne
