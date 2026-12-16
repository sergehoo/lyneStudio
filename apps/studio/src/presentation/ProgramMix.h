#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace lyne {

// Le programme vu comme des canaux superposés, du bas vers le haut : le fond, le contenu (texte de la diapositive),
// l'habillage (annonces), la sécurité, le noir. Chaque canal s'affiche et s'efface seul ; aucun ne change le
// déroulé ni la position. Les canaux à venir (fond épinglé, incrustations, bande défilante) s'ajouteront ici ;
// le format JSON garde ce qu'il ne connaît pas encore, pour qu'une version plus récente ne perde rien.
struct ProgramMix {
    struct Background {
        // « slide » : le fond de chaque diapositive ; « pinned » : un média épinglé, qui reste en place quand les
        // diapositives changent (seul leur texte change par-dessus).
        QString mode = QStringLiteral("slide");
        QString mediaId;                           // média épinglé (mode « pinned »)
        QString cameraId;                          // caméra en base : elle remplace la diapositive (texte masqué)
        bool cleared = false;                      // « Effacer média » : média retiré et arrêté
        bool isPinned() const { return mode == QLatin1String("pinned") && !mediaId.isEmpty(); }
    };
    struct Content {
        bool cleared = false;                      // « Effacer texte » : le fond reste
    };
    struct Overlay {
        bool announcements = false;                // annonces en boucle par-dessus le programme
    };
    // Incrustation (PiP) : une image ou une vidéo de la bibliothèque dans un cadre (fraction de l'image), au-dessus du
    // fond de la base et sous tout texte.
    struct Pip {
        bool shown = false;
        QString mediaId;
        QString cameraId;                          // une caméra au lieu d'un média
        double x = 0.64;
        double y = 0.06;
        double w = 0.3;
        double h = 0.3;
        // Son d'une vidéo incrustée : coupé par défaut (deux sons à la fois, larsen) ; activé, il part avec l'image quand
        // elle est à l'antenne, jamais depuis PREVIEW ni en répétition. Réglage du canal : il reste d'un média à l'autre.
        bool audio = false;
        double volume = 1.0;
    };
    // Bandeau : une diapositive du déroulé (verset, texte) dessinée en bas de l'image, fond transparent, par-dessus la
    // base, sans la remplacer.
    struct Band {
        bool shown = false;
        QString itemId;
        int slide = 0;
    };
    // Bande défilante : des messages en continu, au-dessus du contenu, indépendants des diapositives.
    struct Ticker {
        bool shown = false;
        QStringList messages;
        double speed = 120;                        // pixels de la scène (1920) par seconde
        QString position = QStringLiteral("bottom"); // « bottom » ou « top »
        int size = 44;                             // taille du texte, pixels de la scène
        QString color = QStringLiteral("#ffffff");
        QString background = QStringLiteral("#000000");
        double backgroundOpacity = 0.65;
        // État de la course (non enregistré) : départ sur l'horloge commune, liste précédente et distance du changement.
        qint64 startedAtMs = 0;
        QStringList previousMessages;
        double switchAt = -1;
    };

    Background background;
    Content content;
    Overlay overlay;
    Band band;
    Pip pip;
    Ticker ticker;
    bool safety = false;
    bool black = false;
    QJsonObject unknown;                           // champs d'une version plus récente, rendus tels quels

    bool operator==(const ProgramMix &other) const;
    QJsonObject toJson() const;
    static ProgramMix fromJson(const QJsonObject &json);
};

namespace Mix {

// Les canaux, du bas vers le haut, tels que l'interface, la télécommande et l'API les nomment.
QStringList channels();
bool isChannel(const QString &channel);
bool isShown(const ProgramMix &mix, const QString &channel);
// Affiche ou efface un canal ; les autres ne bougent pas. Un nom inconnu ne change rien.
ProgramMix withChannel(ProgramMix mix, const QString &channel, bool shown);
// « Effacer tout » : plus de texte, de média ni d'annonces ; noir et sécurité levés. Un fond épinglé le reste
// (effacé, il revient avec « Média »).
ProgramMix clearedAll(ProgramMix mix);
// Épingle un média en fond (il s'affiche) ; détacher rend à chaque diapositive son propre fond.
ProgramMix pinned(ProgramMix mix, const QString &mediaId);
// Le cadre d'une incrustation ramené dans l'image, d'une taille lisible.
ProgramMix::Pip withPipRect(ProgramMix::Pip pip, double x, double y, double w, double h);
ProgramMix unpinned(ProgramMix mix);

// Ce que les gestes du direct rendent : une autre diapositive réaffiche le texte ; un nouvel envoi au programme
// réaffiche le média de la diapositive (pas un fond épinglé que l'opérateur a effacé) ; un autre service repart
// de zéro.
enum class Event { SlideChanged, ProgramApplied, ServiceOpened };
ProgramMix after(ProgramMix mix, Event event);

// Les canaux qui ne sont pas dans leur état ordinaire, en clair (journal, reprise) : « noir, texte effacé ».
QStringList summary(const ProgramMix &mix);

} // namespace Mix

} // namespace lyne
