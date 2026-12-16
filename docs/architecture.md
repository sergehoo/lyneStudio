# Architecture

État après les étapes 2.1 à 2.4 de la Phase 2, le client de synchronisation de Lyne Studio et l'interface Lyne Admin. Ce document décrit ce qui existe ; ce qui est seulement prévu est signalé comme tel.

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
        │   (Assemblée, retour scène)                      + page Lyne Remote        │
        │                                                                            │
        │   adaptateurs matériels ──► OBS (lecture), ports série                     │
        └─────────────────────────────────────────┬──────────────────────────────────┘
                                                  │ réseau local en WSS/HTTPS uniquement,
                                                  │ appareil approuvé sur le poste
                              Lyne Remote (PWA React/TypeScript, servie par le poste)

        API Lyne Admin (Django, PostgreSQL) — hors du chemin du direct ; Lyne Studio s'y synchronise
        à la demande, par requêtes HTTPS signées
        Lyne Admin (interface web React/TypeScript) — au-dessus de l'API, session de membre
        Lyne Audience — à venir                                                  Service IA — Phase 3
```

Règle de base : tout ce qui est nécessaire pour avancer une diapositive vit dans le processus Lyne Studio et sur le disque du poste. Le réseau, la télécommande, le cloud et l'IA sont des périphéries qui peuvent tomber sans toucher à la projection.

## Lyne Studio

Le moteur est une bibliothèque statique (`lyne_studio_core`) que relient l'application, les tests et les outils. L'interface QML ne contient pas de logique métier : elle affiche des propriétés et appelle des méthodes d'objets C++ enregistrés comme singletons du module QML `Lyne.Backend`.

| Module | Rôle | Classes principales |
| --- | --- | --- |
| `core` | Journal, version, recherche sans accents, modèles de liste, état du poste, raccourcis, archives ZIP, QR codes, retard du fil principal | `Journal`, `AppInfo`, `TextUtils`, `VariantListModel`, `SystemMonitor`, `ShortcutSettings`, `ZipStore`, `QrCode`, `MainThreadWatchdog` |
| `data` | Modèle, base locale, bibliothèque, paquets `.lyne-show` | `Model`, `Database`, `Library`, `ShowPackage` |
| `content` | Thèmes intégrés, import des chants et des traductions, fabrication des diapositives, texte mis en forme par parties | `BuiltinThemes`, `SongParser`, `Bible`, `SlideBuilder`, `RichText` |
| `presentation` | Document de service avec annulation, session de direct, résolution d'une diapositive en image à dessiner, mesure du texte tel que la sortie le dessine | `ServiceDocument`, `LiveSession`, `SlideResolver`, `TextFit` |
| `outputs` | Écrans, routage, fenêtres de sortie, image réelle des sorties, retour scène, configuration des écrans | `ScreenManager`, `OutputRouting`, `OutputController`, `OutputTap`, `OutputMirror`, `StageDisplay`, `ScreenConfig`, `NativeWindowTools`, `FrameClock` (cadence mesurée de chaque fenêtre) |
| `media` | Capacités du poste, test de décodage, lecteur du direct, import et conversion | `MediaCapabilities`, `MediaProbe`, `MediaEngine`, `MediaImporter`, `NativeMediaInspector` |
| `control` | Serveur de contrôle, serveur HTTP de Lyne Remote, QR code pour l'interface | `LocalControlServer`, `RemoteHttpServer`, `QrImageProvider` |
| `hardware` | Base des adaptateurs, ports série, OBS | `DeviceAdapter`, `SerialPortScanner`, `encoders/ObsWebSocketAdapter` |
| `app` | Façade appelée par l'interface, outils de l'éditeur de texte mis en forme | `StudioController`, `RichTextTools` |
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

**Le programme en canaux** (`ProgramMix`). Ce qui est à l'antenne est décrit comme des canaux superposés, du bas vers le haut : le **fond** (celui de la diapositive), le **contenu** (son texte), les **annonces**, la **sécurité** et le **noir**. Chacun s'affiche et s'efface seul (`setChannelShown`), sans toucher au déroulé ni à la position ; les règles des gestes du direct sont des fonctions pures, essayées à part (`tst_program_mix`) : une autre diapositive réaffiche le texte, un nouvel envoi réaffiche le média, « Effacer tout » vide la sortie et lève noir et sécurité, un autre service repart de zéro. L'état des canaux est enregistré avec la position et revient avec la reprise après un arrêt. Le format garde les champs qu'il ne connaît pas encore : les canaux à venir (incrustations, bande défilante) s'y ajouteront sans perdre ce qu'une version plus ancienne a écrit.

**Fond épinglé.** Le canal du fond peut suivre la diapositive (`slide`) ou être **épinglé** (`pinned`, un média de la bibliothèque). Épinglé, le lecteur du direct garde ce média d'une diapositive à l'autre (même source : rien n'est rechargé) ; `SlideView` le dessine dans une couche à part, jamais recréée, et ne passe aux diapositives qu'un fond « transparent » (sans les images du thème, cadres gardés) : le fondu ne touche que le texte. Toutes les vues du programme (sortie, moniteur calculé, retour scène) reçoivent ce fond.

**Régie à deux pistes : le modèle de scène.** `Scene` (src/presentation/Scene.h) décrit une composition : une **base** (Piste 1, un seul élément : diapositive d'un élément du déroulé, média, caméra, ou rien), un fond épinglé facultatif, les effacements de texte et de média, et des **superpositions** (Piste 2 : `pip`, `logo`, `band`, `title`, `ticker`, `announcement`), chacune allumée ou éteinte sans toucher aux autres. `Program` ajoute à la scène à l'antenne les états d'urgence (secours, noir), qui n'appartiennent à aucune scène ; il relit aussi l'ancien format des canaux (`session.mix`). PREVIEW n'est pas une copie figée : c'est l'antenne plus des changements préparés (`SceneChanges`, `Scenes::composed`), si bien qu'un geste direct à l'antenne se voit aussi en PREVIEW tant que la préparation n'y touche pas ; passer à l'antenne rend cette même scène. `Scenes::diff` dit ce qui change (base, effacements, superpositions allumées, éteintes ou réglées) pour les transitions.

**Le texte au-dessus des médias.** `Scenes::stack` rend les calques dessinés, rangés par **classe** dans un ordre fixe : média de base, images (PiP, logo), texte de base, texte superposé (bandeau, titres), bande défilante, annonces, secours, noir. Aucun geste ne fait passer un média au-dessus d'un texte ; à l'intérieur d'une classe, l'ordre de la Piste 2 décide. L'essai `tst_scene` le vérifie sur toutes les combinaisons de base, d'effacements, de superpositions (dans les deux ordres), de secours et de noir. **Branchement sur le direct (R2).** `LiveSession` expose `liveScene` (la scène à l'antenne, déduite de la position au programme et des canaux) et `previewScene` (l'antenne plus la préparation ; sans préparation, la diapositive suivante). Les gestes de la régie : `sendToPreview(ref)` prépare sans toucher l'antenne ; `sendDirectToLive(ref)` agit tout de suite sans toucher la préparation ; `takePreviewToLive()` passe PREVIEW à l'antenne puis repart sur la suivante ; `clearLayer(calque)` efface un calque à la fois ; `clearPreview()` oublie la préparation. « Suivant » (→) est une prise : la préparation s'il y en a une, sinon la diapositive suivante ; SUIVANT montre donc PREVIEW. La transition des envois de la régie (`takeTransition`) est celle de la diapositive, « cut » ou « fade » (une demi-seconde). La préparation n'est pas enregistrée : une reprise après arrêt rend LIVE seulement. Tant que les sorties ne dessinent que la bande défilante et les annonces, les autres superpositions (PiP, logo, bandeau, titre) sont refusées en clair, comme une base caméra ou un média hors du déroulé.

**Bandeau et ordre des calques dans une diapositive (R3).** Le canal `band` de `ProgramMix` montre une diapositive du déroulé par-dessus la base ; `SlideResolver::resolveBand` la résout en bandeau (fond transparent, texte dans le bandeau du thème ou un bandeau par défaut, sans zones, calques, textes libres, images ni vidéos) et `SlideView` la dessine dans `bandLayer`, au-dessus de la base et sous la bande défilante. `BibleDesk.liveTarget` (« full » ou « band », réglage `bible.liveTarget`) décide où vont les versets. Dans `SlideLayer`, l'ordre de dessin est fixé par classe (fond et images du thème, images et vidéos posées, cadres du thème et bandeau, textes, zones libres, calques posés sur le texte) : un média posé sur une diapositive ne passe jamais au-dessus de son texte. La séparation en deux passes (média, texte) avec les PiP entre elles viendra avec les PiP (R5), seul cas où quelque chose doit passer entre les deux.

**Espace Régie (R4).** `RegiePanel.qml` (espace « regie » de `WorkspaceSwitch`) n'ajoute aucune logique : ses gestes appellent `sendToPreview`, `sendDirectToLive`, `takePreviewToLive`, `clearPreview` et `takeTransition`. En régie, `Main.qml` déplace le panneau des moniteurs au-dessus de l'espace de travail (`SplitView.moveItem`) et `PreviewPanel` nomme PREVIEW son moniteur de droite, qui dessine la scène préparée (`previewScene` : base, bandeau résolu, bande défilante, effacements). « Clic = direct » de la régie (`RegieView.regieClickLive`) est distinct de celui de la Bible.

**Incrustation et plusieurs vidéos (R5).** `SourcePool` (singleton QML `Sources`) ouvre un lecteur par fichier pour les vidéos du direct autres que le média du programme : muet, en boucle, partagé par toutes les surfaces (moniteurs, sorties) qui s'y abonnent ; il s'arrête 1,5 s après le départ du dernier abonné (une vue recréée ne relance pas la vidéo). Le canal `pip` de `ProgramMix` porte le média et son cadre (fraction de l'image, ramenée dedans) ; `LiveSession` le décrit (`pip`), le prépare et l'envoie par les gestes de la régie. Pour glisser l'incrustation entre le fond et le texte sans dessiner deux fois la diapositive, `SlideLayer` range son texte et son habillage dans un groupe que la vue dessine ailleurs (`textParent`) : `SlideView` empile fond et médias de la base, `PipLayer`, puis le texte de la base, le bandeau, la bande défilante, les annonces, le secours et le noir. Les caméras et sources réseau viendront s'ajouter au même pool (plan R6–R8).

**Caméras (R6).** `CameraDirectory` (src/core) dit quelles caméras le poste propose et ce qui empêche d'en utiliser une ; `SourcePool` l'implémente avec Qt Multimedia (`QMediaDevices`, `QCamera`, `QMediaCaptureSession`, autorisation `QCameraPermission`) et ouvre une capture partagée par caméra (« camera:<identifiant> »), comme un lecteur vidéo. `LiveSession` ne parle qu'à l'interface (les essais lui donnent un annuaire simulé) : caméra en base (`background.cameraId`, la diapositive masquée et son média arrêté, remplacée par la prochaine diapositive envoyée) ou en incrustation (`pip.cameraId`). `SlideView` dessine la caméra en base dans `baseSourceLayer`, sous l'incrustation et le texte. L'application déclare la raison de l'accès (`NSCameraUsageDescription`, apps/studio/macos/Info.plist.in) ; l'autotest ne demande jamais l'accès et se déclare « non essayé » sans lui.

**Téléphone en SRT (R7).** `SrtReceiver` écoute un port SRT sur son propre fil (FFmpeg LGPL : libsrt, MPEG-TS, décodage VideoToolbox, logiciel à défaut) et envoie les images à la surface maîtresse du pool. Sa vie est réglée par `SourceState` (en attente, en direct, figée après 0,5 s, perdue après 3 s, reconnexion avec attentes de 0,5 à 5 s, erreur) et ses images passent par `FrameQueue` (petit retard constant contre la gigue, rattrapage en sautant les plus anciennes, jamais d'image plus ancienne que la précédente) ; un silence de 6 s ferme et rouvre l'écoute, car un téléphone disparu ne le dit pas toujours. `SourcePool` garde les téléphones configurés (réglage `sources.network`), garde leur écoute ouverte, les propose dans l'annuaire des caméras (`sourceFor` : « srt:<port> ») et refuse en clair celui qui n'envoie rien ; `PipLayer` retire l'image d'une source perdue. Les bibliothèques sont construites hors du dépôt par `tools/build-media-deps.sh` (dans ~/Library/Caches/LyneStudio/media-deps : la configuration de FFmpeg ne supporte pas l'espace du dossier du dépôt) ; sans elles, Lyne se construit et refuse la réception SRT avec la raison. Essais : `tst_source_state` (états, file), `tst_srt_receiver` (un téléphone simulé par le ffmpeg du système et le relais `srt-live-transmit` : reçu, coupé, repris, mauvais mot de passe, port pris, Wi-Fi perdant 3 % des paquets).

**Lyne Broadcast en SRT direct.** Un téléphone qui annonce `srt` à l'appairage (l'application sur Android, module natif `SrtCamera.kt` sur StreamPack) reçoit de `BroadcastHub` un port (9100–9199) et un mot de passe SRT propres (`Phone::transport`, `srtPort`, `srtPassphrase`, gardés) ; `SourcePool` l'écoute directement (`srt://0.0.0.0:<port>`, comme un téléphone Larix), sans passerelle ; la passerelle ne sert qu'aux téléphones WHIP. Essais : `aSrtPhoneGetsItsOwnPortAndPassphrase` (tst_broadcast_hub), `aLyneBroadcastPhoneThroughThePool` (tst_srt_receiver : bon mot de passe, images ; autre mot de passe, rien).

