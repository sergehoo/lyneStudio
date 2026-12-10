#pragma once

#include "data/Model.h"

namespace lyne {

// Import d'un chant depuis du texte brut (format décrit dans
// docs/formats/chant-texte.md) :
//
//   Titre: Nom du chant            ← en-têtes facultatifs : Titre, Auteur,
//   Auteur: Prénom Nom               Copyright, Source, Licence
//
//   Couplet 1                      ← intitulé de section (facultatif)
//   première ligne
//   deuxième ligne
//
//   Refrain
//   …
//
//   Refrain                        ← intitulé seul : reprise de la section
//
// Les blocs sont séparés par une ligne vide. Un bloc sans intitulé devient
// un couplet numéroté. L'ordre de présentation suit l'ordre du texte.
struct SongParseResult {
    Song song;
    QStringList warnings;  // remarques pour l'opérateur (reprise introuvable, chant vide…)
};

SongParseResult parseSongText(const QString &text, const QString &fallbackTitle = {});

// Texte éditable d'un chant, relisible par parseSongText.
QString songToText(const Song &song);

QString songSectionKindLabel(const QString &kind);

} // namespace lyne
