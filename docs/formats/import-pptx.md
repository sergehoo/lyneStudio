# Import des présentations PowerPoint (.pptx) — matrice de compatibilité

Lyne Studio lit les présentations PowerPoint au format **.pptx** (Office Open XML, PresentationML). Un
ancien fichier **.ppt** doit d'abord être enregistré en .pptx. Le fichier d'origine n'est **jamais
modifié** ; une copie est gardée dans la bibliothèque du poste (`<données>/presentations/`), et
l'élément du déroulé garde son nom, son empreinte SHA-256 et le rapport d'import.

**Aucune fidélité totale n'est promise.** Avant l'import, Lyne analyse le fichier et affiche, élément
par élément, ce qui sera repris, converti, à vérifier ou ignoré. Deux imports sont proposés :

- **modifiable** : chaque diapositive devient une diapositive Lyne (textes, images, formes, vidéo,
  fond, notes), retouchable dans l'éditeur ;
- **aplati** : chaque diapositive devient une image, dessinée par **LibreOffice** (s'il est installé
  sur le poste ; sinon le bouton est grisé et le dit). L'apparence est celle que dessine LibreOffice —
  proche de PowerPoint, sans être garantie identique — et le texte n'est plus modifiable. Titres,
  notes et transitions en fondu sont repris.

## Ce que devient chaque élément (import modifiable)

| Élément PowerPoint | Dans Lyne | Rapport |
| --- | --- | --- |
| Ordre des diapositives, diapositive masquée | Même ordre ; une diapositive masquée est importée et signalée | repris / converti |
| Dimensions 16:9 | Plein écran | repris |
| Dimensions 4:3, 16:10, autres | Centrées sur l'écran 16:9, le fond s'étend sur les bandes | converti |
| Titre, sous-titre, texte d'espace réservé | Objet texte modifiable, à la position héritée de la disposition ou du masque | repris |
| Zone de texte, texte d'une forme | Objet texte modifiable, marges intérieures comprises | repris |
| Taille, gras, italique, couleur (RVB ou couleur du thème), police, alignement, ancrage vertical | Repris pour tout le bloc | repris |
| Mise en forme mixte dans un même bloc (un mot en gras, une couleur par endroits) | Le bloc prend le style de son début | à vérifier |
| Puces, listes numérotées | Écrites « • » ou « 1. » dans le texte | converti |
| Réduction automatique du texte (« ajuster le texte ») | Taille réduite appliquée | converti |
| Police absente du poste | Nom gardé ; une police voisine l'affiche | à vérifier |
| Lien hypertexte | Texte repris, lien non | converti |
| Rectangle, rectangle arrondi pleins (couleur, transparence) | Forme Lyne | repris |
| Remplissage dégradé d'une forme | Couleur unie (première couleur) | à vérifier |
| Autres formes (ellipse, flèche, étoile, forme libre…) | Non reprises (leur texte l'est) | ignoré |
| Contour d'une forme, ombre, lueur, reflet | Non repris | à vérifier |
| Rotation, retournement | Objet remis droit | à vérifier |
| Groupe | Défait : chaque élément à sa place | converti |
| Image PNG, JPEG, GIF, BMP, TIFF intégrée | Objet image, à sa place et à sa taille, ajoutée aux médias | repris |
| Recadrage d'une image | Image entière dans son cadre | à vérifier |
| Image EMF/WMF (dessin vectoriel Windows), image liée hors du fichier | Non reprise | ignoré |
| Vidéo intégrée | Objet vidéo (une par diapositive), après un test de décodage réel ; illisible : retirée et signalée | repris / ignoré |
| Vidéo liée hors du fichier, seconde vidéo d'une diapositive | Non reprise | ignoré |
| Son intégré | Non repris (à importer dans les médias) | ignoré |
| Fond uni, couleur du thème | Fond couleur | repris |
| Fond dégradé linéaire à deux couleurs, vertical ou horizontal | Fond dégradé | repris |
| Autre dégradé (oblique, radial, plus de deux couleurs) | Deux couleurs, vertical ou horizontal | à vérifier |
| Fond image | Fond média, étiré comme dans PowerPoint | repris |
| Style de fond du thème (dégradé ou image du thème) | Couleur unie | à vérifier |
| Notes de l'orateur | Notes de scène (retour scène) | repris |
| Transition en fondu (ou dissolution) | Arrivée en fondu, avec sa durée | repris / converti |
| Autres transitions | Passage direct | converti |
| Animations (entrée, sortie, emphase, trajectoires) | Non reprises : tout apparaît d'emblée | ignoré |
| Tableau, graphique, SmartArt, objet OLE | Non repris — l'import aplati les garde | ignoré |
| Trait, connecteur, encre | Non repris | ignoré |
| Date, pied de page, numéro de diapositive | Non repris (propres à PowerPoint) | — |

## Vérifié, et pas vérifié

- **Vérifié** sur la présentation d'essai `samples/presentations/lyne-exemple.pptx`, fabriquée par
  `tools/make-pptx-sample.py` (contenu original, mire et vidéo synthétiques) : quatre diapositives
  couvrant les cas ci-dessus. Quick Look (macOS) l'ouvre et dessine sa première diapositive comme Lyne.
  Essais : `tst_pptx` (analyse, variantes 4:3 et abîmées, fichiers qui ne sont pas des présentations),
  `tst_pptx_import` (import modifiable, vidéo illisible, rendu des pages PDF, import aplati), parcours
  de la régie par clics.
- **Import aplati** : la chaîne est vérifiée avec un faux LibreOffice qui fournit un PDF préparé ; le
  rendu des pages PDF (CoreGraphics) est réel. **LibreOffice lui-même n'a pas été essayé** sur le poste
  de développement, où il n'est pas installé. Le rendu des pages n'est écrit que pour macOS.
- **Pas vérifié** : des présentations réelles produites par PowerPoint, Keynote ou Google Slides. Elles
  peuvent contenir des constructions que la présentation d'essai ne couvre pas ; le rapport les
  signalera comme non reconnues ou ignorées, sans les reprendre en silence.
