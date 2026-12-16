# Installation et développement

Quatre composants existent aujourd'hui : **Lyne Studio** (régie native), **Lyne Remote** (télécommande web, servie par Lyne Studio), l'**API Lyne Admin** (service Django) et son **interface web**. Les deux derniers sont facultatifs : ils ne sont pas nécessaires pour projeter. Lyne Audience et le service IA ne sont pas commencés.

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

### Réception d'un téléphone en SRT (facultatif)

Pour qu'un téléphone envoie sa caméra ou son écran sur le réseau local (SRT), Lyne a besoin de FFmpeg en version LGPL et de libsrt. Ce script télécharge leurs sources officielles (FFmpeg 8.1.1, 11,7 Mo ; libsrt 1.5.7, 1,8 Mo), vérifie leurs empreintes, et les construit hors du dépôt, dans `~/Library/Caches/LyneStudio/media-deps` (quelques minutes ; OpenSSL de Homebrew requis) :

```bash
tools/build-media-deps.sh
```

Sans cette étape, Lyne Studio se compile et fonctionne ; la carte « Téléphone » de l'espace Régie dit alors que la réception SRT n'est pas incluse. Après l'avoir lancée, reconfigurer CMake (`cmake --preset macos-debug`) pour qu'il la trouve.

### Passerelle vidéo de Lyne Broadcast (facultatif)

Pour recevoir l'image des téléphones appairés avec l'application Lyne Broadcast, Lyne lance MediaMTX (licence MIT). Ce script télécharge l'archive officielle pour ce Mac (v1.22.1, environ 28 Mo, depuis les publications GitHub de bluenviron/mediamtx), vérifie son empreinte avec le fichier d'empreintes de la même publication, et la range dans `~/Library/Caches/LyneStudio/media-deps/mediamtx` (la réception SRT ci-dessus est aussi nécessaire) :

```bash
tools/fetch-mediamtx.sh
```

Sans cette étape, les téléphones s'appairent, mais la fenêtre Lyne Broadcast dit que la passerelle est absente et leur image ne peut pas arriver.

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
| `--selftest-phase interface` | Avec `--selftest` : seulement le parcours de la régie par de vrais clics (créer un service, organiser le déroulé, envoyer en direct, Noir, Sécurité, vidéo, fenêtre étroite), avec le relevé des libellés coupés et des commandes grisées sans explication |
| `--check-display-awake <secondes>` | Garde les écrans allumés comme pendant un direct, puis dit en JSON si l'écran est resté allumé au-delà de son délai de veille. À lancer sans toucher au clavier ni à la souris, pendant plus longtemps que ce délai |

Traces de mise au point du lecteur : `QT_LOGGING_RULES="lyne.media.debug=true"`.

### Tester

Tests de Lyne Studio (Qt Test, 43 suites, 445 cas, plus un garde-fou sur le code source ; environ une minute) :

```bash
ctest --preset macos-debug
```

Mesure de la recherche biblique sur le corpus de référence (environ une demi-minute, après `cmake --build --preset macos-release`) ; le corpus est régénéré à l'identique, puis le rapport [docs/performance/bible-recherche.md](performance/bible-recherche.md) est réécrit :

```bash
tools/bible-bench.sh
```

Tests de Lyne Remote (36 cas, exécutés directement par Node) :

```bash
cd apps/remote && pnpm test
```

Essais de bout en bout de la télécommande contre le vrai serveur de contrôle : un parcours sur ce poste, un parcours en liaison chiffrée avec une autorité de test créée par `openssl` (demande que Lyne Studio soit compilé, pour l'hôte d'essai `lyne-control-testhost`) :

```bash
cd apps/remote && pnpm e2e
```

Bout en bout de la synchronisation avec Lyne Admin : deux postes du vrai moteur, puis la vraie application, contre la vraie API lancée sur ce poste ; de vrais fichiers médias y voyagent (demande l'API installée, voir plus bas ; base jetable, compte d'essai au mot de passe aléatoire, rien ne touche à vos données) :

```bash
tools/sync-e2e.sh
```

