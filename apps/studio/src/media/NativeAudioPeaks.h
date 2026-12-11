#pragma once

#include <QList>
#include <QPair>
#include <QString>

#include <optional>

namespace lyne::native {

// Niveaux crête d'un fichier son ou vidéo, par tranches d'environ 10 ms : (début en µs, niveau de 0 à 1).
// Lecture synchrone dans le fil appelant : rien ne continue en arrière-plan après le retour, même quand
// `timeoutMs` interrompt la lecture. Liste vide : pas de son lisible. std::nullopt : pas de lecteur natif
// sur ce système (l'appelant passe alors par le décodeur de Qt).
std::optional<QList<QPair<qint64, float>>> audioPeaks(const QString &path, int timeoutMs);

} // namespace lyne::native
