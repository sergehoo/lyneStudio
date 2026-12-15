#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace lyne {

struct ProgramMix;

// Régie à deux pistes. Une scène = un élément de base (Piste 1, un seul à la fois) + des superpositions (Piste 2),
// chacune allumée ou éteinte sans toucher aux autres ni à la base. PREVIEW et LIVE sont deux scènes ; le secours et
// le noir n'appartiennent à aucune scène : ce sont des états d'urgence du programme seul (voir Program).

// Piste 1 : l'élément de base.
struct SceneBase {
    enum class Kind { None, Slide, Media, Camera };
    Kind kind = Kind::None;
    QString itemId;          // Slide : élément du déroulé (par identifiant : déplacer le déroulé ne change pas la scène)
    int slide = 0;           // Slide : diapositive de l'élément
    QString mediaId;         // Media : vidéo ou image de la bibliothèque
    bool loop = true;        // Media
    QString deviceId;        // Camera : non certifié tant qu'aucun essai réel n'a été fait

    bool operator==(const SceneBase &other) const = default;
    bool isValid() const;    // None, ou ce qu'il faut pour le dessiner
    QJsonObject toJson() const;
    static SceneBase fromJson(const QJsonObject &json);
};

// Piste 2 : une superposition. Types connus : pip, logo (images ou vidéos), band (texte en bandeau : verset,
// sous-titre), title (titre animé), ticker (bande défilante), announcement (annonces). Un type inconnu (version plus
// récente) est gardé tel quel mais jamais dessiné ; les réglages inconnus sont gardés aussi.
struct SceneOverlay {
    QString id;              // unique dans la scène
    QString kind;
    bool on = false;
    QJsonObject params;      // réglages propres au type, bornés (voir Scenes::normalized)

    bool operator==(const SceneOverlay &other) const = default;
    QJsonObject toJson() const;
    static SceneOverlay fromJson(const QJsonObject &json);
};

struct Scene {
    SceneBase base;
    QString pinnedBackground;   // média épinglé sous les diapositives : reste quand elles changent (sans effet sous
                                // une base média ou caméra, qui remplit déjà l'image)
    bool textCleared = false;   // « Effacer texte » : le texte de la base disparaît, son fond reste
    bool mediaCleared = false;  // « Effacer média » : le fond de la base disparaît (noir), son texte reste
    QList<SceneOverlay> overlays;  // ordre de la Piste 2 : du bas vers le haut à l'intérieur d'une même classe
    QJsonObject unknown;        // champs d'une version plus récente, rendus tels quels

    bool operator==(const Scene &other) const = default;
    const SceneOverlay *overlay(const QString &id) const;
    QJsonObject toJson() const;
    static Scene fromJson(const QJsonObject &json);
};

// Le programme : la scène à l'antenne et les états d'urgence. Lit aussi l'ancien format des canaux (session.mix
// avant la régie à deux pistes) : la base n'y figurait pas (elle reste None, la session la rend depuis la position
// enregistrée).
struct Program {
    Scene scene;
    bool safety = false;
    bool black = false;
    QJsonObject unknown;

    bool operator==(const Program &other) const = default;
    QJsonObject toJson() const;
    static Program fromJson(const QJsonObject &json);
};

// Ce que la préparation change par rapport à l'antenne. PREVIEW n'est pas une copie figée : c'est l'antenne plus ces
// changements, si bien qu'une superposition basculée directement à l'antenne l'est aussi en PREVIEW tant que la
// préparation n'y touche pas.
struct SceneChanges {
    std::optional<SceneBase> base;
    QList<SceneOverlay> overlays;   // superpositions ajoutées ou réglées en préparation (allumées ou éteintes)

    bool operator==(const SceneChanges &other) const = default;
    bool isEmpty() const { return !base && overlays.isEmpty(); }
};

