# Lyne Presenter

Logiciel autonome de préparation et de pilotage de présentations audiovisuelles en direct, pensé d'abord pour les églises francophones. Le cœur est une régie native **C++20 / Qt 6** (Lyne Studio) qui projette sans Internet ; les surfaces web (Remote, Admin, Audience) et les services serveur viennent autour, jamais sur le chemin critique de l'affichage.

## Où en est le projet

**Phase 1 — MVP régie : terminée et vérifiée sur macOS** ([compte rendu](docs/phase-1-compte-rendu.md)).

**Phase 2 — étapes 2.1 à 2.4 construites et essayées sur le poste de développement** : télécommande à clé d'appareil, jumelage persistant, commandes fiables, liaison réseau uniquement chiffrée, API Lyne Admin v1, puis synchronisation de Lyne Studio avec cette API et interface web Lyne Admin. **Le jalon n'est pas atteint en entier** : aucun téléphone réel n'a été essayé et la [décision sur le transport](docs/decisions/0001-transport-liaison-locale.md) attend ces essais. Ce qui a été réellement vérifié, et ce qui ne l'a pas été, est détaillé dans le [compte rendu de la Phase 2](docs/phase-2-compte-rendu.md).

**Finalisation de Lyne Studio (plan révisé, P0 à P6) : faite sur ce Mac** — aperçu réel des sorties, timeline multipiste, éditeur et son ergonomie, médias, import PowerPoint, Bible de régie, stabilisation. Vérifiée par l'autotest de bout en bout avec des écrans virtuels et des clics simulés ; ce qui reste à essayer sur du vrai matériel est listé dans le [compte rendu](docs/finalisation-studio-compte-rendu.md).