Autotest complet de Lyne Studio (vraie application, deux écrans virtuels, simulateur OBS, débranchement simulé, puis arrêt brutal — le programme est tué sans fermeture propre — et relance, puis fermeture normale et nouvelle relance) :

```bash
tools/selftest-macos.sh
```

L'autotest (71 essais, dont deux « non essayés » : sans API d'essai, et la caméra réelle tant que macOS n'a pas donné son accord) dure environ huit minutes ; sa dernière partie parcourt la régie par de vrais clics de souris (pendant ce parcours, la fenêtre d'essai n'écoute plus la souris ni le clavier réels). Il rallume l'écran s'il est en veille et le garde allumé, ouvre brièvement des fenêtres et fait apparaître puis disparaître deux écrans virtuels : l'affichage peut clignoter. Il travaille dans sa propre bibliothèque, jamais dans celle du compte. Résultats dans `out/autotest/` : captures PNG, `rapport.json`, et `redemarrage/` pour la phase de relance.

### Livrer Lyne Studio (application autonome et image disque)

```bash
tools/package-macos.sh
```

Le script compile la version de publication, puis produit dans `build/dist/` une application **« Lyne Studio.app » autonome** et son image disque **`Lyne-Studio-<version>-macOS-arm64.dmg`** (glisser l'application vers *Applications*) :

- Qt (bibliothèques, greffons, modules QML), FFmpeg et libsrt (réception SRT), OpenSSL et MediaMTX (passerelle de Lyne Broadcast) sont copiés dans l'application ; Lyne prend MediaMTX dans ses ressources ;
- seuls les modules QML que Lyne importe sont gardés ; **aucun composant sous GPL seulement** (Qt Quick Timeline, Qt Quick 3D) : le script s'arrête s'il en trouve un (décision 0002) ;
- les licences des composants tiers sont dans `Contents/Resources/licences` (et « Composants tiers.txt » dans l'image disque) ; les bibliothèques LGPL restent des bibliothèques dynamiques, remplaçables ;
- vérifications : aucun binaire de l'application ne renvoie hors d'elle (`build/dist/verification.txt`) ; lancée, elle ne charge rien hors d'elle et du système (vérifié avec `DYLD_PRINT_LIBRARIES`) ; l'autotest tourne sur elle : `LYNE_APP="$PWD/build/dist/Lyne Studio.app/Contents/MacOS/lyne-studio" tools/selftest-macos.sh out/selftest-paquet`.

**Limites actuelles** (phase B) :

- **version de macOS** : l'application exige la version de macOS pour laquelle ses composants ont été compilés (le rapport l'écrit ; Qt de Homebrew compile pour le système du poste : macOS 27 sur le poste de développement). Pour des macOS plus anciens et les Mac Intel, il faut le Qt de l'installateur officiel ;
- **signature** : signature « ad hoc » seulement, sans notarisation. Au premier lancement, macOS refuse d'ouvrir une application téléchargée : Réglages Système › Confidentialité et sécurité › « Ouvrir quand même » (une fois). La signature Developer ID et la notarisation demandent le compte Apple de l'éditeur ;
- **conversion de médias** : la commande `ffmpeg` (construction GPL de Homebrew) n'est pas livrée ; sans elle, Lyne dit que la conversion n'est pas disponible.

### Essayer à la main sans matériel

Simulateur OBS (puis onglet **OBS** de Lyne Studio, adresse `127.0.0.1`, port `4455`) :

```bash
build/macos-debug/tools/simulators/lyne-obs-sim --port 4455 --password essai
```

Écran virtuel (apparaît dans la liste des écrans ; `Ctrl+C` équivaut à débrancher le câble) :

```bash
build/macos-debug/tools/simulators/lyne-virtual-display --name "Lyne Sim LED" --width 1920 --height 1080 --hz 60
```

Télécommande sans téléphone : dans Lyne Studio, ouvrez **Télécommande**, démarrez le serveur sans l'ouvrir au réseau, puis ouvrez dans un navigateur du poste l'adresse affichée (`http://127.0.0.1:48621/`), saisissez le code de secours et approuvez la demande qui apparaît sur le poste.

Contenus d'exemple à importer : `samples/chants/chant-exemple.txt`, `samples/bible/exemple.lyne-bible.json` (texte fictif), `samples/media/`.

### Points d'attention constatés

- **Avertissements à l'édition de liens** (« building for macOS-26.4, but linking with dylib … built for newer version 27.0 ») : le SDK de Xcode 26.4 est plus ancien que le système 27.2 pour lequel Homebrew a compilé Qt. Sans effet constaté à l'exécution. Disparaît avec un Xcode à jour ou avec les binaires officiels de Qt.
- **Backend multimédia** : le Qt de Homebrew ne livre que le backend AVFoundation (`libdarwinmediaplugin`), pas le backend FFmpeg des binaires officiels de Qt. Les formats lisibles sont donc ceux du système (pas de WebM/VP9, par exemple). Voir la [matrice de compatibilité](compatibilite/matrice.md).
- **Tests de décodage** : ils ont besoin de la plateforme graphique réelle (AVFoundation ne fonctionne pas avec `QT_QPA_PLATFORM=offscreen`). `ctest` s'en charge ; sur une machine sans session graphique (intégration continue sans écran), `tst_media_probe` échouera.
- **Veille de l'écran** : constaté le 10 décembre 2026 — écran du Mac éteint, le système ne livre plus aucune image vidéo décodée. Depuis, **Lyne Studio garde les écrans allumés tant qu'une sortie est ouverte ou qu'un service est à l'antenne**, et les rallume s'ils étaient en veille à ce moment-là. Mesuré sur le poste de référence : écran du MacBook en veille au départ, rallumé à la demande (confirmé par le journal d'alimentation du système), puis resté allumé cinq minutes sans aucun geste, alors que son délai de veille est de deux minutes. Pour refaire la mesure sur un autre Mac, sans toucher au clavier ni à la souris pendant ce temps :

