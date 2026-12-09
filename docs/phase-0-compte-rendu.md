# Compte rendu de la Phase 0 — preuve technique

**Date : 9 décembre 2026 · Lyne Studio 0.1.0 · rédigé à partir d'essais réellement exécutés**

## En bref

La Phase 0 est réalisée et vérifiée sur macOS. Un prototype Qt natif détecte les écrans, ouvre une sortie plein écran sur l'écran choisi, y affiche diapositives, mire et vidéo, survit au débranchement de l'écran, liste les ports série, expose un contrôle local WebSocket avec jumelage et se connecte à un serveur OBS WebSocket.

Trois réserves pèsent sur ce résultat et conditionnent la suite :

1. **Aucun matériel audiovisuel réel n'a été essayé.** Le second écran était virtuel, OBS était simulé, aucun appareil série, aucune console, caméra, carte de capture ni processeur LED n'était disponible. Les essais prouvent le comportement du logiciel, pas la compatibilité matérielle.
2. **Windows n'a pas été touché.** Le code est écrit pour être portable, mais n'a jamais été compilé ni exécuté ailleurs que sur macOS.
3. **Les modèles pilotes restent à choisir** (console audio, caméra ou commutateur, encodeur) : c'est une décision qui vous revient et qui bloque la Phase 2.

## Ce qui a été demandé et ce qui est fait

| Exigence de la Phase 0 | Résultat | Preuve |
| --- | --- | --- |
| Détecter les écrans | Fait | Écran intégré et écran virtuel listés avec nom, résolution, fréquence, position, principal |
| Ouvrir une sortie plein écran sur l'écran choisi et afficher une diapositive | Fait | Fenêtre exactement aux dimensions de l'écran cible (1470,0 1920×1080), capture de la diapositive |
| Lire une vidéo standard | Fait | H.264/AAC 720p : 30 images par seconde livrées à la sortie et à l'aperçu |
| Tester un média avec accélération disponible | Fait en partie | Le système déclare le décodage matériel disponible pour H.264, HEVC et ProRes sur ce poste. Qt ne permet pas de confirmer qu'une lecture donnée l'utilise |
| Vérifier la reconnexion après débranchement | Fait avec un écran **virtuel** | Perte détectée, fenêtre retirée, contenu conservé, sortie rétablie environ 0,4 s après le retour de l'écran |
| Détecter et lister les ports série | Fait | 6 entrées listées ; aucun appareil série réel pour aller plus loin |
| Établir une connexion locale WebSocket de contrôle | Fait | Jumelage par code, commandes exécutées et reflétées, refus rapportés, révocation |
| Tester la connexion OBS WebSocket | Fait contre un **simulateur** | Authentification, version, état du flux, scènes ; pannes rapportées comme telles |
| Recueillir les références du matériel pilote | **Non fait** | Aucune référence fournie ; voir « Décisions attendues » |
| Fournir des simulateurs et marquer l'intégration non certifiée | Fait | Simulateur OBS et écran virtuel ; statut « Simulateur — non certifié » affiché dans l'interface |
| Documenter OS, matériels, codecs, pilotes et limites vérifiés | Fait | [Matrice de compatibilité](compatibilite/matrice.md) |

## Vérifications effectuées

Poste d'essai : MacBook Air M4 (Mac16,12, 16 Go), macOS 27.2.1, Xcode 26.4.1, Qt 6.12.1 (Homebrew), backend multimédia AVFoundation.

La procédure de [docs/installation.md](installation.md) a été rejouée depuis un dossier de compilation vide avec le préréglage `macos-release` : compilation sans avertissement du compilateur, puis les 51 tests et les 26 essais ci-dessous réussis, comme en version de mise au point.

### Tests automatiques — 51 cas, tous réussis

| Suite | Cas | Ce qu'elle vérifie |
| --- | --- | --- |
| `tst_output_routing` | 10 | Ouverture, perte de la cible, retour, cycles répétés, fermeture pendant la perte |
| `tst_live_state` | 8 | Navigation bornée, noir et sécurité sans perte d'état, effacement |
| `tst_control_server` | 12 | Jumelage, code à usage unique, verrouillage après échecs, refus honnêtes, révocation, origine web étrangère refusée |
| `tst_media_probe` | 9 | Fichier absent, vide, corrompu ; vidéo, audio et image réellement décodés ; lecteur du direct |
| `tst_obs_adapter` | 12 | Authentification (vecteur calculé indépendamment), mauvais mot de passe, port fermé, serveur muet, requête sans réponse, coupure |

Commande : `ctest --preset macos-debug` (environ 20 secondes).

### Autotest de bout en bout — 26 essais, tous réussis, 3 passages consécutifs

