#pragma once

#include <QImage>
#include <QString>

namespace lyne::native {

// Caractéristiques d'un fichier média lues directement auprès du système.
// Qt Multimedia, avec le backend AVFoundation, ne donne ni le codec ni la
// cadence : on les demande donc à AVFoundation et VideoToolbox. Sur les
// plateformes sans implémentation dédiée, `available` reste à false et les
// champs restent vides — on affiche alors « non identifié », jamais une
// supposition.
struct MediaFileInfo {
    bool available = false;
    QString videoCodec;   // nom lisible suivi du code à quatre caractères, ex. « H.264 (avc1) »
    QString audioCodec;
    double frameRate = 0.0;
    int audioSampleRate = 0;
    int audioChannels = 0;

    // Le système sait-il décoder ce codec vidéo avec le matériel de ce poste ?
    // -1 : inconnu, 0 : non (décodage logiciel), 1 : oui.
    int hardwareDecode = -1;
};

MediaFileInfo inspectMediaFile(const QString &path);

// Une image de la vidéo, pour ses vignettes : prise un peu après le début (les
// toutes premières images sont souvent noires), réduite à `maxWidth`. Image
// nulle si le système ne sait pas en tirer une — jamais une image inventée.
// Appelable hors du fil de l'interface ; ne dépend pas de l'état de l'écran.
QImage posterFrame(const QString &path, int maxWidth);

} // namespace lyne::native