```bash
build/macos-debug/apps/studio/lyne-studio.app/Contents/MacOS/lyne-studio --check-display-awake 300
```

  Au repos (aucune sortie, aucun direct), le Mac garde sa veille habituelle : importer une vidéo écran éteint échoue encore, mais le message le dit. Non vérifié : un écran externe réel, l'économiseur d'écran, le verrouillage de session, le capot fermé, un direct de plusieurs heures. Par prudence, réglez tout de même la veille de l'écran sur « Jamais » sur un Mac de régie. L'autotest et les scripts d'essai gardent eux aussi l'écran allumé.
- **Clé du poste et Trousseau** : relié à Lyne Admin, le poste garde sa clé dans le Trousseau de la session. L'application n'étant pas signée, macOS peut redemander l'accès à cette clé après chaque recompilation. Les tests et l'autotest n'écrivent jamais dans ce Trousseau : ils utilisent un trousseau à part, dans un dossier temporaire.
- **Données du poste** : `~/Library/Application Support/Lyne Presenter/Lyne Studio/` — `bibliotheque/` (base `lyne-studio.sqlite` et dossier `medias/`) et `journaux/`.
- **Télécommande sur le réseau local** : elle exige un certificat TLS valide pour le nom DNS du poste, émis par une autorité que les téléphones reconnaissent ; Lyne refuse un certificat auto-signé. Marche à suivre et inconnues : [protocole d'essai sur téléphones](phase-2/essai-telephones.md) et [décision 0001](decisions/0001-transport-liaison-locale.md). Au premier démarrage du serveur ouvert au réseau, macOS peut demander d'autoriser les connexions entrantes pour Lyne Studio ; cette étape n'a pas été rencontrée, tous les essais ayant été faits sur le poste lui-même.
- **`openssl`** (présent sur macOS) sert aux tests de la liaison chiffrée, pour fabriquer une autorité de test jetable. Sans lui, ces tests sont marqués « non essayés ».

## API Lyne Admin (facultatif)

Vérifiée sur le même poste avec Python 3.12, Django 5.2.20 et PostgreSQL 16.13 ; **jamais déployée**.

Prérequis : Python 3.12, [uv](https://docs.astral.sh/uv/) et PostgreSQL 16 (les exécutables sont cherchés dans l'installation Homebrew `postgresql@16`, ou à l'emplacement donné par `LYNE_PG_BIN`).

```bash
cd services/api && uv venv --python 3.12 .venv && uv pip install --python .venv/bin/python -r requirements.lock
```

Base de développement privée au dépôt (`build/pg/`, sans écoute réseau, sans mot de passe : à ne jamais utiliser ailleurs que sur un poste de développement) :

```bash
tools/dev-postgres.sh start
```

Essais de l'API (77 cas) :

```bash
cd services/api && LYNE_ALLOW_DEV_KEY=1 .venv/bin/python manage.py test core
```

```bash
tools/dev-postgres.sh stop
```

Migrations, création d'un compte, serveur de développement et réglages de production : [services/api/README.md](../services/api/README.md).

### Interface Lyne Admin

Mêmes outils que Lyne Remote (Node et pnpm) :

```bash
cd apps/admin && pnpm install
```

Tout lancer sur ce poste — base de développement, API et interface — avec des données de démonstration (base jetable ; comptes fictifs et mot de passe aléatoire écrits dans `build/demo-comptes.txt`) :

```bash
tools/dev-admin.sh --demo
```

Puis ouvrir `http://127.0.0.1:5174`. `--demo` **recrée** la base à chaque lancement. Après un arrêt (fermeture de l'application, redémarrage du poste), `tools/dev-admin.sh --reprise` relance la démonstration telle qu'elle a été laissée : mêmes comptes, même mot de passe, mêmes postes reliés, mêmes médias.

Essais (17 cas, sans serveur), puis bout en bout contre la vraie API (10 parcours) :

```bash
cd apps/admin && pnpm test
```

```bash
tools/admin-e2e.sh
```

Détails et limites : [apps/admin/README.md](../apps/admin/README.md).

## Windows — non vérifié

Le code n'utilise que des API Qt portables, plus trois enveloppes natives qui ont une implémentation neutre hors macOS (`NativeWindowTools_generic.cpp`, `NativeMediaInspector_generic.cpp`, `EcdsaP256_generic.cpp`). **Il n'a jamais été compilé ni exécuté sur Windows.** Les indications ci-dessous sont un point de départ, pas une procédure validée.

- Installer Qt 6.8+ (MSVC 2022, 64 bits) avec les modules Multimedia, Serial Port et WebSockets, ainsi que CMake et Ninja.
- Configurer en indiquant où se trouve Qt :

```bash
cmake --preset windows-release -DCMAKE_PREFIX_PATH=C:/Qt/6.8.0/msvc2022_64
```

```bash
cmake --build --preset windows-release
```

Le portage n'a été fait ni pendant la Phase 1 ni pendant la Phase 2 (aucun poste Windows disponible). À prévoir :

- écrire la vérification des signatures ECDSA P-256 avec la bibliothèque du système (CNG) : tant qu'elle manque, **la télécommande reste fermée sous Windows**, par sûreté ;
- écrire le magasin de la clé du poste (CNG, clé non exportable) : tant qu'il manque, **la synchronisation avec Lyne Admin reste indisponible sous Windows** ;
- protéger la clé privée TLS du poste (DPAPI ou magasin de certificats) ;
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
- **Dépendances de Lyne Admin (interface)** : les mêmes que Lyne Remote, rien de plus.
- **Dépendances de l'API** : Django, Django REST Framework et drf-spectacular sont sous licence BSD, `cryptography` sous Apache-2.0 ou BSD ; **psycopg est sous LGPL-3.0**, à examiner selon le mode de diffusion du service. L'inventaire complet de `requirements.lock` n'a pas été fait.
- **OpenSSL** (liaison chiffrée, par l'intermédiaire de Qt) : licence Apache-2.0 ; à mentionner dans les notices.
- **SDK constructeurs** (NDI, cartes de capture, processeurs LED) : conditions de licence et de distribution à vérifier avant intégration, comme l'exige le cahier des charges.