**Une seule lecture de l'antenne (U2).** `AirStatus` (src/app), déjà seul juge de « EN DIRECT », lit aussi les deux scènes : main.cpp lui donne `LiveSession::describe(liveScene())` et `describe(previewScene())` (la base en mots, les superpositions allumées), si une caméra en base envoie des images (`SourcePool::deliveringOf` : téléphone visible, ou dernière image il y a moins de 1,5 s) et la cadence réellement rendue par la sortie Salle (`OutputTap::renderRate`, seulement quand elle est mesurée). Il en tire `programSummary`, `previewSummary`, la phrase `antennaText` de la barre d'état et le signal de chaque moniteur (`programSignal`, `previewSignal`, avec ton et raison) ; une caméra muette n'est jamais « image fixe ». Il se relit sur chaque changement de la session, des sorties, des sources, de la cadence, et chaque seconde (une caméra qui cesse d'envoyer ne prévient pas) ; il ne signale que ce qui change. Essai : `tst_air_status` (scenesAndSignalAreReadOnce).

**Lyne Broadcast, côté régie.** `BroadcastHub` (src/control) écoute en WSS (`wss://<poste>:9443/broadcast`) avec une clé propre, créée au premier usage par l'`openssl` du système (décision 0003). `createInvite` donne un QR court (`lynebroadcast://pair?h=…&t=…&f=…` : adresse, jeton à usage unique de 10 minutes, empreinte de la clé). Sur la même connexion, le téléphone s'appaire (`pair` → `paired` : nom, profil, accès), puis se représente à chaque reconnexion (`hello` → `welcome`) ; la régie ne garde que l'empreinte de son jeton. Elle reçoit la télémétrie, envoie le tally quand il change (calculé dans main.cpp d'après les scènes LIVE et PREVIEW : base ou incrustation dont la source est `lb-<id>`) et peut lancer ou arrêter la diffusion. Protocole : docs/broadcast/protocole-appairage.md ; essai : `tst_broadcast_hub` (un téléphone simulé qui vérifie l'empreinte).

**Passerelle vidéo de Lyne Broadcast.** `BroadcastGateway` (src/control) lance MediaMTX (MIT, `tools/fetch-mediamtx.sh`) avec une configuration écrite par Lyne : WHIP en https avec la clé du hub (`tlsFiles`), un accès par téléphone limité à son chemin, relecture SRT sur 127.0.0.1 seulement, tout le reste coupé. main.cpp la met à jour sur `pairingsChanged` et donne au hub l'adresse WHIP (`setIngestProvider`). `SourcePool::setBroadcastSources` ouvre pour chaque téléphone un `SrtReceiver` en mode *caller* (`srtc:lb-<id>` → `srt://127.0.0.1:8890?streamid=read:<id>`), proposé comme une caméra (`kind: broadcast`). Essai : `tst_broadcast_gateway` (ffmpeg du système en publieur WHIP).

**Bande défilante et horloge commune.** Le canal `ticker` porte des messages qui défilent au-dessus du contenu. Leur position est une fonction pure de la distance parcourue (`Ticker::pieces`, essais `tst_ticker`) : les messages forment un train qui entre par la droite ; une nouvelle liste part à la fin du passage en cours ; un changement de vitesse recale le départ pour garder la position. La distance se compte sur `SceneClock`, horloge monotone commune à toutes les fenêtres : chaque sortie (`TickerLayer`, dans `SlideView`, hors des diapositives) demande à chaque image `Live.tickerLayout(SceneClock.now())` et dessine les mêmes positions ; le texte est mis en page une fois, chaque image ne fait que le déplacer.

### Rendu

Une diapositive stockée décrit un contenu, pas une image. `SlideResolver` la combine avec le style du thème pour produire une description prête à dessiner (fond, bandeau, objets placés et stylés, médias résolus ou signalés manquants). `SlideLayer.qml` dessine cette description sur une scène de référence de 1920 × 1080 mise à l'échelle. Un texte mis en forme par parties (`runs`, voir `RichText`) est résolu en texte stylé simple (gras, italique, souligné, couleur) que le même calque dessine, contours compris ; le texte brut reste à côté pour la recherche, le retour scène et la télécommande. Dans l'inspecteur, `RichTextTools` relie la zone d'édition (un document Qt) à ce modèle : il applique un style à la sélection ou à tout le bloc et relit le résultat en morceaux. La même description sert à la sortie Assemblée, aux aperçus de régie et au retour scène : l'aperçu « EN DIRECT » est par construction ce que voit l'assemblée.

### Sorties et écrans

- `ScreenManager` reflète les écrans du système et donne à chacun une **clé stable** qui survit à un débranchement.
- `OutputRouting` est une machine à états sans dépendance graphique : `Idle → Active → TargetLost → Active`. Elle n'oublie la cible que si l'opérateur ferme lui-même la sortie.
- `OutputController` (un par rôle : Assemblée, retour scène, test) crée et détruit la fenêtre. Quand l'écran cible disparaît, la fenêtre est détruite aussitôt (sinon le système la déplacerait sur l'écran de l'opérateur) ; quand il revient, elle est recréée après 400 ms. Après chaque ouverture, le placement est vérifié : une fenêtre mal placée est refermée et l'erreur affichée. La sortie n'est dite « affichée » (`state` = `showing`) qu'une fois sa première image présentée et, en plein écran, son placement contrôlé ; c'est la seule condition qui permet à l'état d'antenne (`AirStatus`) d'annoncer « EN DIRECT ».
- `OutputTap` relit l'image que la fenêtre de sortie vient de rendre : juste après chaque trame (signal `afterRendering`, fil de rendu), une relecture asynchrone du tampon d'affichage est ajoutée à la trame (`QRhiResourceUpdateBatch::readBackTexture`), au plus une à la fois et pas plus de ~12 par seconde. Avec Metal, une relecture ne se termine qu'au début d'une trame suivante : quand la sortie ne rend plus rien (image fixe), un travail sur le fil de rendu (`scheduleRenderJob`, `QRhi::finish`) la termine sans rendre de trame de plus. La conversion et la réduction se font sur un fil à part ; `OutputMirror` affiche le résultat dans le cadre de sortie. Cette relecture passe par QRhi, API de Qt Gui à compatibilité limitée entre versions (module `Qt6::GuiPrivate`) : à revérifier à chaque montée de version de Qt.
- `ScreenConfig` attribue un rôle à chaque écran, applique, annule, restaure la configuration précédente et la rétablit au lancement.
- `StageDisplay` règle le contenu du retour scène (courante, suivante, notes, horloge, minuterie, miroir, message privé).

Sur macOS, la sortie publique est une fenêtre sans bordure aux dimensions de l'écran, élevée au niveau « économiseur d'écran » : c'est le seul mode qui s'est placé correctement à chaque essai. Le plein écran du système a choisi le mauvais écran une fois sur trois pendant la Phase 0.

### Veille des écrans

`DisplayAwake` demande au système de garder les écrans allumés tant qu'une sortie (Assemblée, retour scène, écran de test) est ouverte ou qu'un service est à l'antenne, et rend cette demande dès que ce n'est plus le cas. Sur macOS, c'est une assertion d'alimentation « PreventUserIdleDisplaySleep » ; ailleurs, rien n'est écrit et l'application l'annonce par un bandeau au lieu de laisser croire que la veille est empêchée. `lyne-studio --check-display-awake <secondes>` mesure sur un poste donné si l'écran reste allumé au-delà de son délai de veille.

### Média

- `MediaProbe` teste réellement un fichier avant qu'il soit proposé au direct. Absent, vide, corrompu ou non pris en charge : refus avec motif.
- `MediaImporter` enchaîne test, copie dans la bibliothèque et enregistrement ; si le format n'est pas lisible et que `ffmpeg` est présent sur le poste, il propose une conversion hors direct en H.264/AAC, en conservant l'original.
- `MediaEngine` est le lecteur du direct. Un seul décodage alimente toutes les vues (sortie, aperçus, retour scène). Chaque média chargé reçoit un lecteur neuf : avec Qt 6.12 et le backend AVFoundation, un lecteur réutilisé après la fin d'un clip jouait le suivant sans livrer d'images.
- `NativeMediaInspector` interroge AVFoundation et VideoToolbox pour le codec, la cadence et le décodage matériel, que Qt ne donne pas avec ce backend.
- `MediaWaveform` dessine la forme d'onde des clips de la timeline, un fichier à la fois, hors du fil principal. Sur macOS, les niveaux sont lus par `NativeAudioPeaks` (AVAssetReader, tiré depuis le fil appelant) : le décodeur audio de Qt sur ce backend lit dans une file à lui qui pouvait encore tourner après sa destruction (plantage constaté pendant l'autotest). Ailleurs, le décodeur de Qt prend le relais.