// Les classes de calques, du bas vers le haut. L'ordre est fixe : aucun geste ne fait passer un média au-dessus
// d'un texte. Règle de la régie : la Bible, les titres, les annonces, les sous-titres et tout texte restent au
// premier plan, au-dessus de tout média (fond, caméra, vidéo, image, PiP).
enum class LayerClass {
    BaseMedia = 1,      // fond de la base : fond de diapositive et ses images/vidéos, fond épinglé, média, caméra
    Picture = 2,        // PiP et logo
    BaseText = 3,       // texte de la base : textes, formes d'habillage, cadres du thème, compte à rebours
    OverlayText = 4,    // bandeau (verset, sous-titre), titres animés
    Ticker = 5,
    Announcements = 6,
    Safety = 7,
    Black = 8,
};

struct Layer {
    QString id;          // « base-media », « base-text », l'identifiant de la superposition, « safety », « black »
    QString kind;
    LayerClass layerClass = LayerClass::BaseMedia;

    bool operator==(const Layer &other) const = default;
};

namespace Scenes {

inline const QString kTickerId = QStringLiteral("defilant");
inline const QString kAnnouncementsId = QStringLiteral("annonces");
inline const QString kBandId = QStringLiteral("bandeau");
inline const QString kPipId = QStringLiteral("pip");

QStringList overlayKinds();
bool isText(LayerClass layerClass);
bool isMedia(LayerClass layerClass);

// Les calques dessinés, du bas vers le haut : seulement ce qui se voit (superpositions allumées, base non effacée).
QList<Layer> stack(const Scene &scene);
QList<Layer> stack(const Program &program);

// Une superposition acceptable : type connu, identifiant, et ce qu'il faut pour la dessiner. « why » dit pourquoi
// en clair sinon.
bool accepts(const SceneOverlay &overlay, QString *why = nullptr);
// Réglages ramenés dans leurs bornes (cadres dans l'image, vitesse, tailles) ; une bande sans message ne s'allume pas.
SceneOverlay normalized(SceneOverlay overlay);

// Gestes purs : chacun rend la scène changée, les autres calques ne bougent pas. Une entrée refusée ne change rien.
Scene withBase(Scene scene, const SceneBase &base);         // nouvel élément : son texte et son fond réapparaissent
Scene withOverlay(Scene scene, const SceneOverlay &overlay); // ajoute, ou règle celle du même identifiant à sa place
Scene toggled(Scene scene, const QString &id, bool on);
Scene without(Scene scene, const QString &id);              // retire la superposition de la Piste 2
// « text », « media », « base » (plus d'élément), l'identifiant d'une superposition (éteinte), « all ».
Scene cleared(Scene scene, const QString &layer);
// « Effacer tout » : texte et fond de la base effacés, superpositions éteintes ; la base et la Piste 2 restent en
// place, pour revenir d'un geste.
Scene clearedAll(Scene scene);
// … et au programme : noir et secours levés aussi.
Program clearedAll(Program program);

// La scène PREVIEW : l'antenne plus les changements préparés. Passer la préparation à l'antenne rend cette même
// scène ; les changements repartent ensuite de zéro.
Scene composed(const Scene &live, const SceneChanges &changes);
SceneChanges preparedBase(SceneChanges changes, const SceneBase &base);
SceneChanges preparedOverlay(SceneChanges changes, const SceneOverlay &overlay);

// Ce qui change entre deux scènes, pour les transitions (Cut, Fondu) et les horloges des superpositions.
struct Diff {
    bool baseChanged = false;
    bool textChanged = false;      // texte de la base effacé ou rendu
    bool mediaChanged = false;     // fond de la base effacé ou rendu, ou fond épinglé changé
    QStringList turnedOn;
    QStringList turnedOff;
    QStringList retuned;           // allumée avant et après, réglages changés

    bool operator==(const Diff &other) const = default;
    bool isEmpty() const;
};
Diff diff(const Scene &before, const Scene &after);

// L'ancien modèle des canaux vu comme une scène : fond épinglé, effacements, annonces et bande défilante.
Scene fromMix(const ProgramMix &mix, const SceneBase &base = {});

} // namespace Scenes

} // namespace lyne
