# Architecture

État au terme de la Phase 1. Ce document décrit ce qui existe ; ce qui est seulement prévu est signalé comme tel.

## Vue d'ensemble

```
        ┌────────────────────────────── poste de régie ──────────────────────────────┐
        │  Lyne Studio (C++20 / Qt 6)                                                │
        │                                                                            │
        │   Interface QML ──► façade ──► document de service ──► base locale SQLite  │
        │        │                              │                 + dossier de médias│
        │        │                        session de direct                          │
        │        │                    ┌─────────┼──────────┐                         │
        │   fenêtres de sortie ◄── rendu   moteur média   serveur de contrôle        │
        │   (Assemblée, retour scène)                      + page Lyne Remote (HTTP) │
        │                                                                            │
        │   adaptateurs matériels ──► OBS (lecture), ports série                     │
        └─────────────────────────────────────────┬──────────────────────────────────┘
                                                  │ réseau local, jumelage confirmé sur le poste
                              Lyne Remote (PWA React/TypeScript, servie par le poste)

                    Lyne Admin, Lyne Audience, API cloud — Phase 2      Service IA — Phase 3
```

Règle de base : tout ce qui est nécessaire pour avancer une diapositive vit dans le processus Lyne Studio et sur le disque du poste. Le réseau, la télécommande, le cloud et l'IA sont des périphéries qui peuvent tomber sans toucher à la projection.

## Lyne Studio

Le moteur est une bibliothèque statique (`lyne_studio_core`) que relient l'application, les tests et les outils. L'interface QML ne contient pas de logique métier : elle affiche des propriétés et appelle des méthodes d'objets C++ enregistrés comme singletons du module QML `Lyne.Backend`.

| Module | Rôle | Classes principales |
| --- | --- | --- |
| `core` | Journal, version, recherche sans accents, modèles de liste, état du poste, raccourcis, archives ZIP, QR codes | `Journal`, `AppInfo`, `TextUtils`, `VariantListModel`, `SystemMonitor`, `ShortcutSettings`, `ZipStore`, `QrCode` |
| `data` | Modèle, base locale, bibliothèque, paquets `.lyne-show` | `Model`, `Database`, `Library`, `ShowPackage` |
| `content` | Thèmes intégrés, import des chants et des traductions, fabrication des diapositives | `BuiltinThemes`, `SongParser`, `Bible`, `SlideBuilder` |
| `presentation` | Document de service avec annulation, session de direct, résolution d'une diapositive en image à dessiner | `ServiceDocument`, `LiveSession`, `SlideResolver` |
| `outputs` | Écrans, routage, fenêtres de sortie, retour scène, configuration des écrans | `ScreenManager`, `OutputRouting`, `OutputController`, `StageDisplay`, `ScreenConfig`, `NativeWindowTools` |
| `media` | Capacités du poste, test de décodage, lecteur du direct, import et conversion | `MediaCapabilities`, `MediaProbe`, `MediaEngine`, `MediaImporter`, `NativeMediaInspector` |
| `control` | Serveur de contrôle, serveur HTTP de Lyne Remote, QR code pour l'interface | `LocalControlServer`, `RemoteHttpServer`, `QrImageProvider` |
| `hardware` | Base des adaptateurs, ports série, OBS | `DeviceAdapter`, `SerialPortScanner`, `encoders/ObsWebSocketAdapter` |
| `app` | Façade appelée par l'interface | `StudioController` |
| `selftest` | Autotest de bout en bout intégré à l'application | `SelfTest` |

### Données

- **Base locale** SQLite (`lyne-studio.sqlite`) : mode WAL, écriture synchrone complète, schéma versionné par `PRAGMA user_version`. Une migration commence par une copie de sauvegarde ; une base plus récente que l'application est refusée sans être touchée.
- **Bibliothèque** (`Library`) : réglages, thèmes, médias, chants, traductions et versets, services. Chaque contenu importé garde sa provenance, sa licence et son statut de droits.
- **Service** : un document JSON par service, avec un numéro de révision ([format](formats/diapositive.md)). Les diapositives d'un chant ou d'un passage sont copiées dans le service à l'ajout.
- **Médias** : par défaut copiés dans le dossier géré de la bibliothèque ; un fichier laissé à sa place d'origine peut être « relié » s'il est déplacé.

