#pragma once

#include <QList>

namespace lyne::Ticker {

// Un message de la bande défilante, à l'écran : son numéro dans le défilé (stable tant qu'il est visible),
// son rang dans sa liste, sa liste (−1 : la précédente, 0 : l'actuelle), sa position et sa largeur.
struct Piece {
    int seq = 0;
    int index = 0;
    int epoch = 0;
    double x = 0;
    double width = 0;
};

// Les messages forment un train qui entre par la droite de l'écran (largeur `screenWidth`) et sort par la
// gauche, séparés par `gap`. `distance` : le chemin parcouru depuis le départ (pixels de la scène). Tout se
// déduit de `distance` seule : chaque sortie qui la connaît dessine les mêmes positions, et rien ne saute quand
// une diapositive change.
//
// Une nouvelle liste ne coupe pas le passage en cours : `previousWidths` (l'ancienne liste) et `switchAt` (la
// distance au moment du changement) font finir l'ancien train ; le nouveau part à la fin de ce passage, juste
// derrière le dernier message de l'ancien.
QList<Piece> pieces(double distance, double screenWidth, double gap, const QList<double> &widths,
                    const QList<double> &previousWidths = {}, double switchAt = -1);

// Où part le nouveau train : la fin du passage de l'ancien qui était en cours à `switchAt`.
double switchOrigin(double switchAt, const QList<double> &previousWidths, double gap);

} // namespace lyne::Ticker
