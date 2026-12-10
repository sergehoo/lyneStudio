# Paquet `.lyne-show`

Un paquet `.lyne-show` emporte un service complet d'un poste à un autre : le service, les thèmes personnels qu'il utilise et les fichiers médias qu'il référence. Menu **Fichier › Exporter le service (.lyne-show)…** et **Importer un service (.lyne-show)…**.

## Conteneur

Archive ZIP **sans compression** (méthode « stored »), noms en UTF-8, sans ZIP64 : moins de 4 Gio au total et par fichier, moins de 65 535 entrées. Les médias étant déjà compressés, la compression n'apporterait rien ; l'absence de compression rend l'écriture rapide et la vérification simple. Un outil ZIP ordinaire sait ouvrir le paquet (`unzip -t` le valide).

| Entrée | Contenu |
| --- | --- |
| `manifest.json` | Description du paquet et liste des médias |
| `service.json` | Le service, au [format des services](diapositive.md) |
| `themes.json` | Thèmes personnels utilisés : `[ { "id", "name", "style" } ]` |
| `media/<identifiant>.<extension>` | Un fichier par média référencé |

## Manifeste (version 1)

```json
{
  "format": "lyne-show",
  "version": 1,
  "createdAt": "2026-12-10T09:30:00Z",
  "application": "Lyne Studio 0.1.0",
  "service": { "id": "…", "name": "Culte du 20 décembre", "date": "2026-12-20", "itemCount": 9 },
  "themeCount": 1,
  "missingMedia": [],
  "media": [
    {
      "id": "…",
      "name": "Fond d'accueil",
      "kind": "image",
      "path": "media/….png",
      "fileName": "fond.png",
      "size": 30000,
      "sha256": "…",
      "durationMs": 0,
      "width": 1920,
      "height": 1080,
      "videoCodec": "",
      "audioCodec": "",
      "provenance": { "source": "…", "license": "…", "rightsStatus": "owned" }
    }
  ]
}
```

## Export

- Sont inclus les médias référencés par les diapositives (fond ou objet image), par les éléments « média » et par les thèmes utilisés.
- Un média dont le fichier a disparu n'est pas inventé : il est listé dans `missingMedia`, l'opérateur est averti, et l'export aboutit sans lui.
- Le statut de droits et la provenance déclarés voyagent avec chaque média.
- Un export interrompu ne laisse pas de paquet partiel.

## Import

- **Rien n'est écrasé.** Si le service existe déjà sur le poste, le paquet est importé comme **copie** (nouvel identifiant, nom suivi de « (importé) ») ; la version locale reste intacte. Un média ou un thème déjà présent (même identifiant) est réutilisé tel quel.
- Chaque média est copié dans le dossier de médias de la bibliothèque et sa somme SHA-256 est comparée au manifeste ; une différence fait échouer l'import.
- Les noms d'entrée sont contrôlés : chemin absolu, `..`, barre oblique inverse ou lettre de lecteur font refuser le paquet. Les sommes de contrôle CRC-32 de l'archive sont vérifiées à la lecture.
- Un service importé arrive toujours avec le statut « en préparation », jamais « en direct ».
- Un paquet d'une version de format inconnue est refusé avec un message clair, sans rien modifier.

## Ce que le paquet ne contient pas

- Les chants et traductions bibliques de la bibliothèque : les diapositives qui en sont issues sont dans le service, mais la bibliothèque du poste d'arrivée n'est pas enrichie.
- Les réglages du poste (écrans, raccourcis, retour scène).
- Aucun secret : ni mot de passe OBS, ni jeton de télécommande, ni clé de diffusion. Un test automatique vérifie l'absence de ces champs.

Pour sauvegarder toute la bibliothèque d'un poste (services, chants, Bible, thèmes, réglages), utiliser **Fichier › Sauvegarder la base de la bibliothèque…** ; les fichiers médias ne sont pas dans cette sauvegarde.
