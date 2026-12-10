# Compte rendu de la Phase 1 — MVP régie

**Date : 10 décembre 2026.** Poste d'essai : MacBook Air M4, macOS 27.2.1, Qt 6.12.1 (détails dans la [matrice de compatibilité](compatibilite/matrice.md)).

## En bref

Lyne Studio est passé d'un prototype technique à une régie qui prépare et conduit un service complet sur macOS : services et déroulé, chants, Bible importée, médias, éditeur simple, thèmes, raccourcis, sortie Assemblée, retour scène, mode répétition, reprise après arrêt, journal, export `.lyne-show`, et télécommande web Lyne Remote sur le réseau local. Le moteur reste natif (C++/Qt) ; seule la télécommande est une page web.

Tout ce qui est annoncé « vérifié » ci-dessous l'a été par des tests automatiques ou par l'autotest qui pilote la vraie application. **Trois réserves importantes** : aucun matériel réel n'a été essayé (écrans virtuels, simulateur OBS, aucun téléphone) ; Windows n'a jamais été compilé ; aucun opérateur humain n'a encore manipulé l'interface à la souris.

## Ce qui a été réalisé

### Régie (Lyne Studio)

| Domaine | Réalisé |
| --- | --- |
| Stockage | Base locale SQLite (WAL, schéma versionné, sauvegarde avant migration, refus d'une base plus récente), bibliothèque de thèmes, médias, chants, traductions et services, provenance et statut de droits sur chaque contenu importé |
| Services et déroulé | Créer, ouvrir, renommer, copier, supprimer ; sections, chants, passages bibliques, annonces, médias, comptes à rebours, éléments libres ; réordonner, dupliquer, masquer ; enregistrement à chaque modification ; annuler / rétablir sur cent niveaux ; suppression confirmée |
| Chants | Import et édition en texte ([format](formats/chant-texte.md)), sections, reprises, découpage en diapositives, recherche sans accents |
| Bible | Import d'une traduction au [format lyne-bible](formats/bible-json.md), références libres (`Jn 3.16-18`), recherche de mots ; aucune traduction fournie |
| Médias | Import avec test de décodage réel, identification du codec, refus motivé, conversion hors direct par `ffmpeg` s'il est installé (original conservé), média manquant signalé et « relié » |
| Éditeur et thèmes | Inspecteur d'élément, de diapositive et d'objet (texte et forme ; position, taille, couleur, alignement) ; fond de diapositive au choix : thème, couleur ou média de la bibliothèque ; cinq thèmes intégrés, thèmes personnels ; retour au thème |
| Direct | Programme, pointeur et sélection distincts ; suivant, précédent, envoi en direct ; noir, sécurité, effacer texte / média / tout ; mode répétition ; lecture, pause et arrêt du média |
| Sorties | Rôle par écran (Assemblée, retour scène), identification et mire de test, appliquer / annuler / restaurer, rétablissement au lancement ; retour scène configurable, miroir, message privé ; perte et retour d'un écran |
| Récupération | Dernier service rouvert au lancement ; reprise proposée à la dernière diapositive, jamais appliquée d'office ; export et import `.lyne-show` sans écrasement ; sauvegarde de la base |
| Exploitation | Journal consultable et exportable, raccourcis personnalisables, charge processeur, mémoire, espace disque faible, ports série détectés, état OBS en lecture |
| Télécommande | Serveur de contrôle version 1 : code à usage unique, **confirmation sur le poste avec attribution d'un rôle**, jetons révocables, filtrage par rôle, journalisation ; QR code généré sur le poste ; page Lyne Remote servie par l'application |

### Télécommande (Lyne Remote)

PWA React 19 + TypeScript, compilée par Vite : jumelage par QR code ou saisie, attente de la confirmation du poste, direct en cours et suivant, Précédent / Suivant, sorties, média, déroulé (choisir puis confirmer), affichage selon le rôle, reprise par jeton, état hors ligne explicite. Une commande n'est jamais montrée réussie sans confirmation du poste.

### Documentation et outils

Guide de régie, architecture, quatre formats documentés, protocole de contrôle version 1, matrice de compatibilité 0.2, guide d'installation ; contenus d'exemple originaux (chant, « traduction » au texte fictif, médias synthétiques) ; hôte d'essai du serveur de contrôle ; générateur d'icônes.

## Vérifications effectuées

| Vérification | Résultat |
| --- | --- |
| Tests Qt de Lyne Studio (`ctest`), mode mise au point | 10 suites, 145 cas, 0 échec |
| Mêmes tests après compilation « publication » depuis zéro | 10 suites, 0 échec |
| Autotest de bout en bout (`tools/selftest-macos.sh`) : vraie application, deux écrans virtuels, simulateur OBS, débranchement, puis arrêt et relance du programme | 26 essais, 0 échec, 0 non essayé |
| Tests du client de Lyne Remote sous Node (`pnpm test`) | 26 cas, 0 échec |
| Essai de bout en bout du client de Lyne Remote contre le vrai serveur de contrôle (`pnpm e2e`) | Réussi |
| Lyne Remote dans un navigateur de bureau, largeur 375 px, servie par le serveur de Lyne Studio | Parcours fait à la main : jumelage par adresse de QR code et par saisie, mauvais code, confirmation, rôles Régisseur et Assistant, Suivant, Noir, envoi d'un élément, coupure, session périmée |
| QR codes | 9 textes (versions 1 à 9, accents compris) relus par le décodeur de macOS |
| Paquets `.lyne-show` | Aller-retour entre deux bibliothèques, relecture par `unzip -t`, archives endommagées ou piégées refusées |

Ce que couvrent les suites de tests :

| Suite | Cas | Objet |
| --- | --- | --- |
| `tst_content` | 34 | Chants, références bibliques, import de traduction, fabrication des diapositives |
| `tst_session` | 22 | Document de service, annulation, résolution des diapositives, session de direct, répétition, reprise |
| `tst_control_server` | 19 | Jumelage, confirmation, rôles, jetons, révocation, verrouillage, origines |
| `tst_library` | 10 | Base, migrations, sauvegarde, bibliothèque |
| `tst_output_routing` | 10 | Machine à états de la sortie et perte d'écran |
| `tst_obs_adapter` | 12 | Adaptateur OBS contre le simulateur, pannes comprises |
| `tst_qr_code` | 12 | Structure des QR codes et relecture par le système |
| `tst_media_probe` | 9 | Décodage réel des médias d'essai |
| `tst_remote_http` | 9 | Serveur de la page, chemins refusés, couplage au serveur de contrôle |
| `tst_show_package` | 8 | Archives ZIP et paquets `.lyne-show` |

Captures de l'autotest : [docs/phase-1/captures/](phase-1/captures/).

## Critères d'acceptation V1

| № | Critère | État en fin de Phase 1 |
| --- | --- | --- |
| 1 | Créer, enregistrer, fermer et rouvrir un service sans perte | **Vérifié**, y compris après arrêt réel du programme |
| 2 | Ajouter chant, passage biblique importé, image, vidéo, annonce | **Vérifié** avec les contenus d'exemple |
| 3 | Prévisualiser, envoyer en direct, suivant, retour en arrière | **Vérifié** |
| 4 | Contenu sur l'écran principal et contenu distinct sur le retour scène | **Vérifié sur écrans virtuels** — à refaire sur écrans réels |
| 5 | Noir et sécurité immédiats, sans perdre l'état | **Vérifié** |
| 6 | Débrancher puis reconnecter un écran | **Vérifié avec un écran virtuel** — à refaire avec un câble réel |
| 7 | Jumeler une télécommande sur le LAN ; succès reflété, coupure sans faux succès | **Vérifié sur la boucle locale.** L'écoute sur le réseau local existe mais n'a été essayée avec aucun second appareil |
| 8 | Fonctions principales sans Internet, puis synchronisation | Sans Internet : **vérifié** (rien ne sort du poste). Synchronisation : Phase 2, pas commencée |
| 9 | Suggestion IA en attente de validation | Phase 3, pas commencé |
| 10 | Média ou contenu manquant signalé, application intacte | **Vérifié** |
| 11 | Aucune action majeure n'est un simple placeholder | **Vérifié par relecture et par l'autotest** : ce qui n'existe pas est grisé avec sa phase. Non vérifié par un opérateur humain |
| 12 | Procédures de lancement et de configuration documentées | Fait pour Lyne Studio et Lyne Remote sur macOS ; Windows non vérifié |
| 13 – 15 | Console audio, caméra ou régie vidéo, encodeur pilotes | Phase 2, pas commencé ; modèles pilotes à choisir |
| 16 | Contrôler un flux OBS : démarrage, état, arrêt | État lu sur **simulateur** uniquement ; démarrage et arrêt pas encore écrits (Phase 2) |
| 17 | Média au codec non pris en charge : prévenir, proposer une conversion, préserver l'original | **Vérifié** (WebM/VP9 refusé, converti par ffmpeg 8.1.1, original intact) |
| 18 | Périphérique non reconnu ou non validé identifié comme tel | Partiel : chaque adaptateur porte son niveau de certification, le simulateur OBS est marqué « non certifié », les ports série sont listés sans compatibilité annoncée. Aucun périphérique réel essayé |

## Ce qui n'est pas pris en charge ou pas vérifié

**Matériel et plateformes**

- Aucun écran externe réel, processeur LED, carte de capture, console, caméra ou encodeur n'a été essayé.
- Aucun téléphone ni tablette : Lyne Remote n'a tourné que dans un navigateur de bureau, sur la boucle locale. Ni le Wi-Fi réel, ni la lecture du QR code par un appareil photo, ni l'éventuelle demande du pare-feu de macOS n'ont été rencontrés.
- OBS réel non essayé (non installé sur le poste).
- Windows : jamais compilé ni exécuté.
- Performances mesurées en 720p à 30 i/s seulement ; 1080p60, 4K, fichiers longs et seuils de charge restent à mesurer.
- Le son n'a été vérifié que par le décodage : personne ne l'a écouté.

**Interface**

- Les gestes manuels dans Lyne Studio (clics, glisser-déposer, boîtes de choix de fichier, menus natifs) n'ont pas été exercés à la main. L'autotest appelle les mêmes fonctions que l'interface et contrôle les fenêtres par captures, ce qui ne remplace pas une séance avec un opérateur.
- Interface en français seulement. Les textes passent par les mécanismes de traduction (Qt, dictionnaire de la PWA) mais aucun fichier de traduction anglais n'est produit.

**Télécommande**

- Liaison locale **non chiffrée** : à réserver au réseau de la régie.
- Les appareils jumelés ne survivent pas à la fermeture de Lyne Studio ni à l'arrêt du serveur : il faut les jumeler de nouveau.
- Service worker et installation comme application non vérifiés (le navigateur d'essai refuse les service workers ; sur le réseau local en HTTP, les navigateurs ne les autorisent pas).
- Vérification de types TypeScript incomplète : elle demande trois paquets de définitions (`@types/react`, `@types/react-dom`, `@types/node`) qui ne faisaient pas partie des téléchargements approuvés. Les modules sans React sont vérifiés en mode strict ; les fichiers d'interface `.tsx` et les essais ne le sont pas par le compilateur (ils sont couverts par les essais d'exécution).

**Fonctions**

- Bible : une référence couvre un seul chapitre ; 66 livres ; pas de mise en forme des versets ; aucun convertisseur depuis d'autres formats.
- Chants : quatre lignes par diapositive, non réglable dans l'interface.
- Éditeur : pas de déplacement d'objet à la souris sur la diapositive (position et taille se règlent par valeurs), pas d'objet image ajouté depuis l'inspecteur (le format et le rendu le prévoient ; une image se met en fond), pas de transitions.
- `.lyne-show` : moins de 4 Gio ; n'emporte pas les chants ni les traductions de la bibliothèque.
- Sauvegarde de la base sans les fichiers médias ; pas de sauvegarde planifiée.
- OBS en lecture seule ; « Muet programme » et « Caméra secours » grisés (Phase 2).
- Application ni signée ni notarisée, pas d'installateur.
- Licences : la vérification module par module de Qt et l'inventaire des licences des dépendances npm restent à faire avant toute diffusion.

## Écarts et décisions prises en cours de phase

- **Archives ZIP et QR codes écrits dans le projet**, sans bibliothèque tierce : périmètre réduit (ZIP sans compression, QR jusqu'à 180 octets), mais aucune dépendance ni licence supplémentaire, et aucun appel à un service extérieur pour le QR code.
- **Page de la télécommande servie sur un port distinct** (48621) du serveur de contrôle (48620), par un serveur HTTP minimal en lecture seule.
- **Code de jumelage dans le fragment de l'adresse** du QR code : il n'est pas envoyé au serveur HTTP.
- **Confirmation sur le poste activée par défaut** ; l'opérateur peut la désactiver, avec avertissement.
- **Hors ligne, la télécommande garde affichés** le dernier état et les boutons, grisés avec le motif, plutôt que de les faire disparaître (défaut constaté à l'écran pendant l'essai et corrigé).
- **Correction** : un service sans date ne pouvait pas être enregistré (trouvé par les tests des paquets).
- **Ajout en fin de phase** : le moteur savait afficher un média en fond de diapositive mais aucun bouton ne le proposait ; « Utiliser en fond de diapositive » a été ajouté à la bibliothèque de médias, avec son essai dans l'autotest.
- **Paquets npm** : seuls les cinq paquets approuvés ont été installés (react, react-dom, typescript, vite, @vitejs/plugin-react) et leurs dépendances.
- **Dépôt** : historique local sur la branche `phase-1-mvp`, un commit par jalon vérifié. Rien n'a été poussé ni publié.

## Reproduire

```bash
cd apps/remote && pnpm install && pnpm build && pnpm test
```

```bash
cmake --preset macos-debug && cmake --build --preset macos-debug && ctest --preset macos-debug
```

```bash
cd apps/remote && pnpm e2e
```

```bash
tools/selftest-macos.sh
```

## Prochaine étape : Phase 2

La Phase 2 (intégrations audiovisuelles, Lyne Admin, synchronisation, Audience) dépend de décisions et de moyens qui ne peuvent pas être inventés :

1. **Matériel pilote** : références exactes de la console audio, de la caméra ou du commutateur, et de l'encodeur à intégrer en premier, avec accès au matériel pour les essais. Sans matériel, seuls des simulateurs « non certifiés » sont possibles.
2. **Essais réels de la Phase 1** : un écran externe et un vidéoprojecteur ou mur LED, un iPhone et un téléphone Android sur le Wi-Fi de la régie, un OBS installé, et une séance avec un opérateur.
3. **Windows** : un poste pour compiler et porter (enveloppes natives, autotest).
4. **Serveur** : accord pour installer Python, Django 5.2 LTS, Django REST Framework et PostgreSQL sur le poste de développement, et choix d'hébergement pour plus tard.
5. **Licence Qt** : LGPL ou licence commerciale, à trancher avant toute diffusion.

Travaux qui ne dépendent d'aucune de ces décisions et peuvent commencer aussitôt : chiffrement de la liaison locale et appareils jumelés persistants, traduction anglaise, modèle de données et API du serveur, squelette de Lyne Admin, commandes de diffusion OBS contre le simulateur.