L'autotest pilote la vraie application : vraies fenêtres, vrai décodage, vrai serveur de contrôle. Commande : `tools/selftest-macos.sh` (environ 80 secondes). Les chiffres ci-dessous sont ceux de sa version finale ; pendant la mise au point, il a révélé les défauts décrits dans les constats n° 2 et n° 5, corrigés depuis.

| Essai | Résultat mesuré |
| --- | --- |
| Détection des écrans | 2 écrans : intégré 2940×1912 à 60 Hz, virtuel 1920×1080 à 60 Hz |
| Interface chargée, liste des modes de sortie | Rendu correct, aucun avertissement QML |
| Sortie sur l'écran choisi, diapositive affichée | Fenêtre sur « Lyne Sim LED », contenu présent |
| Suivant puis retour ; refus au début du déroulé | Conforme |
| Écran noir puis restauration | Capture entièrement noire, puis contenu identique, même diapositive |
| Diapositive de sécurité | Affichée, état du direct inchangé |
| Mire de test | Affichée |
| 4 vidéos, 2 fichiers audio, 1 image | Tous décodés ; pour chaque vidéo : pause, reprise après arrêt, fin naturelle, relecture |
| Fichier corrompu, WebM/VP9 | Refusés avec motif, application intacte |
| Média manquant | Signalé, lecture refusée, application intacte |
| Contrôle local | Commande refusée avant jumelage, mauvais code refusé, bon code accepté, commande reflétée, refus rapporté, session révoquée |
| Ports série | 6 entrées listées |
| OBS (simulateur, avec mot de passe) | Connecté, aller-retour 7 ms, état lu, statut « non certifié » |
| Plein écran sans bordure | Fenêtre 1920×1080 exactement sur l'écran cible, niveau de fenêtre 1000 |
| Plein écran système | Sur l'écran cible (voir constat n° 2) |
| Sortie sans bordure déplacée exprès vers un autre écran | Remise sur l'écran cible par le contrôleur, avertissement journalisé |
| Plein écran système envoyé exprès sur le mauvais écran | Sortie refermée par le contrôleur, erreur affichée et journalisée |
| Débranchement puis rebranchement | Perte détectée, avertissement affiché, diapositive conservée, sortie rétablie |

Captures représentatives : [régie](phase-0/captures/regie.png), [lecture vidéo](phase-0/captures/regie-lecture-video.png), [écran de sortie perdu](phase-0/captures/regie-ecran-perdu.png), [OBS simulé](phase-0/captures/regie-obs-simulateur.png), [mire sur la sortie](phase-0/captures/sortie-mire.png).

### Ce qui n'a pas été vérifié

- **Les gestes de l'opérateur.** Les boutons appellent les mêmes fonctions que celles exercées par l'autotest, et chaque panneau a été capturé dans un état réel, mais personne n'a cliqué : ni la souris, ni le clavier (F12, F9, flèches, Échap), ni les boîtes de sélection de fichier, ni les menus n'ont été essayés à la main. C'est la première chose à faire en ouvrant l'application.
- **Le son.** Le décodage audio est vérifié ; qu'il sorte bien des haut-parleurs ne l'est pas.
- **Le bouton « Identifier »** et **« Tester l'ouverture »** d'un port série.
- **L'ouverture du contrôle au réseau local** et un client sur une autre machine.
- **La durée.** Aucun essai d'endurance : pas de lecture longue, pas de mesure de mémoire ou de processeur sur plusieurs heures.
- **La sortie plein écran sur l'écran de régie lui-même** (poste à un seul écran), qui recouvrirait le poste de travail.

## Constats techniques

Ces constats viennent des essais ; chacun a modifié le code ou oriente une décision.

1. **Le plein écran sans bordure est le bon mécanisme de sortie sur macOS.** Une fenêtre sans bordure aux dimensions de l'écran, élevée au-dessus de la barre de menus par quelques lignes de code natif, s'est placée exactement à chacun des dix passages.
2. **Le plein écran système de macOS n'est pas fiable pour viser un écran.** Demandé en une étape, il a affiché la sortie sur l'écran de régie au lieu de l'écran cible une fois sur trois. Corrigé en deux étapes (sept réussites sur sept), il reste déconseillé. En conséquence, Lyne vérifie désormais le placement après chaque ouverture et **referme la sortie plutôt que de la laisser sur le mauvais écran** ; l'autotest provoque ce cas pour s'en assurer.
3. **Qt Multimedia ne suffit pas seul sur macOS.** Avec le backend AVFoundation, Qt ne donne ni le codec, ni le conteneur, ni la cadence d'un fichier. Une inspection native (AVFoundation, VideoToolbox) a été ajoutée. L'équivalent Windows reste à écrire.
4. **Le Qt de Homebrew n'a pas le backend FFmpeg.** D'où l'absence de WebM/VP9. Les binaires officiels de Qt l'incluent. Le choix de la distribution de Qt décide donc de la liste des formats lisibles — voir « Décisions attendues ».
5. **Défaut de Qt contourné : un lecteur réutilisé après la fin d'un clip ne livre plus d'images.** Après la fin naturelle d'un média, le lecteur jouait le suivant (le temps avançait) sans qu'aucune image n'arrive. Lyne crée maintenant un lecteur neuf par média chargé. L'autotest couvre ce cas.
6. **Les capacités déclarées ne valent pas test.** Le backend déclare AV1, Opus et Vorbis ; le fichier WebM/VP9/Opus est pourtant refusé. Seul le test de décodage intégré à l'import fait foi.
7. **AVFoundation exige la plateforme graphique réelle.** Les tests de décodage ne tournent pas en mode sans écran ; à prévoir pour l'intégration continue.
8. **macOS ne donne ni constructeur ni numéro de série des écrans à Qt** sur ce poste. L'identité d'un écran repose sur son nom : deux écrans identiques se confondraient.