### Document de service et annulation

`ServiceDocument` est le seul point d'écriture d'un service. Chaque modification enregistre d'abord une copie de l'état (annulation et rétablissement sur cent niveaux), puis écrit le service dans la base : il n'y a pas de bouton « Enregistrer », et une fermeture inattendue ne perd que l'action en cours. Supprimer un élément ou une diapositive est annulable, et l'interface demande confirmation.

### Session de direct

`LiveSession` distingue trois repères, qui ne se confondent jamais :

| Repère | Sens |
| --- | --- |
| **Programme** | Ce que montrent les sorties publiques |
| **Pointeur** | La position de l'opérateur dans le déroulé (« Suivant » part de là) |
| **Sélection** | Ce que l'opérateur regarde ou modifie |

En direct, le programme suit le pointeur. En **mode répétition**, le pointeur avance sans que le programme change. Noir, sécurité, « effacer texte » et « effacer média » sont des états posés par-dessus le programme : les retirer restaure exactement l'image précédente. La position est mémorisée à chaque pas ; au redémarrage, le dernier service se rouvre et la reprise est **proposée**, jamais appliquée d'office.

### Rendu

Une diapositive stockée décrit un contenu, pas une image. `SlideResolver` la combine avec le style du thème pour produire une description prête à dessiner (fond, bandeau, objets placés et stylés, médias résolus ou signalés manquants). `SlideLayer.qml` dessine cette description sur une scène de référence de 1920 × 1080 mise à l'échelle. La même description sert à la sortie Assemblée, aux aperçus de régie et au retour scène : l'aperçu « EN DIRECT » est par construction ce que voit l'assemblée.

### Sorties et écrans

- `ScreenManager` reflète les écrans du système et donne à chacun une **clé stable** qui survit à un débranchement.
- `OutputRouting` est une machine à états sans dépendance graphique : `Idle → Active → TargetLost → Active`. Elle n'oublie la cible que si l'opérateur ferme lui-même la sortie.
- `OutputController` (un par rôle : Assemblée, retour scène, test) crée et détruit la fenêtre. Quand l'écran cible disparaît, la fenêtre est détruite aussitôt (sinon le système la déplacerait sur l'écran de l'opérateur) ; quand il revient, elle est recréée après 400 ms. Après chaque ouverture, le placement est vérifié : une fenêtre mal placée est refermée et l'erreur affichée.
- `ScreenConfig` attribue un rôle à chaque écran, applique, annule, restaure la configuration précédente et la rétablit au lancement.
- `StageDisplay` règle le contenu du retour scène (courante, suivante, notes, horloge, minuterie, miroir, message privé).

Sur macOS, la sortie publique est une fenêtre sans bordure aux dimensions de l'écran, élevée au niveau « économiseur d'écran » : c'est le seul mode qui s'est placé correctement à chaque essai. Le plein écran du système a choisi le mauvais écran une fois sur trois pendant la Phase 0.

### Média

- `MediaProbe` teste réellement un fichier avant qu'il soit proposé au direct. Absent, vide, corrompu ou non pris en charge : refus avec motif.
- `MediaImporter` enchaîne test, copie dans la bibliothèque et enregistrement ; si le format n'est pas lisible et que `ffmpeg` est présent sur le poste, il propose une conversion hors direct en H.264/AAC, en conservant l'original.
- `MediaEngine` est le lecteur du direct. Un seul décodage alimente toutes les vues (sortie, aperçus, retour scène). Chaque média chargé reçoit un lecteur neuf : avec Qt 6.12 et le backend AVFoundation, un lecteur réutilisé après la fin d'un clip jouait le suivant sans livrer d'images.
- `NativeMediaInspector` interroge AVFoundation et VideoToolbox pour le codec, la cadence et le décodage matériel, que Qt ne donne pas avec ce backend.

