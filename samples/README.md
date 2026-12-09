# Médias d'essai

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

Les résultats obtenus avec ces fichiers figurent dans la [matrice de compatibilité](../docs/compatibilite/matrice.md).
