#pragma once

#include <QString>

namespace lyne {

// Forme de recherche d'un texte : minuscules, sans accents ni signes
// diacritiques, espaces et ponctuation réduits à une espace. « Éternel,
// Très-Haut » devient « eternel tres haut ».
QString normalizeForSearch(const QString &text);

// Échappe % et _ pour un motif SQL LIKE utilisé avec ESCAPE '\'.
QString escapeLike(const QString &text);

} // namespace lyne
