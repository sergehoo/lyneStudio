# Architecture

État au terme de la Phase 0. Ce document décrit ce qui existe ; ce qui est seulement prévu est signalé comme tel.

## Vue d'ensemble

```
            ┌──────────────────────── poste de régie ────────────────────────┐
            │  Lyne Studio (C++20 / Qt 6)                                    │
            │                                                                │
            │   Interface QML ──► services C++ ──► fenêtres de sortie        │
            │                        │                                       │
            │        ┌───────────────┼──────────────────┐                    │
            │   état du direct   moteur média     adaptateurs matériels      │
            │        │                                   │                   │
            │   serveur de contrôle local (WebSocket)    └─► OBS, ports série│
            └────────────┬───────────────────────────────────────────────────┘
                         │ réseau local, jumelage obligatoire
              Lyne Remote (PWA) — Phase 1          Lyne Admin, Audience, API — Phase 2
```

Règle de base : tout ce qui est nécessaire pour avancer une diapositive vit dans le processus Lyne Studio. Le réseau, le cloud et l'IA sont des périphéries qui peuvent tomber sans toucher à la projection.

## Lyne Studio

Le moteur est une bibliothèque statique (`lyne_studio_core`) que relient l'application, les tests et les outils. L'interface QML ne contient aucune logique métier : elle affiche des propriétés et appelle des méthodes des services C++, enregistrés comme singletons du module QML `Lyne.Backend`.

| Module | Rôle | Fichiers clés |
| --- | --- | --- |
| `core` | Journal technique (mémoire + fichier), version | `Journal`, `AppInfo` |
| `outputs` | Écrans détectés, décision de routage, fenêtre de sortie, enveloppe native de fenêtre | `ScreenManager`, `OutputRouting`, `OutputController`, `NativeWindowTools` |
| `presentation` | État du direct : diapositive courante, mode de contenu, noir, sécurité | `LiveState` |
| `media` | Capacités déclarées, test de décodage, lecteur du direct, inspection native des fichiers | `MediaCapabilities`, `MediaProbe`, `MediaEngine`, `MediaLab`, `NativeMediaInspector` |
| `control` | Serveur de contrôle local | `LocalControlServer` |
| `hardware` | Base des adaptateurs, ports série, OBS | `DeviceAdapter`, `SerialPortScanner`, `encoders/ObsWebSocketAdapter` |
| `selftest` | Autotest de bout en bout intégré à l'application | `SelfTest` |

### Sortie et écrans

- `ScreenManager` reflète `QGuiApplication::screens()` et donne à chaque écran une **clé stable** (nom, constructeur, modèle, numéro de série) qui survit à un débranchement.
- `OutputRouting` est une machine à états pure, sans dépendance graphique, donc testable : `Idle → Active → TargetLost → Active`. Elle n'oublie la cible que si l'opérateur ferme lui-même la sortie.
- `OutputController` crée et détruit la fenêtre de sortie. Quand l'écran cible disparaît, la fenêtre est détruite immédiatement (sinon le système la déplacerait sur l'écran de l'opérateur) ; quand il revient, elle est recréée après 400 ms. Le contenu n'est jamais touché : il vit dans `LiveState` et `MediaEngine`.
- Après chaque ouverture, le contrôleur **vérifie le placement** : si la fenêtre n'est pas sur l'écran demandé, elle est refermée et l'erreur est affichée. Mieux vaut pas de sortie qu'une sortie au mauvais endroit.

Trois modes de sortie existent, comparés pendant la Phase 0 :

| Mode | Mécanisme | Constat |
| --- | --- | --- |
| Fenêtre de test | Fenêtre ordinaire 960 × 540 | Pour travailler sur un seul écran |
| Plein écran sans bordure | Fenêtre sans bordure aux dimensions de l'écran, élevée au niveau « économiseur d'écran » par `NativeWindowTools` | Placement exact à chaque essai — **mode retenu** |
| Plein écran système | `QWindow::showFullScreen()` | macOS a choisi le mauvais écran 1 fois sur 3 avant correctif ; déconseillé |

### Rendu

