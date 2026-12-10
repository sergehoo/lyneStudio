#pragma once

#include "data/Model.h"

#include <QStringList>

namespace lyne {

class Library;

// Paquet .lyne-show : un service avec tout ce qu'il lui faut pour être
// rejoué sur un autre poste. C'est une archive ZIP sans compression (voir
// docs/formats/lyne-show.md) :
//
//   manifest.json   — format, version, service, liste des médias avec leur
//                     somme de contrôle, provenance et droits déclarés
//   service.json    — le déroulé et ses diapositives
//   themes.json     — les thèmes personnels utilisés par le service
//   media/…         — les fichiers médias référencés et présents
//
// Un paquet ne contient jamais de secret : ni mot de passe, ni clé de
// diffusion, ni jeton de télécommande. Ces données n'existent d'ailleurs
// pas dans un service.
namespace ShowPackage {

constexpr int kFormatVersion = 1;

struct ExportResult {
    bool ok = false;
    QString error;
    QStringList warnings;   // médias manquants, non inclus
    int mediaCount = 0;
    qint64 bytes = 0;
};

struct ImportResult {
    bool ok = false;
    QString error;
    QStringList warnings;
    QString serviceId;
    QString serviceName;
    int mediaAdded = 0;
    int mediaReused = 0;
    int themesAdded = 0;
};

// Identifiants des médias référencés par un service (fonds, images, éléments média).
QStringList referencedMedia(const Service &service, const QList<Theme> &themes);

ExportResult exportShow(const Library &library, const Service &service, const QString &targetPath);

// N'écrase rien : un service déjà présent est importé comme copie, un média
// ou un thème déjà présent est réutilisé tel quel.
ImportResult importShow(Library &library, const QString &sourcePath);

} // namespace ShowPackage

} // namespace lyne
