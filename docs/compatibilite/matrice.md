# Matrice de compatibilité

**Version de la matrice : 0.7 — 10 décembre 2026 (Phase 2 : étapes 2.1 à 2.4, synchronisation des services et de leurs médias, veille des écrans, interface Lyne Admin).**

Seul ce qui a été essayé figure ici comme validé. Les statuts sont ceux du cahier des charges :

- **Validé** — modèle et version testés sur matériel réel ;
- **Compatible protocole** — standard reconnu, validation partielle ;
- **Non pris en charge** — avec le motif et une solution de repli ;
- **Simulé — non certifié** — essayé uniquement contre un simulateur : prouve le logiciel, pas le matériel.

## Poste de référence des essais

| Élément | Valeur |
| --- | --- |
| Machine | MacBook Air M4 (Mac16,12), 16 Go |
| Système | macOS 27.2.1 (26B131), arm64 |
| Outils | Xcode 26.4.1 (Apple clang 21.0.0), CMake 4.5.1, Ninja 1.13.2 |
| Qt | 6.12.1 (Homebrew), backend multimédia AVFoundation (`libdarwinmediaplugin`), TLS par OpenSSL 4.1.1 |
| Lyne Studio | 0.1.0 |
| Lyne Remote | 0.1.0 — Node 25.9.0, pnpm 11.1.1, React 19.3.1, Vite 8.4.2, TypeScript 7.0.2 |
| API Lyne Admin | Python 3.12, Django 5.2.20, Django REST Framework 3.18.3, psycopg 3.3.10, cryptography 51.0.1, PostgreSQL 16.13 |

## Systèmes d'exploitation

| Système | Statut | Détail |
| --- | --- | --- |
| macOS 27.2.1, Apple Silicon | **Validé** pour le périmètre des Phases 0 et 1, des étapes 2.1 à 2.4 et de la synchronisation | 257 cas de tests (19 suites) et 30 essais de bout en bout sur la vraie application (29 réussis, 1 réservé au script de synchronisation, qui le réussit) ; compilation « publication » depuis zéro vérifiée |
| macOS sur Intel, versions antérieures de macOS | Non essayé | — |
| Windows 10 / 11 | **Non pris en charge à ce jour** | Jamais compilé ni exécuté : aucun poste Windows disponible. La vérification des signatures d'appareils et le magasin de la clé du poste n'y sont pas écrits : la télécommande et la synchronisation y resteraient fermées. Repli : aucun |

## Écrans et sorties

| Matériel | Résolution / fréquence | Fonction essayée | Statut |
| --- | --- | --- | --- |
| Écran intégré du MacBook Air M4 | 2940 × 1912 px, 60 Hz, échelle ×2 | Détection, sortie en fenêtre de test | **Validé** |
| Écran virtuel « Lyne Sim LED » (`CGVirtualDisplay`) | 1920 × 1080 px, 60 Hz | Sortie Assemblée en plein écran sans bordure, noir, sécurité, vidéo, débranchement et retour avec service conservé | **Simulé — non certifié** |
| Écran virtuel « Lyne Sim Retour » (`CGVirtualDisplay`) | 1280 × 720 px, 60 Hz | Retour scène distinct de l'Assemblée, message privé, mode miroir ; trois écrans en service à la fois | **Simulé — non certifié** |
| Écran externe réel (HDMI, DisplayPort, USB-C) | — | — | Non essayé : aucun écran externe disponible |
| Processeur LED, sortie SDI, NDI, carte de capture | — | — | Non essayé : aucun matériel ; aucun adaptateur écrit |

Modes de sortie sur macOS :

