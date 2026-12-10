# Lyne Presenter

Logiciel autonome de préparation et de pilotage de présentations audiovisuelles en direct, pensé d'abord pour les églises francophones. Le cœur est une régie native **C++20 / Qt 6** (Lyne Studio) qui projette sans Internet ; les surfaces web (Remote, Admin, Audience) et les services serveur viennent autour, jamais sur le chemin critique de l'affichage.

## Où en est le projet

**Phase 1 — MVP régie : terminée et vérifiée sur macOS.** Ce qui a été réellement essayé, et ce qui ne l'a pas été, est détaillé dans le [compte rendu de la Phase 1](docs/phase-1-compte-rendu.md).

| Brique | État |
| --- | --- |
| Services, déroulé, annulation, enregistrement automatique, reprise après redémarrage | Fait, vérifié |
| Chants (import texte), Bible (import d'une traduction autorisée), annonces, comptes à rebours | Fait, vérifié avec des contenus d'exemple originaux |
| Médias : import avec test de décodage, média manquant signalé, conversion hors direct si `ffmpeg` est présent | Fait, vérifié |
| Éditeur simple (inspecteur), thèmes, raccourcis personnalisables | Fait, vérifié par l'autotest ; les gestes à la souris n'ont pas été essayés à la main |
| Sortie Assemblée, retour scène distinct, noir, sécurité, mode répétition | Fait, vérifié sur écrans **virtuels** — à refaire sur écrans réels |
| Débranchement / rebranchement d'un écran | Fait, vérifié avec un écran virtuel |
| Export / import `.lyne-show`, sauvegarde de la base | Fait, vérifié |
| Télécommande Lyne Remote sur le réseau local (QR code, confirmation sur le poste, rôles) | Fait, vérifié sur la boucle locale dans un navigateur de bureau — **aucun téléphone réel essayé** |
| Connexion OBS WebSocket (lecture d'état) | Fait contre un **simulateur** — non certifié avec un vrai OBS |
| Windows | Code portable, **jamais compilé ni exécuté sur Windows** |
| Consoles audio, caméras, commandes de diffusion, Lyne Admin, Audience, synchronisation cloud | Pas commencés (Phase 2) |
| Assistant IA | Pas commencé (Phase 3) |

Lyne Studio peut préparer et conduire un service sur un Mac. Avant un usage en culte, il reste à l'essayer sur de vrais écrans, avec de vrais téléphones, et par un opérateur humain : voir les limites du compte rendu.

## Démarrage rapide (macOS)

Prérequis détaillés et pistes pour Windows : [docs/installation.md](docs/installation.md).

```bash
brew install qtbase qtdeclarative qtmultimedia qtserialport qtwebsockets qtsvg qtshadertools cmake ninja
```

Télécommande (facultatif, Node ≥ 23.6 et pnpm) :

```bash
cd apps/remote && pnpm install && pnpm build
```

Régie :

```bash
cmake --preset macos-debug
```

```bash
cmake --build --preset macos-debug
```

```bash
open build/macos-debug/apps/studio/lyne-studio.app
```

Tests de Lyne Studio (10 suites, 145 cas, environ 25 s) :

```bash
ctest --preset macos-debug
```

Autotest de bout en bout sur la vraie application, avec deux écrans virtuels et un simulateur OBS (26 essais, environ deux minutes ; l'affichage peut clignoter) :

```bash
tools/selftest-macos.sh
```

Pour une première prise en main, importez les exemples de `samples/` (un chant, une « traduction » au texte fictif, des médias synthétiques) et suivez le [guide de régie](docs/utilisation.md).

## Organisation du dépôt

```
apps/
  studio/          Lyne Studio — régie native C++/Qt
    src/core         journal, raccourcis, archives ZIP, QR codes, état du poste
    src/data         modèle, base locale SQLite, bibliothèque, paquets .lyne-show
    src/content      thèmes, import des chants et des traductions, diapositives
    src/presentation document de service, session de direct, rendu
    src/outputs      écrans, sorties, retour scène, configuration
    src/media        test de décodage, lecteur du direct, import et conversion
    src/control      serveur de contrôle, serveur de la page Lyne Remote
    src/hardware     base des adaptateurs, ports série, adaptateur OBS
    src/app          façade appelée par l'interface
    src/selftest     autotest de bout en bout
    qml/             interface Qt Quick
    tests/           tests Qt Test
  remote/          Lyne Remote — télécommande web (PWA React + TypeScript)
  admin/ audience/ surfaces web — Phase 2
services/
  api/             Django 5.2 + DRF — Phase 2
  ai/              transcription et suggestions — Phase 3
tools/
  simulators/      simulateur OBS, écran virtuel macOS
  selftest-macos.sh, make-samples.sh, make-bible-sample.py, make-remote-icons.py
samples/           chant, « traduction » fictive et médias d'essai, sans contenu protégé
docs/              guides, architecture, formats, protocole, compatibilité, comptes rendus
```

## Documentation

- [Compte rendu de la Phase 1](docs/phase-1-compte-rendu.md) · [Phase 0](docs/phase-0-compte-rendu.md)
- [Guide de régie](docs/utilisation.md) : préparer un service, régler les écrans, conduire le direct, télécommande
- [Installation et développement](docs/installation.md)
- [Architecture](docs/architecture.md)
- Formats : [service et diapositives](docs/formats/diapositive.md) · [paquet .lyne-show](docs/formats/lyne-show.md) · [chants](docs/formats/chant-texte.md) · [traductions bibliques](docs/formats/bible-json.md)
- [Protocole de contrôle local](docs/protocole-controle-local.md) · [Lyne Remote](apps/remote/README.md)
- [Matrice de compatibilité](docs/compatibilite/matrice.md)

## Principes non négociables

- La projection ne dépend ni d'Internet, ni d'un compte cloud, ni de l'IA.
- Aucune compatibilité matérielle n'est annoncée sans essai : un simulateur prouve le logiciel, pas le matériel.
- Une commande qui échoue ou n'obtient pas de réponse est rapportée comme un échec, jamais comme un succès présumé.
- Chaque bouton affiché agit réellement, ou est grisé avec son explication.
- Une télécommande n'agit qu'après jumelage **et** confirmation sur le poste, dans les limites de son rôle.
- Aucun secret (mot de passe OBS, clé de diffusion, jeton) dans le journal, les exports ou le dépôt.
- Lyne ne fournit ni traduction biblique ni parole de chant : l'organisation importe ce qu'elle a le droit d'utiliser. Les contenus d'exemple sont originaux ou fictifs.
