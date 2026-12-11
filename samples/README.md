# Contenus d'essai

Tout ce dossier est **original ou synthétique** et peut être redistribué avec le projet : aucun texte biblique, aucune parole de chant existante, aucune musique ni aucun média protégé.

| Dossier | Contenu |
| --- | --- |
| `chants/chant-exemple.txt` | Chant écrit pour les essais, au [format texte des chants](../docs/formats/chant-texte.md) |
| `bible/exemple.lyne-bible.json` | « Traduction » au [format lyne-bible](../docs/formats/bible-json.md) dont chaque verset est une phrase **fictive** ; générée par `tools/make-bible-sample.py`. Elle sert à essayer l'import et les références, pas à être projetée |
| `media/` | Médias synthétiques décrits ci-dessous |

## Médias d'essai

Tous les fichiers de `media/` sont **synthétiques** : mire animée `testsrc2` et sinusoïde à 440 Hz produites par ffmpeg. Ils ne contiennent aucun texte biblique, aucune parole de chant, aucune musique ni aucun média protégé, et peuvent être redistribués avec le projet.

Pour les régénérer (ffmpeg requis) :

```bash
tools/make-samples.sh
```

| Fichier | Rôle dans les essais |
| --- | --- |
| `lyne-mire-h264-aac.mp4` | Vidéo standard de référence |
| `lyne-mire-hevc-aac.mp4` | HEVC |
| `lyne-mire-prores.mov` | Codec de production (ProRes 422) |
| `lyne-mire-mpeg2.mpg` | Format ancien, décodage logiciel |
| `lyne-mire-vp9-opus.webm` | Exemple de format non pris en charge par le backend AVFoundation |
| `lyne-la-440.m4a`, `lyne-la-440.mp3` | Audio seul |
| `lyne-mire.png` | Image fixe |
| `lyne-corrompu.mp4` | Octets pseudo-aléatoires : doit être refusé proprement |
| `presentations/lyne-exemple.pptx` | Présentation PowerPoint de quatre diapositives au texte original (titres, puces, formes, tableau, groupe, image et vidéo synthétiques de `media/`, notes, fondu, animation) ; générée par `tools/make-pptx-sample.py`. Elle sert à essayer l'[import PowerPoint](../docs/formats/import-pptx.md) |

Les résultats obtenus avec ces fichiers figurent dans la [matrice de compatibilité](../docs/compatibilite/matrice.md).