| Mode | Résultat des essais | Recommandation |
| --- | --- | --- |
| Plein écran sans bordure, niveau de fenêtre élevé | Placement exact sur l'écran cible à chacun des 10 passages | **À utiliser** |
| Plein écran système (`showFullScreen`) | Mauvais écran 1 fois sur 3 quand il est demandé en une étape ; correct 7 fois sur 7 après passage en deux étapes | Déconseillé ; Lyne referme la sortie si elle est mal placée (comportement vérifié par l'autotest) |

Limite connue : deux écrans identiques sans numéro de série ne se distinguent que par leur ordre de connexion. Sur le poste d'essai, macOS ne fournit ni constructeur, ni modèle, ni numéro de série à Qt.

## Médias

Fichiers synthétiques de `samples/media/`, testés par décodage réel avec Qt 6.12.1 / AVFoundation sur le poste de référence. « Décodage matériel » indique ce que VideoToolbox déclare savoir faire pour ce codec sur ce poste, pas une mesure de ce que la lecture a utilisé.

| Fichier | Conteneur | Vidéo | Audio | Décodage matériel | Résultat |
| --- | --- | --- | --- | --- | --- |
| `lyne-mire-h264-aac.mp4` | MP4 | H.264 High, 1280 × 720, 30 i/s | AAC 48 kHz mono | Oui | **Validé** — 30 i/s livrées, pause, reprise, fin et relecture |
| `lyne-mire-hevc-aac.mp4` | MP4 (`hvc1`) | HEVC, 1280 × 720, 30 i/s | AAC | Oui | **Validé** — idem |
| `lyne-mire-prores.mov` | QuickTime | Apple ProRes 422, 640 × 360, 30 i/s | PCM 16 bits | Oui | **Validé** — idem |
| `lyne-mire-mpeg2.mpg` | MPEG-PS | MPEG-2, 640 × 360, 30 i/s | MPEG Layer II | Non (logiciel) | **Validé** — idem |
| `lyne-la-440.m4a` | MP4 audio | — | AAC | — | **Validé** — tampon audio décodé |
| `lyne-la-440.mp3` | MP3 | — | MP3 | — | **Validé** — tampon audio décodé |
| `lyne-mire.png` | PNG | 1280 × 720 | — | — | **Validé** — image décodée |
| `lyne-mire-vp9-opus.webm` | WebM | VP9 | Opus | — | **Non pris en charge** avec ce backend. Repli : convertir hors direct en H.264/AAC (MP4), ou livrer Qt avec le backend FFmpeg |
| `lyne-corrompu.mp4` | (octets aléatoires) | — | — | — | Refusé avec motif, application intacte — comportement attendu |

À retenir :

- La liste de codecs que le backend **déclare** (AV1, Opus, Vorbis, Ogg…) n'est pas une garantie : seul le test de décodage fait foi. WebM/VP9 en est l'exemple.
- Les essais portent sur du 720p et du 360p à 30 i/s. **1080p60, 4K, HDR, débits élevés et fichiers longs ne sont pas mesurés.**
- Le backend AVFoundation de Qt ne donne ni codec ni cadence ; Lyne les lit directement auprès du système sur macOS. Sur Windows, cette identification reste à écrire.
- **Conversion hors direct** : quand `ffmpeg` est installé sur le poste, Lyne propose de convertir un média illisible en H.264/AAC (MP4), teste le résultat et conserve l'original. Vérifié avec ffmpeg 8.1.1 (Homebrew) : `lyne-mire-vp9-opus.webm` converti, puis lu. Sans `ffmpeg`, Lyne indique la marche à suivre mais ne convertit pas. `ffmpeg` n'est pas livré avec Lyne (licences à trancher).

## Encodeurs et diffusion

| Équipement | Version | Protocole | Fonctions essayées | Statut |
| --- | --- | --- | --- | --- |
| Simulateur `lyne-obs-sim` | 0.1.0 | obs-websocket 5, RPC v1 | Connexion, authentification par mot de passe, version, état du flux et de l'enregistrement, liste des scènes, événements, pannes (silence, mauvais mot de passe, coupure, port fermé) | **Simulé — non certifié** |
| OBS Studio réel | — | obs-websocket 5 | — | Non essayé : OBS n'est pas installé sur le poste. Sera au mieux **Compatible protocole** tant qu'une version précise n'aura pas été validée |
| Encodeur matériel | — | — | — | Non essayé : modèle pilote à choisir |

Démarrer ou arrêter un flux n'est pas encore implémenté (Phase 2).

## Télécommande Lyne Remote

Protocole de contrôle local **version 2** (clé par appareil, approbation sur le poste, capacités, commandes idempotentes).

| Client | Liaison | Fonctions essayées | Statut |
| --- | --- | --- | --- |
| Navigateur intégré de bureau (moteur Chromium), largeur d'écran 375 px | Sur ce poste (`127.0.0.1`, en clair, boucle locale) | Page servie par Lyne Studio, jumelage par l'adresse du QR code, secret retiré de l'adresse, clé ECDSA P-256 non exportable rangée dans IndexedDB, approbation sur le poste, Suivant, Noir, rechargement et reconnexion par signature, révocation avec destruction de la clé | **Validé** sur ce navigateur de bureau uniquement |
| Client du protocole exécuté par Node 25.9 (même code que la page) | Sur ce poste | Essai de bout en bout contre le vrai serveur : jumelage approuvé, capacités, commande appliquée une seule fois malgré une coupure, redémarrage du serveur, révocation | **Validé** |
| Client du protocole exécuté par Node 25.9 | WSS, certificat émis par une **autorité de test** (`openssl`), vérification complète | Refus sans autorité reconnue, refus en clair, puis jumelage et commande | **Simulé — non certifié** : prouve le logiciel, pas un certificat public ni un téléphone |
| Safari sur iPhone / iPad, Chrome sur Android | WSS, certificat d'une autorité publique | — | **Non essayé** : aucun téléphone ni tablette, aucun nom de domaine, aucun vrai réseau Wi-Fi. Voir le [protocole d'essai](../phase-2/essai-telephones.md) |
| Service worker et installation comme application | — | — | **Non vérifié** : le navigateur d'essai refuse les service workers |