Limite connue : les images passent par le fil principal et la mémoire centrale (pas de chemin « zéro copie »). Mesuré suffisant en 720p à 30 i/s ; 1080p60 et 4K restent à mesurer.

### Contrôle local et télécommande

Voir [protocole-controle-local.md](protocole-controle-local.md).

- `LocalControlServer` (WebSocket) agit sur `LiveSession` et `MediaEngine` par les mêmes méthodes que l'interface. Jumelage par code à usage unique **puis confirmation sur le poste** avec attribution d'un rôle ; chaque commande est filtrée par le rôle, renvoie son résultat réel et est journalisée ; l'état est diffusé à toutes les sessions.
- `RemoteHttpServer` sert la PWA compilée, copiée dans l'application à la compilation. Il ne reçoit aucune commande.
- `QrCode` génère le QR code de jumelage sur le poste ; les tests le font relire par le décodeur du système.

### Adaptateurs matériels

`DeviceAdapter` fixe le contrat commun : état de connexion, dernière erreur, latence, **capacités réellement constatées** et **niveau de certification** (`Validé`, `Compatible protocole`, `Non pris en charge`, `Simulateur — non certifié`). Seul adaptateur écrit : `ObsWebSocketAdapter` (obs-websocket 5), en lecture seule. Les interfaces par catégorie (console audio, caméra, commutateur, capture, LED) viendront en Phase 2 avec les modèles pilotes.

### Enveloppes natives

Deux fichiers Objective-C++ isolent ce que Qt ne couvre pas sur macOS ; chacun a un pendant neutre pour les autres plateformes : `NativeWindowTools_mac.mm` (niveau de fenêtre de la sortie) et `NativeMediaInspector_mac.mm` (codec, cadence, décodage matériel).

## Lyne Remote

PWA React + TypeScript (`apps/remote`), compilée par Vite en fichiers statiques. Le client du protocole (`connection.ts`) est indépendant de React et du navigateur : il s'essaie sous Node avec une socket et une horloge factices, et contre le vrai serveur par l'hôte d'essai `lyne-control-testhost`. L'interface ne fait qu'afficher son état. Détails : [apps/remote/README.md](../apps/remote/README.md).

## Formats

| Format | Document |
| --- | --- |
| Service, diapositive, thème | [formats/diapositive.md](formats/diapositive.md) |
| Paquet exportable | [formats/lyne-show.md](formats/lyne-show.md) |
| Import de chants | [formats/chant-texte.md](formats/chant-texte.md) |
| Import de traductions bibliques | [formats/bible-json.md](formats/bible-json.md) |

## Outils de développement

| Outil | Sert à | Limite |
| --- | --- | --- |
| `lyne-obs-sim` | Essayer l'adaptateur OBS sans OBS ; pannes (silence, mauvais mot de passe, coupure) | Écrit d'après la spécification publique : ne certifie pas la compatibilité avec un OBS réel |
| `lyne-virtual-display` | Simuler des écrans, leur débranchement et leur retour | macOS seulement ; s'appuie sur `CGVirtualDisplay`, interface non documentée d'Apple ; jamais livré |
| `lyne-control-testhost` | Vrai serveur de contrôle avec un service d'exemple, pilotable par script | Boucle locale uniquement ; jamais livré |

## Prévu, pas encore réalisé

| Élément | Phase | Technologie décidée |
| --- | --- | --- |
| Adaptateurs console audio, caméra/commutateur, commandes de diffusion OBS | 2 | Selon les modèles pilotes |
| Lyne Admin, Lyne Audience, API, comptes, synchronisation avec gestion des conflits | 2 | React + TypeScript, Django 5.2 LTS + DRF, PostgreSQL |
| Chiffrement de la liaison locale, appareils jumelés persistants | 2 | À décider |
| Transcription, suggestions, sous-titres | 3 | Service Python séparé, fournisseurs interchangeables |
| Portage Windows | À planifier | Mêmes sources ; enveloppes natives à écrire |
