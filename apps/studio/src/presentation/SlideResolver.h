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

// Diapositive vide (noir) : utilisée quand rien n'est à l'antenne.
QVariantMap empty();

// Diapositive de sécurité aux couleurs du thème donné.
QVariantMap safety(const QString &title, const QString &body, const QJsonObject &themeStyle);

// Identifiant du média vidéo ou audio porté par le fond, s'il y en a un.
QString playableMediaId(const QVariantMap &resolved);

} // namespace SlideResolver

} // namespace lyne
