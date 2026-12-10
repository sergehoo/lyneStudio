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
| `bible` | Passage biblique | `translationId`, `abbreviation`, `book`, `chapter`, `verseFrom`, `verseTo`, `rightsStatus` |
| `announcement` | Annonce | — |
| `media` | Image, vidéo ou son | `mediaId`, `mediaKind`, `autoplay`, `loop` |
| `countdown` | Compte à rebours | `seconds` |
| `free` | Diapositives libres | — |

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

- `layout` : `lyrics`, `scripture`, `announcement`, `media`, `countdown` ou `blank`. Il décide de l'emplacement par défaut des objets.
- `background` :
  - `{ "type": "theme" }` — fond du thème ;
  - `{ "type": "color", "color": "#102030" }` — couleur unie ;
  - `{ "type": "media", "mediaId": "…" }` — image, vidéo ou son de la bibliothèque.

### Objets

| `type` | Champs propres |
| --- | --- |
| `text` | `role` (`title`, `body`, `caption`), `text` |
| `countdown` | `role`, `seconds` |
| `image` | `mediaId`, `fit` (`contain` par défaut, ou `cover`) |
| `shape` | `color`, `radius` |

L'inspecteur de Lyne Studio ajoute aujourd'hui des objets `text` et `shape`. Un objet `image` présent dans un service est affiché, mais ne peut pas encore être créé depuis l'interface ; pour une image derrière le texte, utiliser le fond `media`.

Champs facultatifs communs :

- **Géométrie** `x`, `y`, `w`, `h` — fractions de la scène, de 0 à 1 (la scène de référence fait 1920 × 1080). Les quatre doivent être présents ; sinon l'objet est placé par le thème et la mise en page.
- **Style de texte** `font`, `size` (en pixels sur la scène de référence), `weight`, `color`, `align` (`left`, `center`, `right`), `lineHeight`, `valign` (`top`, `center`, `bottom`), `shadow`. Un champ présent prime sur le thème ; un champ absent le suit. « Revenir au thème » dans l'inspecteur retire ces champs.
- `opacity` — de 0 à 1.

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

`background.type` vaut `gradient` (`from`, `to`), `color` (`color`) ou `media` (`mediaId`). `band` (facultatif) dessine un bandeau derrière le texte, pour les sous-titres sur vidéo. Cinq thèmes intégrés, non modifiables, servent de point de départ ; les thèmes personnels en sont des copies.

## Garanties

- Les identifiants (`id`) sont stables : ils servent à la reprise après redémarrage et serviront à la synchronisation.
- Un média introuvable n'empêche ni l'ouverture ni la projection : la diapositive s'affiche sans lui et l'opérateur est averti.
- Aucun secret (mot de passe, jeton, clé de diffusion) ne figure dans un service.
