# Lyne Presenter

Logiciel autonome de préparation et de pilotage de présentations audiovisuelles en direct, pensé d'abord pour les églises francophones. Le cœur est une régie native **C++20 / Qt 6** (Lyne Studio) qui projette sans Internet ; les surfaces web (Admin, Remote, Audience) et les services serveur viennent autour, jamais sur le chemin critique de l'affichage.

## Où en est le projet

**Phase 0 — preuve technique : terminée et vérifiée sur macOS.** Le compte rendu complet, avec ce qui a été réellement testé et ce qui ne l'a pas été, est dans [docs/phase-0-compte-rendu.md](docs/phase-0-compte-rendu.md).

| Brique | État |
| --- | --- |
| Détection des écrans, sortie plein écran sur l'écran choisi | Fait, vérifié (écran intégré + écran virtuel) |
| Reprise après débranchement / rebranchement d'un écran | Fait, vérifié avec un écran **virtuel** — à refaire avec un écran réel |
| Lecture vidéo, test de décodage avant le direct | Fait, vérifié (H.264, HEVC, ProRes, MPEG-2, AAC, MP3) |
| Écran noir, diapositive de sécurité, effacement | Fait, vérifié |
| Ports série : détection | Fait ; aucun appareil série réel disponible pour l'essai |
| Contrôle local WebSocket avec jumelage | Fait, vérifié |
| Connexion OBS WebSocket | Fait contre un **simulateur** — non certifié avec un vrai OBS |
| Windows | Code portable, **jamais compilé ni exécuté sur Windows** |
| Services, déroulé, chants, Bible, éditeur, retour scène, Remote, Admin, IA | Pas commencés (Phases 1 à 3) |

Lyne Studio n'est donc pas encore une régie utilisable en culte : c'est le socle technique sur lequel le MVP (Phase 1) sera construit.

## Démarrage rapide (macOS)

Prérequis détaillés et pistes pour Windows : [docs/installation.md](docs/installation.md).

```bash
brew install qtbase qtdeclarative qtmultimedia qtserialport qtwebsockets qtsvg qtshadertools cmake ninja
```

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug
```

```bash
open build/macos-debug/apps/studio/lyne-studio.app
```

Tests automatiques (51 cas, environ 20 s) :

```bash
ctest --preset macos-debug
```

Autotest de bout en bout sur la vraie application, avec simulateur OBS et écran virtuel (26 essais, environ 80 s ; l'affichage peut clignoter quand l'écran virtuel apparaît ou disparaît) :

```bash
tools/selftest-macos.sh
```

Captures et `rapport.json` sont écrits dans `out/autotest/`.

## Organisation du dépôt

```
apps/
  studio/          Lyne Studio — régie native C++/Qt (seul composant réalisé)
    src/core         journal technique, informations de version
    src/outputs      écrans, routage et fenêtre de sortie, enveloppes natives
    src/presentation état du direct
    src/media        test de décodage, lecteur du direct, capacités du poste
    src/control      serveur de contrôle local (WebSocket)
    src/hardware     base des adaptateurs, ports série, adaptateur OBS
    src/selftest     autotest de bout en bout
    qml/             interface Qt Quick
    tests/           tests Qt Test
  admin/ remote/ audience/   surfaces web React/TypeScript — Phases 1 et 2
services/
  api/             Django 5.2 + DRF — Phase 2
  ai/              transcription et suggestions — Phase 3
tools/
  simulators/      simulateur OBS, écran virtuel macOS
  make-samples.sh  régénère les médias d'essai
  selftest-macos.sh autotest complet
samples/media/     médias d'essai synthétiques, sans contenu protégé
docs/              architecture, installation, protocole, compatibilité, comptes rendus
```

## Documentation

- [Compte rendu de la Phase 0](docs/phase-0-compte-rendu.md)
- [Installation et développement](docs/installation.md)
- [Architecture](docs/architecture.md)
- [Protocole de contrôle local](docs/protocole-controle-local.md)
- [Matrice de compatibilité](docs/compatibilite/matrice.md)

## Principes non négociables

- La projection ne dépend ni d'Internet, ni d'un compte cloud, ni de l'IA.
- Aucune compatibilité matérielle n'est annoncée sans essai : un simulateur prouve le logiciel, pas le matériel.
- Une commande qui échoue ou n'obtient pas de réponse est rapportée comme un échec, jamais comme un succès présumé.
- Aucun secret (mot de passe OBS, clé de diffusion, jeton) dans le journal, les exports ou le dépôt.
- Contenus d'exemple originaux : aucun texte biblique, parole de chant ou média protégé.