## Limites connues du prototype

- Les images vidéo passent par le fil principal et la mémoire centrale. Mesuré correct en 720p à 30 i/s ; non mesuré au-delà.
- Le contrôle local circule en clair, jeton compris, et n'a ni rôles ni confirmation sur le poste. Il n'écoute que sur le poste par défaut.
- L'adaptateur OBS est en lecture seule : ni démarrage ni arrêt de flux.
- Les diapositives sont quatre exemples en mémoire : aucun service, aucune sauvegarde, aucun import.
- Avertissements à l'édition de liens dus à un Xcode (SDK 26.4) plus ancien que le système (27.2) ; sans effet constaté.
- L'identifiant d'application `app.lynepresenter.studio` est provisoire.

## Fichiers créés

Environ 9 700 lignes : 6 300 de C++ et Objective-C++ (moteur, simulateurs), 2 500 de QML, 900 de tests.

| Emplacement | Contenu |
| --- | --- |
| `CMakeLists.txt`, `CMakePresets.json`, `.gitignore` | Construction du monorepo |
| `apps/studio/src/` | Moteur de Lyne Studio (7 modules) |
| `apps/studio/qml/` | Interface de régie (17 fichiers) |
| `apps/studio/tests/` | 5 suites Qt Test |
| `tools/simulators/` | Simulateur OBS, écran virtuel macOS |
| `tools/make-samples.sh`, `tools/selftest-macos.sh` | Médias d'essai, autotest complet |
| `samples/media/` | 9 fichiers synthétiques, sans contenu protégé |
| `docs/` | Installation, architecture, protocole, matrice, ce compte rendu |
| `apps/admin`, `apps/remote`, `apps/audience`, `services/api`, `services/ai` | Emplacements réservés, avec leur périmètre ; aucun code |

Logiciels installés sur le poste avec votre accord, par Homebrew : `qtbase`, `qtdeclarative`, `qtmultimedia`, `qtserialport`, `qtwebsockets`, `qtsvg`, `qtshadertools`, `cmake`, `ninja`.

## Décisions attendues

| Décision | Pourquoi elle compte | Recommandation |
| --- | --- | --- |
| **Matériel pilote** : références exactes de la console audio, de la caméra ou du commutateur, de l'encodeur | Exigé par le cahier des charges ; rien ne peut être certifié sans elles | Fournir les modèles et versions de firmware du matériel dont vous disposez réellement |
| **Poste Windows d'essai** | La moitié de la cible n'est pas vérifiée | Prévoir un PC Windows 11 avec deux écrans dès le début de la Phase 1 |
| **Distribution de Qt et licence** | Décide des formats lisibles (backend FFmpeg ou non) et des obligations légales d'un produit commercial | Binaires officiels de Qt avec backend FFmpeg ; trancher entre licence commerciale et respect de la LGPL avant toute diffusion |
| **Écran externe réel** | Le débranchement n'est prouvé qu'en simulation | Refaire l'essai avec un écran HDMI ou USB-C et, si possible, le processeur LED visé |
| **OBS réel** | L'adaptateur n'est validé que contre un simulateur | Installer OBS Studio sur le poste et rejouer l'essai de connexion |

## Prochaine étape

Avant d'engager la Phase 1, deux vérifications courtes lèveraient l'essentiel du doute restant sur la Phase 0 : une prise en main manuelle de l'interface, et l'essai de débranchement avec un écran réel.

La Phase 1 (MVP régie) construit ensuite, sur ce socle : le stockage local SQLite et le format `.lyne-show`, les services et le déroulé, les chants et la Bible importée, l'éditeur de diapositives et les thèmes, le retour scène, le mode répétition, la récupération après fermeture inattendue, la télécommande Lyne Remote avec QR code et confirmation sur le poste, et le portage Windows.
