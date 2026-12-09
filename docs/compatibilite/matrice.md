# Matrice de compatibilité

**Version de la matrice : 0.1 — 9 décembre 2026 (fin de Phase 0).**

Seul ce qui a été essayé figure ici comme validé. Les statuts sont ceux du cahier des charges :

- **Validé** — modèle et version testés sur matériel réel ;
- **Compatible protocole** — standard reconnu, validation partielle ;
- **Non pris en charge** — avec le motif et une solution de repli ;
- **Simulé — non certifié** — essayé uniquement contre un simulateur : prouve le logiciel, pas le matériel.

## Poste de référence des essais

| Élément | Valeur |
| --- | --- |
| Machine | MacBook Air M4 (Mac16,12), 16 Go |
| Système | macOS 27.2.1 (26B131), arm64 |
| Outils | Xcode 26.4.1 (Apple clang 21.0.0), CMake 4.5.1, Ninja 1.13.2 |
| Qt | 6.12.1 (Homebrew), backend multimédia AVFoundation (`libdarwinmediaplugin`) |
| Lyne Studio | 0.1.0 |

## Systèmes d'exploitation

| Système | Statut | Détail |
| --- | --- | --- |
| macOS 27.2.1, Apple Silicon | **Validé** pour le périmètre de la Phase 0 | 51 tests unitaires et 26 essais de bout en bout réussis |
| macOS sur Intel, versions antérieures de macOS | Non essayé | — |
| Windows 10 / 11 | **Non pris en charge à ce jour** | Jamais compilé ni exécuté. Repli : aucun ; portage prévu en Phase 1 |

## Écrans et sorties

| Matériel | Résolution / fréquence | Fonction essayée | Statut |
| --- | --- | --- | --- |
| Écran intégré du MacBook Air M4 | 2940 × 1912 px, 60 Hz, échelle ×2 | Détection, sortie en fenêtre de test | **Validé** |
| Écran virtuel « Lyne Sim LED » (`CGVirtualDisplay`) | 1920 × 1080 px, 60 Hz | Détection comme second écran, plein écran sans bordure, plein écran système, débranchement et retour | **Simulé — non certifié** |
| Écran externe réel (HDMI, DisplayPort, USB-C) | — | — | Non essayé : aucun écran externe disponible |
| Processeur LED, sortie SDI, NDI, carte de capture | — | — | Non essayé : aucun matériel ; aucun adaptateur écrit |

Modes de sortie sur macOS :

| Mode | Résultat des essais | Recommandation |
| --- | --- | --- |
| Plein écran sans bordure, niveau de fenêtre élevé | Placement exact sur l'écran cible à chacun des 10 passages | **À utiliser** |
| Plein écran système (`showFullScreen`) | Mauvais écran 1 fois sur 3 quand il est demandé en une étape ; correct 7 fois sur 7 après passage en deux étapes | Déconseillé ; Lyne referme la sortie si elle est mal placée (comportement vérifié par l'autotest) |

Limite connue : deux écrans identiques sans numéro de série ne se distinguent que par leur ordre de connexion. Sur le poste d'essai, macOS ne fournit ni constructeur, ni modèle, ni numéro de série à Qt.

## Médias

Fichiers synthétiques de `samples/media/`, testés par décodage réel avec Qt 6.12.1 / AVFoundation sur le poste de référence. « Décodage matériel » indique ce que VideoToolbox déclare savoir faire pour ce codec sur ce poste, pas une mesure de ce que la lecture a utilisé.

| Fichier | Conteneur | Vidéo | Audio | Décodage matériel | Résultat |
| --- | --- | --- | --- | --- | --- |
| `lyne-mire-h264-aac.mp4` | MP4 | H.264 High, 1280 × 720, 30 i/s | AAC 48 kHz mono | Oui | **Validé** — 30 i/s livrées, pause, reprise, fin et relecture |
| `lyne-mire-hevc-aac.mp4` | MP4 (`hvc1`) | HEVC, 1280 × 720, 30 i/s | AAC | Oui | **Validé** — idem |
| `lyne-mire-prores.mov` | QuickTime | Apple ProRes 422, 640 × 360, 30 i/s | PCM 16 bits | Oui | **Validé** — idem |
| `lyne-mire-mpeg2.mpg` | MPEG-PS | MPEG-2, 640 × 360, 30 i/s | MPEG Layer II | Non (logiciel) | **Validé** — idem |
| `lyne-la-440.m4a` | MP4 audio | — | AAC | — | **Validé** — tampon audio décodé |
| `lyne-la-440.mp3` | MP3 | — | MP3 | — | **Validé** — tampon audio décodé |
| `lyne-mire.png` | PNG | 1280 × 720 | — | — | **Validé** — image décodée |
| `lyne-mire-vp9-opus.webm` | WebM | VP9 | Opus | — | **Non pris en charge** avec ce backend. Repli : convertir hors direct en H.264/AAC (MP4), ou livrer Qt avec le backend FFmpeg |
| `lyne-corrompu.mp4` | (octets aléatoires) | — | — | — | Refusé avec motif, application intacte — comportement attendu |

À retenir :

- La liste de codecs que le backend **déclare** (AV1, Opus, Vorbis, Ogg…) n'est pas une garantie : seul le test de décodage fait foi. WebM/VP9 en est l'exemple.
- Les essais portent sur du 720p et du 360p à 30 i/s. **1080p60, 4K, HDR, débits élevés et fichiers longs ne sont pas mesurés.**
- Le backend AVFoundation de Qt ne donne ni codec ni cadence ; Lyne les lit directement auprès du système sur macOS. Sur Windows, cette identification reste à écrire.
- Aucune conversion intégrée n'existe encore : Lyne indique la marche à suivre mais ne convertit pas.

## Encodeurs et diffusion

| Équipement | Version | Protocole | Fonctions essayées | Statut |
| --- | --- | --- | --- | --- |
| Simulateur `lyne-obs-sim` | 0.1.0 | obs-websocket 5, RPC v1 | Connexion, authentification par mot de passe, version, état du flux et de l'enregistrement, liste des scènes, événements, pannes (silence, mauvais mot de passe, coupure, port fermé) | **Simulé — non certifié** |
| OBS Studio réel | — | obs-websocket 5 | — | Non essayé : OBS n'est pas installé sur le poste. Sera au mieux **Compatible protocole** tant qu'une version précise n'aura pas été validée |
| Encodeur matériel | — | — | — | Non essayé : modèle pilote à choisir |

Démarrer ou arrêter un flux n'est pas encore implémenté (Phase 2).

## Consoles audio, caméras, commutateurs vidéo

Aucun adaptateur écrit, aucun matériel essayé. Les modèles pilotes restent à choisir (voir le compte rendu de Phase 0).

## Ports série

| Port vu par le système | Nature | Fonction essayée | Statut |
| --- | --- | --- | --- |
| `cu.debug-console`, `cu.Bluetooth-Incoming-Port`, port d'écouteurs Bluetooth (et leurs pendants `tty.*`) | Ports virtuels de macOS | Détection et description | **Validé** pour la détection seule |
| Adaptateur USB-série, RS-232/RS-422, caméra VISCA | — | — | Non essayé : aucun matériel. Le bouton « Tester l'ouverture » n'a pas été exercé sur un port réel |

## Historique

| Version | Date | Changement |
| --- | --- | --- |
| 0.1 | 2026-12-09 | Première matrice, fin de Phase 0 |