`SlideSurface.qml` dessine une scène de référence 1920 × 1080 mise à l'échelle. La même surface sert à la sortie publique et aux aperçus de régie, si bien que l'aperçu « EN DIRECT » est par construction ce que voit l'assemblée. Noir et diapositive de sécurité sont des calques posés au-dessus du contenu : les retirer restaure exactement l'état précédent.

### Média

- `MediaProbe` teste réellement un fichier avant qu'il soit proposé au direct : images décodées pour une vidéo, tampon décodé pour un fichier audio, image chargée pour une image fixe. Absent, vide, corrompu ou non pris en charge : refus avec motif.
- `MediaEngine` est le lecteur du direct. Un seul décodage alimente toutes les vues : les images reçues sur une surface maîtresse sont redistribuées à chaque surface inscrite (sortie, aperçu, plus tard retour scène). **Chaque média chargé reçoit un lecteur neuf** : avec Qt 6.12 et le backend AVFoundation, un lecteur réutilisé après la fin naturelle d'un clip jouait le média suivant sans livrer d'images.
- `NativeMediaInspector` interroge AVFoundation et VideoToolbox pour obtenir ce que Qt ne donne pas avec ce backend : codec, cadence, disponibilité du décodage matériel. Hors macOS, il renvoie « non identifié ».

Limite connue : la redistribution des images passe par le fil principal et par la mémoire centrale (pas de chemin « zéro copie » vers le GPU). Suffisant pour du 720p à 30 i/s mesuré ici ; à mesurer en 1080p60 et 4K sur une machine de référence avant d'optimiser.

### Adaptateurs matériels

`DeviceAdapter` fixe le contrat commun : état de connexion, dernière erreur, latence, **capacités réellement constatées** et **niveau de certification** (`Validé`, `Compatible protocole`, `Non pris en charge`, `Simulateur — non certifié`). Une commande absente des capacités ne doit pas être proposée à l'opérateur.

Seul adaptateur écrit : `ObsWebSocketAdapter` (obs-websocket 5, RPC v1), en lecture seule. Il distingue les capacités vérifiées (lecture d'état réussie) des capacités seulement annoncées par l'instance. Les interfaces par catégorie (console audio, caméra, commutateur, capture, LED) et le gestionnaire d'adaptateurs avec découverte sont à écrire en Phase 2, quand les modèles pilotes seront choisis.

### Contrôle local

Voir [protocole-controle-local.md](protocole-controle-local.md). Le serveur agit sur `LiveState` par les mêmes méthodes que l'interface ; chaque commande renvoie son résultat réel et l'état est diffusé à toutes les télécommandes jumelées.

### Enveloppes natives

Deux fichiers Objective-C++ isolent ce que Qt ne couvre pas sur macOS ; chacun a un pendant neutre pour les autres plateformes :

- `NativeWindowTools_mac.mm` : niveau de fenêtre et comportement d'espaces de la sortie ;
- `NativeMediaInspector_mac.mm` : codec, cadence, décodage matériel.

## Simulateurs

| Outil | Sert à | Limite |
| --- | --- | --- |
| `lyne-obs-sim` | Essayer l'adaptateur OBS sans OBS ; tests de pannes (silence, mauvais mot de passe, coupure) | Écrit d'après la spécification publique : ne certifie pas la compatibilité avec un OBS réel |
| `lyne-virtual-display` | Simuler un second écran, son débranchement et son retour | macOS seulement ; s'appuie sur `CGVirtualDisplay`, interface non documentée d'Apple ; outil de développement, jamais livré |

## Prévu, pas encore réalisé

| Élément | Phase | Technologie décidée |
| --- | --- | --- |
| Services, déroulé, chants, Bible importée, éditeur, thèmes, stockage SQLite, format `.lyne-show`, retour scène, mode répétition, récupération après fermeture inattendue | 1 | C++/Qt, SQLite |
| Lyne Remote (PWA sur le réseau local) | 1 | React + TypeScript |
| Adaptateurs console audio, caméra/commutateur, commandes de diffusion OBS | 2 | Selon les modèles pilotes |
| Lyne Admin, Lyne Audience, API, synchronisation | 2 | React + TypeScript, Django 5.2 LTS + DRF, PostgreSQL |
| Transcription, suggestions, sous-titres | 3 | Service Python séparé, fournisseurs interchangeables |