Limite connue : les images passent par le fil principal et la mémoire centrale (pas de chemin « zéro copie »). Mesuré suffisant en 720p à 30 i/s ; 1080p60 et 4K restent à mesurer.

### Contrôle local et télécommande

Voir [protocole-controle-local.md](protocole-controle-local.md) (version 2) et la [décision 0001](decisions/0001-transport-liaison-locale.md).

- `LocalControlServer` agit sur `LiveSession` et `MediaEngine` par les mêmes méthodes que l'interface. Deux modes d'écoute : ce poste (boucle locale) ou réseau local, ce dernier **uniquement en WSS/HTTPS**. Le protocole de commandes ne dépend pas du transport.
- `TlsIdentity` charge l'identité TLS fournie par l'organisation et refuse ce qu'un navigateur refuserait ; un essai réel de poignée de main précède toute ouverture au réseau. Aucun repli en clair n'existe.
- `EcdsaP256` vérifie les signatures des appareils par la bibliothèque cryptographique du système (Security.framework) : Lyne n'implémente aucune primitive. Sur une plateforme sans implémentation, la télécommande est fermée.
- `RemoteDeviceStore` conserve dans la base locale (schéma 2) les appareils jumelés (clé publique seule), les jumelages proposés (empreintes seules), les sessions et un journal de contrôle en ajout seul.
- Chaque commande exige une capacité, porte un identifiant, une clé d'idempotence, une séquence et, au besoin, la révision d'état attendue ; elle est mise en file (« accepted ») puis appliquée (« applied »).
- `RemoteHttpServer` sert la page compilée, en HTTPS sur le réseau, sous le seul nom attendu du poste. `QrCode` génère le QR code de jumelage sur le poste.

