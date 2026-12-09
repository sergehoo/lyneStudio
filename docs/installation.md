# Installation et développement

## macOS — procédure vérifiée

Vérifiée le 9 décembre 2026 sur un MacBook Air M4 (Mac16,12, 16 Go), macOS 27.2.1, Xcode 26.4.1.

### Prérequis

- Xcode (ou les Command Line Tools) pour le compilateur Apple clang.
- [Homebrew](https://brew.sh).
- Qt 6.8 ou plus récent, CMake 3.24 ou plus récent, Ninja :

```bash
brew install qtbase qtdeclarative qtmultimedia qtserialport qtwebsockets qtsvg qtshadertools cmake ninja
```

Versions installées lors de la vérification : Qt 6.12.1, CMake 4.5.1, Ninja 1.13.2.

`ffmpeg` n'est nécessaire que pour régénérer les médias d'essai (`tools/make-samples.sh`) ; ils sont déjà dans `samples/media/`.

### Compiler

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug
```

Le préréglage `macos-release` produit une version optimisée dans `build/macos-release/`.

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
| `--capabilities` | Affiche en JSON ce que le backend multimédia du poste déclare décoder |
| `--probe <fichier>` | Teste réellement le décodage d'un fichier et affiche le résultat en JSON |
| `--selftest <dossier>` | Lance l'autotest de bout en bout (voir plus bas) |

Traces de mise au point du lecteur : `QT_LOGGING_RULES="lyne.media.debug=true"`.

### Tester

Tests unitaires et d'intégration (Qt Test) :

```bash
ctest --preset macos-debug
```

Autotest complet (vraie application + simulateur OBS + écran virtuel + débranchement simulé) :

```bash
tools/selftest-macos.sh
```

L'autotest ouvre brièvement des fenêtres et fait apparaître puis disparaître un écran virtuel « Lyne Sim LED » : l'affichage peut clignoter. Résultats dans `out/autotest/` (captures PNG et `rapport.json`).

### Essayer à la main sans matériel

Simulateur OBS (puis onglet **OBS** de Lyne Studio, adresse `127.0.0.1`, port `4455`) :

```bash
build/macos-debug/tools/simulators/lyne-obs-sim --port 4455 --password essai
```

Écran virtuel (apparaît dans la liste des écrans ; `Ctrl+C` équivaut à débrancher le câble) :

```bash
build/macos-debug/tools/simulators/lyne-virtual-display --name "Lyne Sim LED" --width 1920 --height 1080 --hz 60
```

### Points d'attention constatés

- **Avertissements à l'édition de liens** (« building for macOS-26.4, but linking with dylib … built for newer version 27.0 ») : le SDK de Xcode 26.4 est plus ancien que le système 27.2 pour lequel Homebrew a compilé Qt. Sans effet constaté à l'exécution. Disparaît avec un Xcode à jour ou avec les binaires officiels de Qt.
- **Backend multimédia** : le Qt de Homebrew ne livre que le backend AVFoundation (`libdarwinmediaplugin`), pas le backend FFmpeg des binaires officiels de Qt. Les formats lisibles sont donc ceux du système (pas de WebM/VP9, par exemple). Voir la [matrice de compatibilité](compatibilite/matrice.md).
- **Tests de décodage** : ils ont besoin de la plateforme graphique réelle (AVFoundation ne fonctionne pas avec `QT_QPA_PLATFORM=offscreen`). `ctest` s'en charge ; sur une machine sans session graphique (intégration continue sans écran), `tst_media_probe` échouera.
- **Journal** : `~/Library/Application Support/Lyne Presenter/Lyne Studio/journaux/`.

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

À prévoir lors du portage (Phase 1) :

- vérifier le plein écran sans bordure et le maintien au premier plan (pas d'équivalent encore écrit de l'élévation de fenêtre macOS) ;
- identifier les codecs à l'import : écrire l'inspection Media Foundation, ou s'appuyer sur le backend FFmpeg de Qt ;
- rejouer toute la matrice de médias et l'essai de débranchement d'écran sur du matériel réel ;
- écrire un équivalent de `tools/selftest-macos.sh` (le simulateur d'écran virtuel n'existe que pour macOS).

## Licences à trancher avant diffusion commerciale

- **Qt** : la version utilisée ici est l'édition libre, sous LGPL-3.0 ou GPL selon les modules (à vérifier module par module ; cette vérification n'a pas été faite en Phase 0). Un produit commercial fermé doit soit respecter les obligations de la LGPL pour chaque module livré (liaison dynamique, possibilité de remplacer Qt, mentions) et n'embarquer aucun module GPL, soit acquérir une licence commerciale Qt. Décision à prendre avant toute distribution.
- **FFmpeg** (si le backend FFmpeg de Qt est retenu) : vérifier la configuration de compilation (LGPL ou GPL) et les brevets de codecs.
- **SDK constructeurs** (NDI, cartes de capture, processeurs LED) : conditions de licence et de distribution à vérifier avant intégration, comme l'exige le cahier des charges.
