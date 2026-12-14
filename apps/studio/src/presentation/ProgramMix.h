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
        QString mode = QStringLiteral("slide");   // « slide » : le fond de la diapositive (le seul mode aujourd'hui)
        bool cleared = false;                      // « Effacer média » : média retiré et arrêté
    };
    struct Content {
        bool cleared = false;                      // « Effacer texte » : le fond reste
    };
    struct Overlay {
        bool announcements = false;                // annonces en boucle par-dessus le programme
    };

    Background background;
    Content content;
    Overlay overlay;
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
// « Effacer tout » : plus de texte, de média ni d'annonces ; noir et sécurité levés.
ProgramMix clearedAll(ProgramMix mix);

// Ce que les gestes du direct rendent : une autre diapositive réaffiche le texte ; un nouvel envoi au programme
// réaffiche le média ; un autre service repart de zéro.
enum class Event { SlideChanged, ProgramApplied, ServiceOpened };
ProgramMix after(ProgramMix mix, Event event);

// Les canaux qui ne sont pas dans leur état ordinaire, en clair (journal, reprise) : « noir, texte effacé ».
QStringList summary(const ProgramMix &mix);

} // namespace Mix

} // namespace lyne