Vérification des signatures d'appareils : Security.framework de macOS 27.2.1, contrôlé avec les vecteurs de référence de la RFC 6979 (annexe A.2.5). Aucune autre plateforme.

QR code de jumelage : généré par Lyne Studio et relu dans les tests par le décodeur de macOS (CoreImage). La lecture par l'appareil photo d'un téléphone, à l'écran, n'a pas été essayée.

## API Lyne Admin

| Environnement | Fonctions essayées | Statut |
| --- | --- | --- |
| PostgreSQL 16.13 (Homebrew) sur le poste de référence, grappe de développement locale | 77 essais : session, cloisonnement entre organisations, rôles, révisions immuables et audit en ajout seul (déclencheurs), conflits, idempotence, médias, synchronisation signée des postes, accès simultanés | **Validé** sur ce poste |
| Autres versions de PostgreSQL, autre système | — | Non essayé |
| Hébergement réel, mandataire TLS, stockage objet, charge | — | Non essayé : l'API n'a jamais été déployée |

## Lyne Admin (interface web)

| Client | Fonctions essayées | Statut |
| --- | --- | --- |
| Navigateur intégré de bureau (moteur Chromium), contre l'API lancée sur ce poste, serveur de développement de Vite | Connexion, organisations et invitation, services, déroulé et historique des révisions, invitation d'un membre, refus du retrait du dernier propriétaire, révocation d'un poste avec confirmation, téléversement d'un fichier vérifié par le serveur, réglages et refus d'une version périmée, journal, vue d'un lecteur (rubriques masquées, actions grisées avec leur motif), largeur de 375 px | **Validé** sur ce navigateur uniquement |
| Même navigateur, **version compilée** de l'interface | Connexion d'un éditeur, rubriques selon son rôle, actions de gestion grisées | **Validé** sur ce navigateur uniquement |
| Client de l'interface exécuté par Node 25.9 (même code que les écrans), contre la vraie API | 10 parcours : session, services et historique, membres et dernier propriétaire, réglages, vrai téléversement et contenu altéré, postes et journal, rôles appliqués par le serveur, cloisonnement, invitation et déconnexion, ralentissement des connexions | **Validé** |
| Safari, Firefox, navigateurs mobiles | — | **Non essayé** |
| Déploiement réel (HTTPS, serveur web, interface et API sous deux noms) | — | **Non essayé** |

## Synchronisation de Lyne Studio avec Lyne Admin