| Brique | État |
| --- | --- |
| Services, déroulé, annulation, enregistrement automatique, reprise après redémarrage | Fait, vérifié |
| Chants (import texte), Bible (import d'une traduction autorisée), annonces, comptes à rebours | Fait, vérifié avec des contenus d'exemple originaux |
| Bible de régie : passage découpé à la taille réelle du texte du thème (jamais réduit), thème par passage, reprise et mise à jour d'un passage du déroulé, droits, source et conditions affichés ; recherche mesurée sur un corpus de référence publié — [mesures](docs/performance/bible-recherche.md) | Fait ; mesure faite sur ce Mac (M4) avec un corpus généré, aucune traduction réelle mesurée |
| Médias : import avec test de décodage, média manquant signalé, conversion hors direct si `ffmpeg` est présent ; vignettes, fiche détaillée, dossiers, aperçu hors antenne, listes de lecture enchaînées ; Ajuster / Remplir / Étirer / Remplir avec flou avec cadrage et zoom ; point d'entrée, timeline, reprise, boucle, fin de clip (noir, image gardée, suivant) | Fait, vérifié sur ce poste avec les échantillons synthétiques — lecture jugée sur l'image réelle de la sortie (écran virtuel) |
| Modèles prêts à l'emploi : 16 modèles de titres et de textes animés (dont citation, bienvenue, événement, points clés, bandeau moderne, prière, offrandes, fin du culte), 11 thèmes (dont Aurore, Océan, Ardoise, Papier, Sous-titres, Contraste fort), galerie de 14 fonds dessinés par Lyne ajoutés à la bibliothèque en un clic | Fait, vérifié par les tests (chaque modèle dans le cadre et animé, chaque fond identique d'une fois à l'autre et lisible comme annoncé) et par le parcours de clics ; contenus originaux, aucun téléchargement |
| Éditeur de diapositive : inspecteur où chaque valeur se règle à la souris (− / +, curseur, valeur et unité affichées, saisie facultative) ; sélecteur de couleurs (palettes de base, du thème, récentes ; rouge, vert, bleu, transparence ; HEX) ; texte : police, taille, graisse, gras, italique, souligné, couleur, alignement (dont justifié), interligne, espacement — sur la partie sélectionnée seulement, ou sur tout le bloc sans sélection ; scène où les objets (texte, forme, image, vidéo) se déplacent, se redimensionnent, se dupliquent et se retirent à la souris et au clavier ; retouches de la diapositive au programme gardées hors antenne jusqu'à « Appliquer au direct » ; aperçu comparé à l'image réelle de la sortie ; reprise après arrêt brutal ; fonds (couleur, dégradé, image, vidéo en boucle, cadrage, opacité, assombrissement), thèmes, raccourcis personnalisables | Fait, vérifié par les tests et par un parcours de clics **simulés** dans la vraie fenêtre — aucune main humaine n'a encore fait ces gestes |
| Régie : zones nommées ; « EN DIRECT » seulement quand la sortie de l'Assemblée affiche réellement (confirmation du moteur), sinon « AU PROGRAMME » avec la raison, partout le même état (déroulé, moniteurs, barre d'état, journal, télécommande) ; salle et streaming distincts ; textes coupés lisibles au survol ; commandes désactivées qui disent pourquoi, espace Bible, titres animés avec repli statique, onglet Contenus (favoris, mots-clés, provenance) | Fait, vérifié de la même façon, avec des contenus d'exemple originaux ; le repli statique des animations n'a jamais eu à se déclencher sur ce Mac |
| Sortie Assemblée, retour scène distinct, noir, sécurité, mode répétition ; cadre de sortie qui montre l'image réellement affichée par la sortie choisie | Fait, vérifié sur écrans **virtuels** — à refaire sur écrans réels |
| Débranchement / rebranchement d'un écran | Fait, vérifié avec un écran virtuel |
| Écrans gardés allumés tant qu'une sortie est ouverte ou qu'un service est à l'antenne | Fait, mesuré sur l'écran intégré du Mac — écran externe réel et économiseur d'écran non essayés ; rien d'écrit pour Windows |
| Export / import `.lyne-show`, sauvegarde de la base | Fait, vérifié |
| Télécommande Lyne Remote, protocole 2 : clé par appareil, approbation sur le poste, appareils conservés et révocables, capacités, commandes confirmées et jamais appliquées deux fois | Fait, vérifié sur ce poste (navigateur de bureau et client de bout en bout) — **aucun téléphone réel essayé** |
| Liaison de la télécommande sur le réseau local | Uniquement en WSS/HTTPS avec un certificat valide fourni par l'organisation ; vérifié avec une **autorité de test** — aucun certificat public, aucun vrai réseau essayé. Sans certificat : indisponible, avec le motif |
| API Lyne Admin v1 (comptes, organisations cloisonnées, rôles, services à révisions immuables, médias, postes, synchronisation, audit) et contrat OpenAPI | Fait, vérifié par 77 essais sur PostgreSQL — **jamais déployée** |
| Synchronisation de Lyne Studio avec Lyne Admin : poste inscrit par sa clé (Trousseau), publication à la demande avec file hors ligne, réception, conflits sans écrasement ; les médias cités par un service voyagent avec lui et sont contrôlés à l'arrivée | Fait, vérifié contre la vraie API **sur ce poste** — jamais contre un serveur hébergé ; médias essayés avec de petits fichiers seulement |
| Interface web Lyne Admin : services et historique, médias, membres et rôles, postes, journal, réglages | Fait, vérifié dans **un** navigateur de bureau contre l'API de ce poste — jamais déployée ; services en lecture seule |
| Import PowerPoint (.pptx) : analyse et rapport avant import (repris, converti, à vérifier, ignoré), import modifiable (textes, images, formes, vidéo, fonds, notes, fondu), import aplati par LibreOffice, original gardé intact — [matrice de compatibilité](docs/formats/import-pptx.md) | Import modifiable vérifié sur une présentation d'essai originale ; import aplati vérifié avec un faux LibreOffice (absent du poste) — **aucun fichier PowerPoint réel essayé** |
| Timeline multipiste : séquences de montage (vidéo, images, textes, titres, son sur des pistes superposées), clips glissés, raccourcis, coupés, dupliqués, aimantés, repères, zoom ; échelle, position, opacité, volume, recadrage, fondus, boucle, images clés ; pistes visibles, muettes, solo, verrouillées ; vignettes et formes d'onde ; horloge commune, un lecteur par clip recalé sur elle ; aperçu sans antenne ; au programme : retouches hors antenne, Noir et Sécurité sans arrêter la lecture, fin au choix (image, noir, élément suivant) — le déroulé reste le conducteur | Vérifié sur la vraie sortie (écran virtuel) : instants, ordre, images clés, écart maximal mesuré entre lecteurs et horloge ; relance avec médias liés. Non vérifié : plusieurs vidéos simultanées en haute définition sur une machine modeste, sortie son réelle |
| Stabilisation du Studio : calques Noir, Sécurité, effacer texte, média, annonces et tout ; annonces en boucle par-dessus le programme ; chaque raccourci du direct vérifié au clavier, clavier rendu à la régie hors d'un champ ; état de lecture et temps restant dans le déroulé et au retour scène, notes de régie dans le déroulé ; service avec chant, passage, image, vidéo, annonce, séquence multipiste et présentation, chaque élément prévisualisé, mis en direct puis retour en arrière ; écran débranché puis rebranché pendant le direct ; relance après arrêt brutal et après fermeture normale ; fenêtre de 1180 × 720 à 1920 × 891 ; sortie à 1920 × 1080 et 1280 × 720 ; simulateurs signalés comme tels | Vérifié par l'autotest sur ce Mac avec deux écrans virtuels (débranchement simulé par la disparition d'un écran virtuel) — non vérifié : vrai câble débranché, écran 4K, autre Mac |
| Lyne Audience | Pas commencé |
| Connexion OBS WebSocket (lecture d'état) | Fait contre un **simulateur** — non certifié avec un vrai OBS |
| Windows | Code portable, **jamais compilé ni exécuté sur Windows** |
| Consoles audio, caméras, commandes de diffusion | Pas commencés |
| Assistant IA | Pas commencé (Phase 3) |

Lyne Studio peut préparer et conduire un service sur un Mac. Avant un usage en culte, il reste à l'essayer sur de vrais écrans, avec de vrais téléphones, et par un opérateur humain : voir les limites des comptes rendus.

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

Tests de Lyne Studio (36 suites, 416 cas, environ une minute) :

```bash
ctest --preset macos-debug
```

Autotest de bout en bout sur la vraie application, avec deux écrans virtuels et un simulateur OBS (65 essais, dont un parcours de la régie par de vrais clics ; environ huit minutes ; l'affichage peut clignoter et l'écran est rallumé s'il était en veille) :

```bash
tools/selftest-macos.sh
```

L'API Lyne Admin et son interface web sont facultatives et ne sont pas nécessaires pour projeter. Pour les essayer sur ce poste avec des données de démonstration (après installation de l'[API](services/api/README.md) et de l'[interface](apps/admin/README.md)) :

```bash
tools/dev-admin.sh --demo
```

Pour une première prise en main, importez les exemples de `samples/` (un chant, une « traduction » au texte fictif, des médias synthétiques) et suivez le [guide de régie](docs/utilisation.md).

## Organisation du dépôt

```
apps/
  studio/          Lyne Studio — régie native C++/Qt
    src/core         journal, raccourcis, archives ZIP, QR codes, signatures, état du poste
    src/data         modèle, base locale SQLite, bibliothèque, appareils jumelés, paquets .lyne-show
    src/content      thèmes, import des chants et des traductions, diapositives
    src/presentation document de service, session de direct, rendu
    src/outputs      écrans, sorties, retour scène, configuration
    src/media        test de décodage, lecteur du direct, import et conversion
    src/control      serveur de contrôle, identité TLS, serveur de la page Lyne Remote
    src/cloud        synchronisation avec Lyne Admin : clé du poste, client de l'API, moteur
    src/hardware     base des adaptateurs, ports série, adaptateur OBS
    src/app          façade appelée par l'interface
    src/selftest     autotest de bout en bout
    qml/             interface Qt Quick
    tests/           tests Qt Test
  remote/          Lyne Remote — télécommande web (PWA React + TypeScript)
  admin/           Lyne Admin — interface web de gestion (React + TypeScript)
  audience/        surface web — pas commencée
services/
  api/             API Lyne Admin — Django 5.2 + DRF, PostgreSQL
  ai/              transcription et suggestions — Phase 3
tools/
  simulators/      simulateur OBS, écran virtuel macOS
  selftest-macos.sh, sync-e2e.sh, admin-e2e.sh, dev-admin.sh, dev-postgres.sh, check-source.sh, make-samples.sh, make-bible-sample.py, make-bible-corpus.py, bible-bench.sh, make-pptx-sample.py, make-remote-icons.py
samples/           chant, « traduction » fictive et médias d'essai, sans contenu protégé
docs/              guides, architecture, formats, protocole, contrat de l'API, décisions, compatibilité, comptes rendus
```

## Documentation

- Comptes rendus : [Finalisation de Lyne Studio (P0 à P6)](docs/finalisation-studio-compte-rendu.md) · [Phase 2](docs/phase-2-compte-rendu.md) · [Phase 1](docs/phase-1-compte-rendu.md) · [Phase 0](docs/phase-0-compte-rendu.md)
- Phase 2 : [préparation technique](docs/phase-2/preparation-technique.md) · [décision sur le transport](docs/decisions/0001-transport-liaison-locale.md) · [décision sur les licences (Qt sous LGPL)](docs/decisions/0002-licence-qt-lgpl.md) · [protocole d'essai sur téléphones](docs/phase-2/essai-telephones.md)
- [Guide de régie](docs/utilisation.md) : préparer un service, régler les écrans, conduire le direct, télécommande
- [Installation et développement](docs/installation.md)
- [Architecture](docs/architecture.md)
- Formats : [service et diapositives](docs/formats/diapositive.md) · [paquet .lyne-show](docs/formats/lyne-show.md) · [chants](docs/formats/chant-texte.md) · [traductions bibliques](docs/formats/bible-json.md)
- [Protocole de contrôle local](docs/protocole-controle-local.md) · [Lyne Remote](apps/remote/README.md)
- [API Lyne Admin](services/api/README.md) · [contrat OpenAPI](docs/api/openapi.yaml) · [interface Lyne Admin](apps/admin/README.md) · [synchronisation de Lyne Studio](docs/synchronisation.md)
- [Matrice de compatibilité](docs/compatibilite/matrice.md)
- Mesures : [recherche biblique sur le corpus de référence](docs/performance/bible-recherche.md)

## Principes non négociables

- La projection ne dépend ni d'Internet, ni d'un compte cloud, ni de l'IA.
- Aucune compatibilité matérielle n'est annoncée sans essai : un simulateur prouve le logiciel, pas le matériel.
- Une commande qui échoue ou n'obtient pas de réponse est rapportée comme un échec, jamais comme un succès présumé.
- Chaque bouton affiché agit réellement, ou est grisé avec son explication.
- Une télécommande n'agit qu'après jumelage **et** approbation sur le poste, dans les limites de ses capacités.
- Sur le réseau, la liaison de contrôle est chiffrée ou fermée : pas de repli en clair, pas de certificat auto-signé à « accepter quand même ».
- Le cloud ne pilote jamais le direct : l'API ne contient aucune commande de régie, et rien de ce qui en vient ne remplace le service ouvert sans un geste de l'opérateur.
- Aucun secret (mot de passe, clé privée, signature, secret de jumelage, clé de diffusion) dans le journal, les exports ou le dépôt.
- Lyne ne fournit ni traduction biblique ni parole de chant : l'organisation importe ce qu'elle a le droit d'utiliser. Les contenus d'exemple sont originaux ou fictifs.