### Synchronisation avec Lyne Admin

Voir [synchronisation.md](synchronisation.md). Facultative, asynchrone, jamais sur le chemin du direct.

- `InstallationKeyStore` garde la clé ECDSA P-256 du poste dans le Trousseau macOS, non exportable ; ailleurs, pas de magasin, donc pas de synchronisation.
- `CloudBackend` est ce dont le moteur a besoin du serveur ; `HttpCloudBackend` en est l'implémentation réelle (session le temps de l'inscription, puis requêtes signées sans cookie ; HTTPS exigé hors boucle locale ; aucune redirection suivie).
- `CloudSync` est le moteur : file d'envoi persistante et idempotente, réception par curseur, états par service, conflits sans écrasement. Il ne remplace le service ouvert que sur demande, par `ServiceDocument::replaceContent`, donc de façon annulable, et jamais à l'antenne.
- Les médias que cite un service sont déposés avant sa publication et repris après sa réception, en flux ; un média reçu passe le test de décodage de `MediaProbe` avant d'entrer dans la bibliothèque, sous son identifiant d'origine.
- `SyncStore` tient le lien, l'état des services, la file et l'état des médias dans la base locale (schémas 3 et 4).
- Séquences de montage : `Sequence` (`content`) décrit pistes, clips, images clés et repères, et ses opérations de montage (déplacer sans chevauchement, raccourcir avec le point d'entrée, couper, aimanter…) ; `SequenceOps::layersAt` dit ce qui se voit et s'entend à chaque instant. `SequencePlayer` (`presentation`) tient l'horloge commune et donne à chaque clip vidéo ou son son propre `MediaEngine`, démarré au bon point du média et recalé au-delà de 120 ms d'écart ; deux lecteurs existent, celui du programme (`ProgramSequence`, piloté par `LiveSession` : envoi, retouches hors antenne, règle de fin) et celui de l'aperçu (`PreviewSequence`). `SequenceLayer.qml` dessine les couches dans `SlideView` (sorties, moniteurs, retour scène, vignettes) ; `MediaWaveformProvider` (`image://waveform/…`) décode le son hors du fil de l'interface pour les formes d'onde ; `SequenceEditor.qml` (zone Édition) et `ClipInspector.qml` / `ValueControl.qml` (inspecteur) les éditent, chaque geste passant par `StudioController::editSequence` en une étape à annuler.
- Calques du programme : `LiveSession` tient le noir, la sécurité, les effacements et le calque des annonces (éléments « annonce » visibles, en boucle par-dessus le programme, sans toucher au pointeur ni à la diapositive au programme) ; `SlideView.qml` les superpose dans cet ordre sur toutes les vues, sorties comprises. `KeyboardHome` rend le clavier à la régie quand on clique hors de la zone (`Panel`) du champ qui l'avait, pour que les raccourcis du direct agissent.
- Passages bibliques : `StudioController::buildScripture` fabrique un passage pour son thème. `TextFit` mesure le corps d'une diapositive témoin résolue avec ce thème (même police, taille, interligne et boîte que le `Text` de `SlideLayer.qml`, retour à la ligne aux mots) ; `SlideBuilder` remplit chaque diapositive tant que le texte tient, et découpe un verset trop long en morceaux équilibrés (`splitToFit`). Le rendu n'a donc jamais à réduire le texte (`fontSizeMode: Text.Fit`) ; un essai compare la mesure au `Text` de QML. L'élément garde sa référence, ses options et l'empreinte de ses diapositives, ce qui permet de le reprendre dans l'espace Bible ou de le redécouper pour un autre thème sans écraser une retouche faite à la main. La recherche est mesurée par `lyne-bible-bench` (`apps/studio/bench`) sur le corpus de `tools/make-bible-corpus.py` : [mesures](performance/bible-recherche.md).
- Import PowerPoint : `PptxReader` lit le paquet .pptx (QZipReader, privé à Qt Core ; XML par QDomDocument) hors du fil principal, résout dispositions, masque et thème, et produit des diapositives Lyne et un rapport ; `PresentationImporter` (singleton QML `Presentations`) enchaîne analyse, extraction des médias, test de décodage des vidéos, et ajout au déroulé en une étape. L'import aplati passe par LibreOffice (`OfficeRenderer`, profil jetable) puis `PdfPages` (CoreGraphics sur macOS). Voir [la matrice de compatibilité](formats/import-pptx.md).
- Schéma 6 : dossier de rangement de chaque média (`media.folder`, propre au poste : une mise à jour de la fiche ne l'écrase jamais) et listes de lecture (`playlists`).
- Médias : `MediaFrame` (QML) place une image ou une vidéo selon son mode (Ajuster, Remplir, Étirer, Remplir avec flou), son cadrage et son agrandissement ; il sert aux sorties, aux moniteurs, aux vignettes et à l'éditeur. Deux `MediaEngine` : celui du direct (`MediaEngine`) et celui de l'aperçu de la bibliothèque (`PreviewEngine`), muet par défaut et jamais branché sur une sortie. `MediaEngine` gère le point d'entrée (`startPosition`) et signale la fin d'un clip (`finished`) ; `LiveSession` applique ce qui est prévu (garder l'image, noir, suivant).
- `CanonicalJson` écrit un document exactement comme le serveur le réécrit, pour que les deux calculent la même empreinte.

### Adaptateurs matériels

`DeviceAdapter` fixe le contrat commun : état de connexion, dernière erreur, latence, **capacités réellement constatées** et **niveau de certification** (`Validé`, `Compatible protocole`, `Non pris en charge`, `Simulateur — non certifié`). Seul adaptateur écrit : `ObsWebSocketAdapter` (obs-websocket 5), en lecture seule. Les interfaces par catégorie (console audio, caméra, commutateur, capture, LED) viendront en Phase 2 avec les modèles pilotes.

### Enveloppes natives

Quelques fichiers Objective-C++ isolent ce que Qt ne couvre pas sur macOS ; chacun a un pendant neutre pour les autres plateformes : `NativeWindowTools_mac.mm` (niveau de fenêtre de la sortie, veille de l'écran), `NativeMediaInspector_mac.mm` (codec, cadence, décodage matériel), `NativeAudioPeaks_mac.mm` (niveaux sonores des formes d'onde), `EcdsaP256_mac.mm` (signatures d'appareils), `InstallationKey_mac.mm` (clé du poste dans le Trousseau) et `PowerAssertion_mac.mm` (écrans gardés allumés).

## Lyne Remote

PWA React + TypeScript (`apps/remote`), compilée par Vite en fichiers statiques. Le client du protocole (`connection.ts`) est indépendant de React, du navigateur et du transport, qu'il reçoit par une interface : il s'essaie sous Node avec un transport et une horloge factices, et contre le vrai serveur par l'hôte d'essai `lyne-control-testhost`. L'identité de l'appareil (`identity.ts`) est une clé WebCrypto non exportable. Détails : [apps/remote/README.md](../apps/remote/README.md).

## API Lyne Admin

Service Django 5.2 LTS + Django REST Framework sur PostgreSQL (`services/api`), versionné sous `/api/v1/`. Il gère comptes, organisations, membres, services et révisions, médias, postes inscrits et audit. **Il ne pilote jamais le direct** : aucune commande de régie n'y existe.

- Toute requête passe par l'appartenance active du demandeur à l'organisation visée ; une organisation étrangère répond comme si elle n'existait pas.
- Une révision publiée est immuable et le journal d'audit est en ajout seul : des déclencheurs PostgreSQL le garantissent, quel que soit le code qui écrit.
- Concurrence explicite : `ETag` / `If-Match`, `base_revision`, et un `409 revision_conflict` qui n'écrase rien. `Idempotency-Key` sur les opérations qui ne doivent pas être rejouées.
- Erreurs au format `application/problem+json` avec un `code` stable ; contrat OpenAPI généré depuis le code ([docs/api/openapi.yaml](api/openapi.yaml)).

Détails : [services/api/README.md](../services/api/README.md).

## Lyne Admin (interface web)

Application React + TypeScript (`apps/admin`), compilée par Vite en fichiers statiques ; mêmes outils que Lyne Remote, aucune autre dépendance. Détails : [apps/admin/README.md](../apps/admin/README.md).

- `api.ts` est le client de l'API, indépendant de React et du navigateur : il s'essaie sous Node avec un faux serveur, puis contre la vraie API (`tools/admin-e2e.sh`).
- La session est un cookie `HttpOnly` posé par le serveur ; rien n'est gardé dans le stockage du navigateur.
- L'interface ne montre que ce que le rôle permet (`permissions.ts`), mais c'est l'API qui contrôle chaque requête.
- Forme de déploiement prévue : une même origine pour l'interface (`/`) et l'API (`/api`). Non déployée à ce jour.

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
| `tools/sync-e2e.sh`, `tst_cloud_e2e` | Deux postes du moteur de synchronisation, puis la vraie application, contre la vraie API sur ce poste | Base jetable, serveur de développement de Django, boucle locale ; ne dit rien d'un serveur hébergé |
| `tools/check-source.sh` | Garde-fou lancé par ctest : pas de littéral Latin-1 accentué | — |
| `tools/dev-admin.sh`, `manage.py seed_demo` | Lyne Admin en local, avec des données de démonstration au besoin | Développement seulement ; refusé par l'API hors mode développement |
| `tools/admin-e2e.sh` | Le client de Lyne Admin contre la vraie API, rôle par rôle | Base jetable, boucle locale |

## Prévu, pas encore réalisé

| Élément | Phase | Technologie décidée |
| --- | --- | --- |
| Adaptateurs console audio, caméra/commutateur, commandes de diffusion OBS | 2 | Selon les modèles pilotes |
| Lyne Audience | 2 | React + TypeScript |
| Lyne Admin : édition des services, aperçu et téléchargement des médias, gestion du compte | 2 | Dans l'interface existante |
| Magasin de clés pour Windows ; stockage objet des médias ; reprise des transferts interrompus | 2 | DPAPI ou magasin de certificats ; stockage compatible S3 derrière l'API |
| Transport de la télécommande sur téléphones réels | 2 | Décision 0001 en attente d'essais |
| Transcription, suggestions, sous-titres | 3 | Service Python séparé, fournisseurs interchangeables |
| Portage Windows | À planifier | Mêmes sources ; enveloppes natives à écrire |