| Environnement | Fonctions essayées | Statut |
| --- | --- | --- |
| Deux postes du moteur de Lyne Studio contre l'API réelle (serveur de développement de Django 5.2.20, PostgreSQL 16.13), sur le poste de référence, par `http://127.0.0.1` | Inscription par clé publique, service reçu identique (nombres, accents, émoji), aller-retour, conflit 409 et ses deux issues, réponse perdue sans doublon, publications hors ligne envoyées au retour du réseau après redémarrage, longue file, cloisonnement entre organisations, révocation | **Validé** sur ce poste |
| La vraie application Lyne Studio, par son écran « Lyne Admin », contre la même API | Inscription, publication, modification vue, republication (révision 2), retrait du lien | **Validé** sur ce poste |
| Médias entre deux postes du moteur, par la vraie API sur ce poste | Image PNG (96 Ko) et vidéo MP4 H.264/AAC (1,5 Mo) de `samples/media` : dépôt avant la publication, reprise après réception, contenu identique à l'octet près, mêmes identifiants ; rien n'est renvoyé à la republication ; refus du serveur de changer un média déjà publié | **Validé** sur ce poste, pour des fichiers de cette taille |
| Vidéo reçue par la vraie application Lyne Studio | Vidéo MP4 H.264 de 1,5 Mo reçue d'un autre poste, vérifiée (taille, empreinte), puis **test de décodage réel réussi**, ajoutée à la bibliothèque | **Validé** sur ce poste (Qt 6.12.1, AVFoundation) |
| Gros médias (centaines de Mo et plus), liaison lente ou coupée en cours de transfert réel | — | **Non essayé** : la coupure n'est essayée que par un serveur d'essai local |
| Clé du poste dans un trousseau macOS (fichier à part, Security.framework de macOS 27.2.1) | Création non exportable, signature acceptée par le serveur, relecture après redémarrage, destruction | **Validé** dans un trousseau d'essai |
| Clé du poste dans le Trousseau de la session d'un utilisateur | — | **Non essayé** : les essais n'écrivent pas dans votre Trousseau. Même code, autre trousseau |
| Serveur hébergé, HTTPS avec certificat public, mandataire TLS, latence réelle | — | **Non essayé** |

## Veille des écrans

| Environnement | Fonctions essayées | Statut |
| --- | --- | --- |
| Écran intégré du MacBook Air M4, macOS 27.2.1, délai de veille de 2 minutes | Demande de maintien vue par le système (`pmset`) seulement quand une sortie est ouverte ou un service à l'antenne ; écran du MacBook en veille au départ, rallumé à la demande (confirmé par le journal d'alimentation du système), puis resté allumé cinq minutes sans aucun geste, alors que son délai de veille est de deux minutes ; le même jour, sans la demande, l'écran s'est éteint plusieurs fois après deux à trois minutes d'inactivité | **Validé** sur ce poste |
| Écran externe réel (HDMI, DisplayPort, USB-C), processeur LED | — | **Non essayé** : aucun écran externe disponible |
| Économiseur d'écran, verrouillage de session, capot fermé, alimentation sur batterie, direct de plusieurs heures | — | **Non essayé** |
| Import d'une vidéo écran en veille, au repos | Échec constaté (aucune image livrée par le système) ; le message en donne désormais la raison | **Limite connue** |
| Windows, Linux | — | **Non pris en charge** : rien n'est écrit ; l'application l'annonce par un bandeau dès qu'une sortie s'ouvre. Repli : régler la veille de l'écran sur « Jamais » |

## Consoles audio, caméras, commutateurs vidéo

Aucun adaptateur écrit, aucun matériel essayé. Les modèles pilotes restent à choisir (voir le compte rendu de Phase 0).

## Ports série

| Port vu par le système | Nature | Fonction essayée | Statut |
| --- | --- | --- | --- |
| `cu.debug-console`, `cu.Bluetooth-Incoming-Port`, port d'écouteurs Bluetooth (et leurs pendants `tty.*`) | Ports virtuels de macOS | Détection et description | **Validé** pour la détection seule |
| Adaptateur USB-série, RS-232/RS-422, caméra VISCA | — | — | Non essayé : aucun matériel. Le bouton « Tester l'ouverture » n'a pas été exercé sur un port réel |

## Historique

| Version | Date | Changement |
| --- | --- | --- |
| 0.1 | 2026-12-09 | Première matrice, fin de Phase 0 |
| 0.2 | 2026-12-10 | Fin de Phase 1 : retour scène sur un second écran virtuel, conversion hors direct par ffmpeg, télécommande Lyne Remote |
| 0.3 | 2026-12-10 | Phase 2, étapes 2.1 à 2.4 : télécommande en protocole 2, liaison chiffrée essayée avec une autorité de test, API Lyne Admin sur PostgreSQL |
| 0.4 | 2026-12-10 | Synchronisation de Lyne Studio avec Lyne Admin, essayée contre la vraie API sur ce poste ; constat sur la veille de l'écran |
| 0.5 | 2026-12-10 | Écrans gardés allumés pendant les sorties et le direct, mesuré sur l'écran intégré |
| 0.6 | 2026-12-10 | Interface Lyne Admin, vérifiée dans un navigateur de bureau contre l'API de ce poste |
| 0.7 | 2026-12-10 | Médias synchronisés avec leurs services, essayés avec de petits fichiers réels |
