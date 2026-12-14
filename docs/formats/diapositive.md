# Format des services et des diapositives

Un service est un document JSON enregistré dans la base locale à chaque modification, et placé tel quel dans les paquets [`.lyne-show`](lyne-show.md). Les diapositives ne figent pas leur apparence : elles décrivent un contenu, que le **thème** habille au moment de l'affichage. Changer de thème rhabille donc tout le service.

## Service

```json
{
  "schema": 1,
  "id": "…",
  "name": "Culte du 20 décembre",
  "date": "2026-12-20",
  "status": "preparation",
  "themeId": "theme.nuit",
  "notes": "",
  "items": [ … ]
}
```

`status` vaut `preparation`, `live` ou `done`.

## Élément du déroulé

```json
{
  "id": "…",
  "kind": "song",
  "title": "Chant d'exemple",
  "notes": "notes de régie",
  "themeId": "",
  "hidden": false,
  "durationSec": 0,
  "payload": { "songId": "…" },
  "slides": [ … ]
}
```

| `kind` | Contenu | `payload` |
| --- | --- | --- |
| `section` | Intertitre du déroulé, sans diapositive | — |
| `song` | Chant | `songId`, `author`, `copyright`, `rightsStatus` |
| `bible` | Passage biblique | `translationId`, `translationName`, `abbreviation`, `book`, `reference` (le passage tel qu'il a été demandé, par exemple « Jean 3:16-4:2 »), `chapter`, `verseFrom`, `verseTo` (première plage), `layout` (numéros, référence, sigle, un verset par ligne, versets par diapositive, `themeId`), `rightsStatus`, `source`, `license`, `generatedTitle` (titre donné par Lyne : un titre différent a été changé à la main), `slidesDigest` (empreinte du texte des diapositives : différente si on les a retouchées, et le passage n'est alors plus redécoupé automatiquement) |
| `announcement` | Annonce | — |
| `media` | Image, vidéo ou son | `mediaId`, `mediaKind`, `autoplay`, `loop` |
| `countdown` | Compte à rebours | `seconds` |
| `title` | Titre animé issu d'un modèle de Lyne (bandeau, sous-titre, bumper…) | `templateId`, `category` |
| `free` | Diapositives libres | — |
| `presentation` | Présentation PowerPoint importée | `source`, `sha256`, `mode` (`editable` ou `flat`), `original`, `report` ([matrice](import-pptx.md)) |
| `sequence` | Séquence de montage : une seule diapositive, de `layout` `sequence` (voir plus bas) | — |

`themeId` vide : l'élément suit le thème du service. `hidden` : l'élément reste dans le déroulé mais « Suivant » le saute.

Les diapositives d'un chant ou d'un passage sont **copiées** dans le service à l'ajout : modifier ensuite le chant dans la bibliothèque ne change pas un service déjà préparé.

## Diapositive

```json
{
  "id": "…",
  "label": "Couplet 1",
  "notes": "notes de scène",
  "content": {
    "layout": "lyrics",
    "background": { "type": "theme" },
    "objects": [
      { "id": "…", "type": "text", "role": "body", "text": "Première ligne\nDeuxième ligne" },
      { "id": "…", "type": "text", "role": "caption", "text": "Auteur · mention de droits" }
    ]
  }
}
```

