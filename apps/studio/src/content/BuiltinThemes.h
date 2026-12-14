#pragma once

#include "data/Model.h"

namespace lyne {

// Gabarits fournis avec Lyne Studio. Créations originales : ils ne
// contiennent aucun texte, image ou média protégé.
//
// Format du style d'un thème (tailles en pixels sur la scène de référence
// 1920 × 1080) :
//   background : { type: "gradient", from, to } | { type: "color", color } | { type: "media", mediaId }
//   text       : { title | body | caption : { font, size, weight, color, align, lineHeight } }
//   band       : { y, height, color, opacity }   — bandeau facultatif derrière le texte
//   shadow     : booléen — ombre portée sous le texte
namespace themes {
inline const QString kNight = QStringLiteral("theme.nuit");
inline const QString kLight = QStringLiteral("theme.clair");
inline const QString kLowerThird = QStringLiteral("theme.bandeau");
inline const QString kAnnouncement = QStringLiteral("theme.annonce");
inline const QString kCountdown = QStringLiteral("theme.compte-a-rebours");
// Thèmes modernes (chants, versets, annonces).
inline const QString kAurora = QStringLiteral("theme.aurore");
inline const QString kOcean = QStringLiteral("theme.ocean");
inline const QString kSlate = QStringLiteral("theme.ardoise");
inline const QString kPaper = QStringLiteral("theme.papier");
inline const QString kSubtitles = QStringLiteral("theme.sous-titres");
inline const QString kContrast = QStringLiteral("theme.contraste");
} // namespace themes

QList<Theme> builtinThemes();

// Style de repli quand un thème a disparu : le texte doit rester lisible.
QJsonObject fallbackThemeStyle();

} // namespace lyne
