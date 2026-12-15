# Décision 0002 — Qt et les dépendances sous LGPL, aucun module « GPL seulement »

| | |
| --- | --- |
| **État** | **Prise** — 14 décembre 2026 |
| **Décideur** | Le propriétaire du projet (« Rester en LGPL ») |
| **Référence** | [Cadence des sorties (phase 1)](../performance/cadence-sorties.md) ; feuille de route « régie vidéo » (phases 3 à 6, plans cinétique et thèmes éditables) |

Ce document dit quelles bibliothèques Lyne Studio peut utiliser, et à quelles conditions. Il ne fixe pas la licence du code de Lyne lui-même : le dépôt n'en déclare aucune, et ce choix reste au propriétaire. Il ne remplace pas l'avis d'un juriste avant une diffusion publique.

## Décision

Lyne Studio utilise Qt et ses autres dépendances **sous LGPL v3 (ou sous une licence plus permissive)**, en **liaison dynamique**. Aucun module disponible seulement sous GPL ou sous licence commerciale n'est utilisé.

## Ce que cela autorise et exclut

Licences relevées le 14 décembre 2026 sur les paquets Qt 6.12.1 installés sur le poste de développement (Homebrew).

| Bibliothèque | Licence déclarée | Pour Lyne |
| --- | --- | --- |
| Qt Core, Gui, Qml, Quick, Quick Controls, Layouts, Dialogs, Network, Sql, Concurrent, Xml, SerialPort, WebSockets | LGPL v3 au choix | **Utilisées aujourd'hui** |
| Qt Quick Effects (`MultiEffect` : ombres, lueurs, flous) | LGPL v3 au choix (qtdeclarative) | Autorisé (déjà importé une fois) |
| Qt Multimedia | LGPL v3 au choix ; certaines parties du paquet sont GPL seulement | Autorisé pour ce que Lyne utilise (lecteur ; capture de caméra prévue) ; **pas** Qt Spatial Audio |
| Qt Shader Tools (`qsb`, compilation des shaders au moment de la construction) | LGPL v3 au choix ; outils GPL avec l'exception Qt | **Autorisé** : fonds à motifs, texte « 2.5D », effets sur mesure (plans K4, phase 5) |
| `QSGTextNode` (Qt Quick, API publique depuis 6.7) | LGPL v3 au choix | Autorisé : texte cinétique (plan K3) |
| **Qt Quick 3D** | **GPL v3 seulement** | **Exclu** : pas de vraie extrusion 3D par Qt Quick 3D ; le relief des titres se fera en « 2.5D » par shader |
| **Qt Quick Timeline** | **GPL v3 seulement** | **Exclu** |
| FFmpeg (bibliothèques) | LGPL v2.1+ **seulement si** construit sans `--enable-gpl` ni x264/x265 | **Utilisé depuis R7** dans la construction LGPL de `tools/build-media-deps.sh` (FFmpeg 8.1.1, réception SRT, MPEG-TS, décodage H.264/HEVC par VideoToolbox ; le script refuse d'installer si FFmpeg n'annonce pas la LGPL) ; **le ffmpeg de Homebrew (construit en GPL avec x264) ne peut pas être lié à Lyne** |
| `ffmpeg` en ligne de commande | GPL (construction Homebrew) | Toléré comme **programme externe présent sur le poste** (conversion hors direct, comme aujourd'hui) ; ne pas le livrer avec Lyne sans en fournir les sources |
| libsrt (réception SRT) | MPL 2.0 (copyleft au niveau du fichier) | **Utilisée depuis R7** (téléphone en SRT), liée dynamiquement, construite par `tools/build-media-deps.sh` ; son relais `srt-live-transmit` ne sert qu'aux essais, jamais livré |
| OpenSSL (chiffrement SRT) | Apache 2.0 | Autorisé (bibliothèque de Homebrew liée par libsrt) |
| Syphon (macOS) | BSD | Autorisé (sortie vers OBS sur le même Mac) |
| earcut.hpp | ISC | Autorisé |
| SDK NDI | Propriétaire, gratuit, conditions propres | Hors de cette décision : téléchargement et conditions à accepter par le propriétaire |

## Obligations qui en découlent

- **Liaison dynamique** de Qt (les frameworks Qt restent des bibliothèques séparées dans l'application) ; la personne qui reçoit Lyne doit pouvoir remplacer Qt par une version modifiée.
- **Mentions et textes de licence** de Qt (et des autres bibliothèques) livrés avec l'application, avec l'indication de l'endroit où obtenir les sources de Qt.
- Lyne utilise des **API privées de Qt** (`GuiPrivate`, `CorePrivate`) : elles restent sous LGPL, mais lient Lyne à une version précise de Qt ; un remplacement de Qt par l'utilisateur doit rester de la même version.
- Chaque nouvelle dépendance passe par ce tableau avant d'être ajoutée.

## Conséquences sur la feuille de route

- **Phase 5 / plan K** : relief des titres en « 2.5D » par shader (pas de Qt Quick 3D) ; texte cinétique par `QSGTextNode` ; fonds à motifs par shader compilé avec `qsb`.
- **Phase 3** : décodage par AVFoundation (système) sur macOS ; pour Windows et Linux, FFmpeg dans une construction LGPL à produire et à documenter.
- **Phase 4** : Syphon possible ; NDI selon une décision à part.