- `layout` : `lyrics`, `scripture`, `announcement`, `media`, `countdown`, `title` ou `blank`. Il décide de l'emplacement par défaut des objets.
- `transition` (facultatif) : `{ "type": "fade", "durationMs": 400 }` — la diapositive arrive en fondu sur la précédente. Absent ou `cut` : changement franc. Le fondu ne s'applique pas quand l'une des deux diapositives a une vidéo en fond.
- `background` :
  - `{ "type": "theme" }` — fond du thème ;
  - `{ "type": "color", "color": "#102030" }` — couleur unie ;
  - `{ "type": "gradient", "from": "#16335c", "to": "#050a14", "direction": "vertical" }` — dégradé, de haut en bas ou de gauche à droite (`horizontal`) ;
  - `{ "type": "media", "mediaId": "…", "fit": "cover", "focusX": 0.5, "focusY": 0.5, "zoom": 1, "opacity": 1, "loop": true, "startMs": 0, "endAction": "hold" }` — image, vidéo ou son de la bibliothèque. `fit` : `contain` (Ajuster : entier — par défaut pour un élément média), `cover` (Remplir : rogné si besoin — par défaut pour un fond), `stretch` (Étirer) ou `blur` (Remplir avec flou) ; `focusX`, `focusY` (0 à 1) : la partie gardée quand le média dépasse ; `zoom` (1 à 4) ; `opacity` de 0,05 à 1 ; `loop` : une vidéo en fond tourne en boucle sauf demande contraire ; `startMs` : point d'entrée ; `endAction` : `hold` (garder la dernière image — défaut d'un fond), `black` (noir — défaut d'un élément média) ou `next` (passer au suivant).
  - `dim` (tout fond propre à la diapositive) : de 0 à 0,95, un voile noir sous le texte pour le garder lisible.

### Objets

| `type` | Champs propres |
| --- | --- |
| `text` | `role` (`title`, `body`, `caption`), `text`, `runs` (mise en forme d'une partie du texte, facultatif) |
| `countdown` | `role`, `seconds` |
| `image` | `mediaId`, `fit` (`contain` par défaut, `cover`, `stretch` ou `blur`), `focusX`, `focusY`, `zoom` |
| `video` | `mediaId`, `fit`, `focusX`, `focusY`, `zoom` (comme une image), `loop` (vrai par défaut). Une seule par diapositive, et pas à côté d'un fond vidéo ou son : le direct n'a qu'un lecteur |
| `shape` | `color`, `radius` |

Lyne Studio crée des objets `text` et `shape` (inspecteur ou scène), et des objets `image` et `video` depuis l'onglet Médias (« Poser sur la diapositive »).

Champs facultatifs communs :

- **Géométrie** `x`, `y`, `w`, `h` — fractions de la scène, de 0 à 1 (la scène de référence fait 1920 × 1080). Les quatre doivent être présents ; sinon l'objet est placé par le thème et la mise en page.
- **Style de texte** `font`, `size` (en pixels sur la scène de référence), `weight`, `italic`, `underline`, `color`, `align` (`left`, `center`, `right`, `justify`), `lineHeight`, `valign` (`top`, `center`, `bottom`), `shadow`. Une couleur s'écrit `#rrggbb`, ou `#aarrggbb` quand elle est en partie transparente (`aa` : opacité, de `00` à `ff`). Un champ présent prime sur le thème ; un champ absent le suit. « Style du thème » dans l'inspecteur retire ces champs, et la mise en forme des parties du texte.
- **Mise en forme d'une partie du texte** `runs` — le texte découpé en morceaux qui, mis bout à bout, redonnent exactement `text`. Chaque morceau ne porte que ce qui diffère du style du bloc : `bold`, `italic`, `underline` (vrai ou faux) et `color`.

  ```json
  { "type": "text", "role": "body", "text": "Jésus est la lumière du monde", "italic": true,
    "runs": [ { "text": "Jésus est " },
              { "text": "la lumière", "bold": true, "color": "#f2f2a31b" },
              { "text": " du monde" } ] }
  ```

  Des morceaux qui ne redonnent pas `text` (fichier retouché à la main) sont ignorés : le texte s'affiche avec le seul style du bloc. `text` reste toujours le texte complet, sans balises : la recherche, le retour scène et la télécommande le lisent tel quel.
- `opacity` — de 0 à 1.
- Diapositive d'un passage biblique : `verseRange` `{ "chapter": 5, "verse": 6, "toChapter": 5, "toVerse": 7 }` — les versets qu'elle porte ; l'espace Bible s'en sert pour envoyer d'un clic la diapositive d'un verset. Absent (passage d'une version antérieure), le clic sur un verset ajoute le passage refait.
- **Mouvement** `motion` — comment l'objet arrive, combien de temps il reste, comment il repart :

  ```json
  { "in": "rise", "out": "fade", "durationMs": 600, "delayMs": 150, "holdMs": 0 }
  ```

  | Champ | Valeurs |
  | --- | --- |
  | `in` | `none`, `fade` (fondu), `rise` (montée), `slide-left`, `slide-right` (glissement), `zoom`, `mask` (apparition masquée, de gauche à droite), `words` (mot à mot), `lines` (ligne à ligne) |
  | `out` | `none`, `fade`, `sink` (descente), `slide-left`, `slide-right`, `zoom`, `mask` |
  | `durationMs` | Durée de l'entrée et de la sortie, de 100 à 4000 |
  | `delayMs` | Attente avant l'entrée, de 0 à 10000 |
  | `holdMs` | Tenue : 0, l'objet reste jusqu'à la diapositive suivante ; sinon il repart après ce temps (bandeau qui s'efface de lui-même) |

  Un type inconnu vaut `none` et une durée hors bornes est bornée : une diapositive mal décrite s'affiche, immobile. Les mouvements ne se jouent que sur la sortie de l'Assemblée, le moniteur EN DIRECT et les aperçus animés ; partout ailleurs (vignettes, retour scène) l'objet est en place.
- **Lisibilité du texte** — `outline` : `{ "width": 4, "color": "#000000" }` (contour, jusqu'à 12 points sur la scène de référence) ; `scrim` : `{ "opacity": 0.6, "color": "#000000", "padding": 28 }` (aplat derrière le texte, à ses dimensions) ; `uppercase` (capitales) ; `letterSpacing` (espacement des lettres, en points).

## Séquence de montage

La diapositive d'un élément `sequence` porte le montage dans `content.sequence` (`layout` vaut `sequence`, le fond est noir) :

```json
{
  "tracks": [
    { "id": "…", "kind": "video", "name": "Vidéo", "visible": true, "muted": false, "solo": false, "locked": false,
      "clips": [
        { "id": "…", "kind": "video", "mediaId": "…", "start": 0, "duration": 4000, "in": 500,
          "x": 0, "y": 0, "w": 1, "h": 1, "fit": "contain", "opacity": 1, "scale": 1, "volume": 1,
          "fadeIn": 0, "fadeOut": 500, "loop": false,
          "keyframes": { "opacity": [[0, 0], [1000, 1]] } }
      ] },
    { "id": "…", "kind": "text", "name": "Textes", "clips": [
        { "id": "…", "kind": "text", "text": "Bienvenue", "start": 1000, "duration": 3000,
          "style": { "size": 64, "weight": 600, "color": "#ffffff", "align": "center" } } ] }
  ],
  "markers": [ { "id": "…", "t": 2500, "label": "Refrain" } ],
  "loop": false,
  "endAction": "hold"
}
```

- **Pistes** (`kind`) : `video` (vidéos et images), `image`, `text`, `title` (texte sur un bandeau, `style.bandColor`) et `audio`. La première piste est dessinée en premier, tout en bas ; chaque suivante passe par-dessus. `visible`, `muted` (son coupé), `solo` (si une piste au moins est en solo, seules les pistes en solo se voient et s'entendent) et `locked` (aucun clip ne bouge).
- **Clips** : temps en millisecondes ; `start` sur la règle de la séquence, `duration` (au moins 100), `in` : point d'entrée dans le média. Pas de chevauchement sur une même piste. `x`, `y`, `w`, `h` : cadre en fractions de la scène de 1920 × 1080 ; `scale` agrandit ou réduit autour du centre du cadre ; `fit` (`contain`, `cover`, `stretch`), `zoom` (recadrage, de 1 à 4) et `focusX`, `focusY` (la partie gardée, de 0 à 1) comme pour un fond média. `fadeIn`, `fadeOut` : fondus d'opacité (et de volume). `loop` : le média recommence (au début du fichier) s'il est plus court que le clip ; sans boucle, un clip ne dépasse pas la fin de son média.
- **Images clés** : `keyframes` associe à `opacity`, `scale`, `x`, `y` ou `volume` des paires `[temps depuis le début du clip, valeur]` ; la valeur est interpolée en ligne droite entre deux images clés et tenue avant la première et après la dernière. Une propriété animée ignore sa valeur fixe.
- **Repères** (`markers`) : aimantent les clips et le curseur.
- **Fin** : `endAction` vaut `hold` (la dernière image reste — par défaut), `black` (noir) ou `next` (l'élément suivant du déroulé passe au programme) ; `loop` fait recommencer la séquence entière. Le déroulé n'avance jamais seul sans `next`.

Un clip dont le média n'existe plus est gardé et signalé (« Média introuvable » en régie, rien sur la sortie) ; un clip mal formé, qui chevaucherait un autre ou n'irait pas sur sa piste, est écarté à la lecture.

## Thème

Exemple de style (les valeurs varient d'un thème à l'autre) :

```json
{
  "background": { "type": "gradient", "from": "#0b1c33", "to": "#050a14" },
  "band": { "y": 0.74, "height": 0.2, "color": "#12233a", "opacity": 0.92 },
  "text": {
    "title":   { "size": 112, "weight": 700, "color": "#ffffff", "align": "center", "lineHeight": 1.2 },
    "body":    { "size": 78,  "weight": 600, "color": "#ffffff" },
    "caption": { "size": 40,  "weight": 500, "color": "#b8c4d6" }
  },
  "shadow": true
}
```

`background.type` vaut `gradient` (`from`, `to`, `direction` : `vertical` ou `horizontal`), `color` (`color`) ou `media` (`mediaId`). `band` (facultatif) dessine un bandeau derrière le texte, pour les sous-titres sur vidéo. Onze thèmes intégrés, non modifiables, servent de point de départ ; les thèmes personnels en sont des copies.

### Mise en page propre au thème (facultative)

Un thème peut composer sa propre mise en page. Sans ces champs, il s'affiche exactement comme avant (vérifié par l'essai de référence `tst_theme_layout`, 108 cas). Toutes les positions sont des fractions de la scène (de 0 à 1) ; une valeur hors de la scène y est ramenée.

```json
{
  "zones": {
    "scripture": { "body": { "x": 0.1, "y": 0.5, "w": 0.8, "h": 0.3, "valign": "top", "padding": 24 } },
    "*":         { "caption": { "x": 0.08, "y": 0.9, "w": 0.84, "h": 0.05 } }
  },
  "layers": [
    { "id": "photo", "type": "image", "mediaId": "…", "fit": "cover", "x": 0, "y": 0, "w": 1, "h": 0.35, "opacity": 1 },
    { "id": "cadre", "type": "shape", "x": 0.05, "y": 0.86, "w": 0.9, "h": 0.08, "color": "#f2a31b", "radius": 20,
      "borderColor": "#ffffff", "borderWidth": 0, "overText": false, "layouts": ["scripture"] }
  ],
  "freeTexts": [
    { "id": "ref", "text": "{reference}", "x": 0.05, "y": 0.38, "w": 0.6, "h": 0.09,
      "style": { "size": 56, "weight": 700, "color": "#ffffff", "align": "left", "valign": "center" } }
  ]
}
```

- **`zones`** — la place d'un rôle de texte (`body` : texte principal, verset, paroles ; `title` : titre ou référence en haut ; `caption` : légende ou référence en bas), par mise en page (`lyrics`, `scripture`, `announcement`, `countdown`, `title`, `media`, `blank`) ou pour toutes (`*`). `padding` : marge intérieure en pixels de la scène (au plus 200). Priorité : la géométrie propre à l'objet, puis la zone du thème, puis l'emplacement par défaut (bandeau compris). Le découpage des versets mesure la zone `body` de `scripture`.
- **`layers`** — images (`fit` : `cover`, `contain` ou `stretch`) et cadres (`color`, `radius` et `borderWidth` en pixels de la scène, `borderColor`), dans l'ordre de la liste, au plus 24. Sous le texte, sauf `overText`. `layouts` limite un calque à certaines mises en page. Une image du thème tient lieu de fond : elle s'efface devant le fond propre à une diapositive ; un cadre reste. Image introuvable : rien pour le public, avertissement pour la régie.
- **`freeTexts`** — zones de texte fixes, au plus 12, avec deux jetons : `{reference}` (le repère de la diapositive : la référence d'un passage, la section d'un chant…) et `{date}` (date du jour, en toutes lettres). Effacées avec le texte (« Effacer texte »).

Ordre de dessin : fond du thème ou de la diapositive → calques sous le texte → bandeau → objets de la diapositive → zones libres → calques `overText`.

## Garanties

- Les identifiants (`id`) sont stables : ils servent à la reprise après redémarrage et serviront à la synchronisation.
- Un média introuvable n'empêche ni l'ouverture ni la projection : la diapositive s'affiche sans lui et l'opérateur est averti.
- Aucun secret (mot de passe, jeton, clé de diffusion) ne figure dans un service.
