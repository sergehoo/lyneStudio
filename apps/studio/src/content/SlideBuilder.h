#pragma once

#include "content/Bible.h"
#include "content/Sequence.h"
#include "data/Model.h"

#include <functional>

namespace lyne {

// Fabrique les éléments de déroulé et leurs diapositives à partir des
// contenus de la bibliothèque.
//
// Contenu d'une diapositive (voir docs/formats/diapositive.md) :
//   layout     : lyrics, scripture, announcement, media, countdown, blank
//   background : { type: "theme" } | { type: "color", color } | { type: "media", mediaId }
//   objects    : liste d'objets { type: text | image | shape | countdown, role, … }
//
// Un objet sans géométrie (x, y, w, h) est placé par le thème au moment du
// rendu : changer de thème remet donc en page sans rien régénérer.
namespace SlideBuilder {

struct Options {
    int maxLinesPerSlide = 4;      // paroles : lignes par diapositive
    int versesPerSlide = 2;        // versets par diapositive
    int maxScriptureChars = 300;   // au-delà, on coupe même avant versesPerSlide ; un verset plus long est découpé
    // Passages bibliques : ce que montre chaque diapositive.
    bool verseNumbers = true;      // numéro devant chaque verset
    bool verseLineBreaks = false;  // chaque verset commence sur une nouvelle ligne
    bool showReference = true;     // référence en légende
    bool showAbbreviation = true;  // sigle de la traduction après la référence
    QString themeId;               // thème du passage ; vide : celui du service

    // Mesure facultative (TextFit::scriptureFitter) : « ce corps tient-il sur une diapositive à la taille du
    // thème ? ». Fournie, elle remplace la limite en caractères : chaque diapositive est remplie autant que le
    // thème le permet, sans que le rendu ait à réduire le texte. Jamais enregistrée.
    std::function<bool(const QString &)> fits;

    QJsonObject toJson() const;
    static Options fromJson(const QJsonObject &object);
};

// Découpe un texte trop long pour une diapositive, de préférence après une fin de phrase, sinon après
// une virgule, sinon entre deux mots. Un texte qui tient est rendu tel quel.
QStringList splitLongText(const QString &text, int maxChars);

// Découpe un texte en morceaux qui tiennent chacun selon `fits` (le premier précédé de `firstPrefix`),
// coupés de préférence en fin de phrase, sinon après une virgule, sinon entre deux mots, et de longueurs
// voisines : pas de dernier morceau de trois mots.
QStringList splitToFit(const QString &text, const QString &firstPrefix, const std::function<bool(const QString &)> &fits);

// --- Diapositives ----------------------------------------------------------
QList<Slide> songSlides(const Song &song, const Options &options = {});
QList<Slide> scriptureSlides(const BibleTranslation &translation, const BibleReference &reference,
                             const QList<BibleVerse> &verses, const Options &options = {});
// Les versets tels qu'ils ont été trouvés, dans l'ordre : ils peuvent couvrir plusieurs chapitres.
QList<Slide> scriptureSlides(const BibleTranslation &translation, const QList<BibleVerse> &verses, const Options &options = {});
Slide announcementSlide(const QString &title, const QString &body);
Slide textSlide(const QString &body, const QString &label = {});
Slide mediaSlide(const MediaAsset &asset);
Slide countdownSlide(int seconds, const QString &caption);
Slide blankSlide();

// --- Éléments de déroulé ----------------------------------------------------
ServiceItem sectionItem(const QString &title);
ServiceItem songItem(const Song &song, const Options &options = {});
ServiceItem scriptureItem(const BibleTranslation &translation, const BibleReference &reference,
                          const QList<BibleVerse> &verses, const Options &options = {});
ServiceItem scriptureItem(const BibleTranslation &translation, const BiblePassage &passage,
                          const QList<BibleVerse> &verses, const Options &options = {});
ServiceItem announcementItem(const QString &title, const QString &body);
ServiceItem mediaItem(const MediaAsset &asset);
ServiceItem countdownItem(int seconds, const QString &caption);
ServiceItem freeItem(const QString &title);
// Une séquence de montage : une seule diapositive, dont le contenu est le montage (layout « sequence »).
ServiceItem sequenceItem(const QString &title, const Sequence &sequence = Sequence::withDefaultTracks());

// Coupe un texte en groupes de lignes équilibrés d'au plus maxLines lignes.
QList<QStringList> splitLines(const QStringList &lines, int maxLines);

QJsonObject textObject(const QString &role, const QString &text);

} // namespace SlideBuilder

} // namespace lyne
