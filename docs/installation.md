# Installation et développement

Deux composants se compilent aujourd'hui : **Lyne Studio** (régie native) et **Lyne Remote** (télécommande web, servie par Lyne Studio). Lyne Admin, Lyne Audience, l'API et le service IA ne sont pas commencés.

## macOS — procédure vérifiée

Vérifiée le 10 décembre 2026 sur un MacBook Air M4 (Mac16,12, 16 Go), macOS 27.2.1, Xcode 26.4.1.

### Prérequis

- Xcode (ou les Command Line Tools) pour le compilateur Apple clang.
- [Homebrew](https://brew.sh).
- Qt 6.8 ou plus récent, CMake 3.24 ou plus récent, Ninja :

```bash
brew install qtbase qtdeclarative qtmultimedia qtserialport qtwebsockets qtsvg qtshadertools cmake ninja
```

Versions installées lors de la vérification : Qt 6.12.1, CMake 4.5.1, Ninja 1.13.2.

`ffmpeg` est facultatif : il sert à régénérer les médias d'essai (`tools/make-samples.sh`, déjà présents dans `samples/media/`) et, s'il est installé sur le poste, Lyne Studio propose de convertir hors direct un média qu'il ne sait pas lire.

Pour Lyne Remote : Node 23.6 ou plus récent et pnpm (vérifié avec Node 25.9.0 et pnpm 11.1.1).

### Compiler Lyne Remote (facultatif, à faire avant Lyne Studio)

```bash
cd apps/remote && pnpm install && pnpm build
```

Cela télécharge React, TypeScript, Vite et leurs dépendances (environ 70 Mo dans `apps/remote/node_modules`) et produit `apps/remote/dist/`. Sans cette étape, Lyne Studio se compile et fonctionne ; sa fenêtre « Télécommande » indique alors que la page Lyne Remote n'est pas incluse.

### Compiler Lyne Studio

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug
```

Le préréglage `macos-release` produit une version optimisée dans `build/macos-release/`.

À chaque compilation, `apps/remote/dist/` (s'il existe) est recopié dans l'application (`lyne-studio.app/Contents/Resources/remote`), d'où il est servi aux téléphones.

### Lancer

```bash
open build/macos-debug/apps/studio/lyne-studio.app
```

Depuis un terminal, pour voir les messages et passer des options :

```bash
build/macos-debug/apps/studio/lyne-studio.app/Contents/MacOS/lyne-studio --help
```

Options utiles :

| Option | Effet |
| --- | --- |
| `--data-dir <dossier>` | Utilise une autre bibliothèque locale (base et médias) que celle du compte |
| `--capabilities` | Affiche en JSON ce que le backend multimédia du poste déclare décoder |
| `--probe <fichier>` | Teste réellement le décodage d'un fichier et affiche le résultat en JSON |
| `--selftest <dossier>` | Lance l'autotest de bout en bout (voir plus bas) |

Traces de mise au point du lecteur : `QT_LOGGING_RULES="lyne.media.debug=true"`.

### Tester

Tests de Lyne Studio (Qt Test, 10 suites, 145 cas, environ 25 s) :

```bash
ctest --preset macos-debug
```

Tests de Lyne Remote (26 cas, exécutés directement par Node) :

```bash
cd apps/remote && pnpm test
```

Essai de bout en bout de la télécommande contre le vrai serveur de contrôle (demande que Lyne Studio soit compilé, pour l'hôte d'essai `lyne-control-testhost`) :

```bash
cd apps/remote && pnpm e2e
```

Autotest complet de Lyne Studio (vraie application, deux écrans virtuels, simulateur OBS, débranchement simulé, puis arrêt et relance du programme) :

```bash
tools/selftest-macos.sh
```

L'autotest dure environ deux minutes, ouvre brièvement des fenêtres et fait apparaître puis disparaître deux écrans virtuels : l'affichage peut clignoter. Il travaille dans sa propre bibliothèque, jamais dans celle du compte. Résultats dans `out/autotest/` : captures PNG, `rapport.json`, et `redemarrage/` pour la phase de relance.

### Essayer à la main sans matériel

Simulateur OBS (puis onglet **OBS** de Lyne Studio, adresse `127.0.0.1`, port `4455`) :

```bash
build/macos-debug/tools/simulators/lyne-obs-sim --port 4455 --password essai
```

Écran virtuel (apparaît dans la liste des écrans ; `Ctrl+C` équivaut à débrancher le câble) :

```bash
build/macos-debug/tools/simulators/lyne-virtual-display --name "Lyne Sim LED" --width 1920 --height 1080 --hz 60
```

Télécommande sans téléphone : dans Lyne Studio, ouvrez **Télécommande**, démarrez le serveur sans l'ouvrir au réseau, puis ouvrez dans un navigateur du poste l'adresse affichée (`http://127.0.0.1:48621/`) et saisissez le code.

Contenus d'exemple à importer : `samples/chants/chant-exemple.txt`, `samples/bible/exemple.lyne-bible.json` (texte fictif), `samples/media/`.

### Points d'attention constatés

- **Avertissements à l'édition de liens** (« building for macOS-26.4, but linking with dylib … built for newer version 27.0 ») : le SDK de Xcode 26.4 est plus ancien que le système 27.2 pour lequel Homebrew a compilé Qt. Sans effet constaté à l'exécution. Disparaît avec un Xcode à jour ou avec les binaires officiels de Qt.
- **Backend multimédia** : le Qt de Homebrew ne livre que le backend AVFoundation (`libdarwinmediaplugin`), pas le backend FFmpeg des binaires officiels de Qt. Les formats lisibles sont donc ceux du système (pas de WebM/VP9, par exemple). Voir la [matrice de compatibilité](compatibilite/matrice.md).
- **Tests de décodage** : ils ont besoin de la plateforme graphique réelle (AVFoundation ne fonctionne pas avec `QT_QPA_PLATFORM=offscreen`). `ctest` s'en charge ; sur une machine sans session graphique (intégration continue sans écran), `tst_media_probe` échouera.
- **Données du poste** : `~/Library/Application Support/Lyne Presenter/Lyne Studio/` — `bibliotheque/` (base `lyne-studio.sqlite` et dossier `medias/`) et `journaux/`.
- **Vérification de types de Lyne Remote** : `pnpm typecheck` demande les paquets `@types/react`, `@types/react-dom` et `@types/node`, non installés à ce jour. `pnpm typecheck:core` vérifie les modules sans React.
- **Télécommande sur le réseau local** : au premier démarrage du serveur ouvert au réseau, macOS peut demander d'autoriser les connexions entrantes pour Lyne Studio. Cette étape n'a pas été rencontrée pendant les essais, tous faits sur la boucle locale.

## Windows — non vérifié

Le code n'utilise que des API Qt portables, plus deux enveloppes natives qui ont une implémentation neutre hors macOS (`NativeWindowTools_generic.cpp`, `NativeMediaInspector_generic.cpp`). **Il n'a jamais été compilé ni exécuté sur Windows.** Les indications ci-dessous sont un point de départ, pas une procédure validée.

- Installer Qt 6.8+ (MSVC 2022, 64 bits) avec les modules Multimedia, Serial Port et WebSockets, ainsi que CMake et Ninja.
- Configurer en indiquant où se trouve Qt :

```bash
cmake --preset windows-release -DCMAKE_PREFIX_PATH=C:/Qt/6.8.0/msvc2022_64
```

```bash
cmake --build --preset windows-release
```

Le portage n'a pas été fait pendant la Phase 1 (aucun poste Windows disponible). À prévoir :

- vérifier le plein écran sans bordure et le maintien au premier plan (pas d'équivalent encore écrit de l'élévation de fenêtre macOS) ;
- identifier les codecs à l'import : écrire l'inspection Media Foundation, ou s'appuyer sur le backend FFmpeg de Qt ;
- rejouer toute la matrice de médias et l'essai de débranchement d'écran sur du matériel réel ;
- écrire un équivalent de `tools/selftest-macos.sh` (le simulateur d'écran virtuel n'existe que pour macOS) ;
- vérifier l'emplacement de la PWA à côté de l'exécutable (`remote/`) et l'ouverture du pare-feu Windows pour la télécommande ;
- l'hôte d'essai `lyne-control-testhost` lit ses commandes sur l'entrée standard par un mécanisme propre à Unix : l'essai de bout en bout de la télécommande est à adapter.

## Licences à trancher avant diffusion commerciale

- **Qt** : la version utilisée ici est l'édition libre, sous LGPL-3.0 ou GPL selon les modules (à vérifier module par module ; cette vérification n'a toujours pas été faite). Un produit commercial fermé doit soit respecter les obligations de la LGPL pour chaque module livré (liaison dynamique, possibilité de remplacer Qt, mentions) et n'embarquer aucun module GPL, soit acquérir une licence commerciale Qt. Décision à prendre avant toute distribution.
- **FFmpeg** (si le backend FFmpeg de Qt est retenu) : vérifier la configuration de compilation (LGPL ou GPL) et les brevets de codecs.
- **Dépendances de Lyne Remote** (React, Vite, TypeScript et leurs dépendances) : licences permissives pour les principales, mais l'inventaire complet des licences de `pnpm-lock.yaml` n'a pas été fait.
- **SDK constructeurs** (NDI, cartes de capture, processeurs LED) : conditions de licence et de distribution à vérifier avant intégration, comme l'exige le cahier des charges.
