# Compte rendu de la Phase 2 — étapes 2.1 à 2.4, synchronisation des services et des médias, interface Lyne Admin

**Date : 10 décembre 2026.** Poste d'essai : MacBook Air M4, macOS 27.2.1, Qt 6.12.1, PostgreSQL 16.13 (détails dans la [matrice de compatibilité](compatibilite/matrice.md)). Ordre de travail suivi : la [préparation technique de la Phase 2](phase-2/preparation-technique.md).

## En bref

Les quatre étapes de la préparation technique sont construites et essayées sur le poste de développement :

- la télécommande parle le **protocole 2** : chaque appareil a sa propre clé, est approuvé sur le poste, reste jumelé après un redémarrage, peut être révoqué à tout moment, et ses commandes sont limitées par des capacités, confirmées après application et jamais appliquées deux fois ;
- sur le réseau, la liaison n'existe **qu'en WSS/HTTPS avec un certificat valide** ; sans lui, elle est indisponible et l'interface dit pourquoi ;
- l'**API Lyne Admin v1** (Django, PostgreSQL) est livrée avec son contrat OpenAPI : comptes, organisations cloisonnées, rôles, services à révisions immuables, médias, postes inscrits, synchronisation, audit ;
- **Lyne Studio se synchronise avec cette API** (ajouté ensuite, à votre demande) : poste inscrit par sa propre clé, publication à la demande avec file hors ligne, réception, conflits sans écrasement ;
- **l'interface web Lyne Admin** existe (commencée après votre validation des modèles) : services et historique, médias, membres et rôles, postes, journal, réglages ;
- **les médias voyagent avec les services** : déposés par le poste qui publie, repris et contrôlés par les autres.

**Le jalon n'est pas atteint en entier.** Le critère 2 (« la PWA se connecte sur les navigateurs mobiles ciblés ») n'a pas pu être vérifié : aucun téléphone réel, aucun certificat d'une autorité publique, aucun vrai réseau Wi-Fi n'a été essayé. La [décision sur le transport](decisions/0001-transport-liaison-locale.md) reste donc **en attente** de vos essais ([protocole d'essai](phase-2/essai-telephones.md)). Trois autres réserves : l'API n'a jamais été déployée (la synchronisation n'a donc été essayée que contre l'API lancée sur ce poste), les médias n'ont été essayés qu'avec de petits fichiers, et Windows n'a toujours pas été compilé. Un constat fait en chemin concernait le direct — Lyne Studio n'empêchait pas la mise en veille des écrans — et a été corrigé ensuite (voir plus bas).

## Ce qui a été réalisé

### 2.1 — Transport de la liaison locale

- Deux modes d'écoute : **ce poste** (boucle locale, pour le navigateur de la régie et les essais) et **réseau local**, uniquement en WSS/HTTPS, TLS 1.2 au minimum.
- Le certificat et sa clé sont fournis par l'organisation pour un nom DNS. Sont refusés : certificat auto-signé ou auto-émis, expiré, pas encore valable, nom non couvert, clé chiffrée ou d'un autre type. Avant d'ouvrir le réseau, le poste se connecte à lui-même avec la vérification complète d'un client.
- **Aucun repli en clair** : sans identité valide, « Ouvrir au réseau local » est indisponible avec son motif.
- Le protocole de commandes est séparé du transport (interface `Transport` côté télécommande), pour pouvoir changer de couche sans le réécrire.
- Livrable demandé : la [décision 0001](decisions/0001-transport-liaison-locale.md), qui expose ce qui est prouvé, ce qui ne l'est pas, le point dur (nom public, certificat, réseau isolé) et les options A (WSS), B (client natif), C (WebRTC).

### 2.2 — Jumelage persistant

- Base locale en **schéma 2** (sauvegarde avant migration, registre des migrations) : appareils jumelés, jumelages proposés, sessions, journal de contrôle en ajout seul.
- Jumelage par **QR code** portant un secret de 128 bits à usage unique, placé dans le fragment de l'adresse (il n'est donc jamais envoyé au serveur de la page), ou par un **code de secours** à six chiffres. Validité de deux minutes, cinq essais au plus, limite de débit par adresse.
- L'appareil crée une clé **ECDSA P-256 non exportable** (WebCrypto, rangée dans IndexedDB), prouve qu'il la détient, puis **attend l'approbation de l'opérateur**, qui choisit le rôle. Le poste ne conserve que la clé publique, et seulement l'empreinte des secrets de jumelage.
- À chaque reconnexion, l'appareil **signe un défi neuf** : il n'existe aucun jeton réutilisable.
- Écran « Télécommandes » : demandes en attente, appareils jumelés, renommer, changer le rôle, ajuster les capacités, révoquer (avec confirmation), fermer les sessions, effacer les appareils révoqués.
- La vérification des signatures est confiée à la bibliothèque du système (Security.framework) : Lyne n'implémente aucune primitive cryptographique.

### 2.3 — Commandes fiables et durcissement

- Chaque commande porte un identifiant, une clé d'idempotence, un numéro de séquence et, au besoin, la révision d'état attendue. Le poste répond `accepted` puis `applied`, ou `rejected`, `failed`, `expired`.
- Une commande répétée n'est appliquée qu'une fois ; une commande trop ancienne expire au lieu d'être appliquée en retard ; une commande perdue avant application peut être représentée.
- Capacités contrôlées par le poste, quel que soit ce qu'affiche la télécommande. Rôles par défaut : Lecture seule, Assistant, Régisseur.
- État diffusé avec une révision croissante (`state.snapshot`, `state.changed`) ; la télécommande n'affiche un changement qu'à réception de l'état confirmé.
- Révocation : la session se ferme aussitôt et la télécommande détruit sa clé.
- En-têtes `Origin` et `Host` vérifiés, politique de contenu limitée au serveur de contrôle, HSTS en liaison chiffrée, limites de débit.
- Lyne Remote réécrite pour le protocole 2 : sans page sécurisée, elle explique pourquoi elle ne peut pas fonctionner et ne propose aucun mode dégradé.

### 2.4 — API Lyne Admin

- Vingt chemins sous `/api/v1/`, décrits dans [docs/api/openapi.yaml](api/openapi.yaml) et dans le [README de l'API](../services/api/README.md).
- **Cloisonnement** par appartenance active à l'organisation ; une organisation étrangère répond comme si elle n'existait pas.
- Rôles `owner`, `admin`, `editor`, `operator`, `viewer`, contrôlés par permissions nommées.
- **Révisions immuables** et **audit en ajout seul**, garantis par des déclencheurs PostgreSQL.
- Concurrence explicite (`ETag`, `If-Match`, `base_revision`) : `409 revision_conflict` sans rien écraser. `Idempotency-Key` sur les écritures sensibles.
- Médias : annonce, téléversement à une adresse temporaire signée, vérification de la taille et de l'empreinte.
- **Synchronisation des postes** : fil des changements par curseur et lots d'opérations idempotentes. Chaque requête est signée par la clé du poste (ECDSA P-256), ne peut être ni altérée ni rejouée, et un poste révoqué est refusé aussitôt.
- **Aucune commande de régie** n'existe côté cloud.

Conformément à la préparation technique, l'interface Lyne Admin n'est pas commencée : elle viendra après validation des modèles.

### Interface Lyne Admin (après validation des modèles)

Détails : [apps/admin/README.md](../apps/admin/README.md).

- Application web React + TypeScript, avec les mêmes outils que Lyne Remote : **aucun paquet nouveau, aucun téléchargement** (installation depuis le magasin local).
- Rubriques : services publiés avec déroulé et **historique des révisions**, médias avec téléversement vérifié par le serveur, membres et rôles, postes Lyne Studio et révocation, journal, réglages.
- L'interface ne montre que ce que le rôle permet et grise le reste avec son motif ; l'API reste seule juge de chaque requête.
- Rien n'est gardé dans le stockage du navigateur ; les refus du serveur sont affichés tels quels ; les actions qui ne se rattrapent pas demandent confirmation.
- L'API a reçu deux lectures pour l'historique des révisions, et une commande de données de démonstration refusée hors développement.
- Les services y sont en **lecture seule** : ils se préparent dans Lyne Studio.

### Médias synchronisés (à votre demande, après l'interface)

Détails : [synchronisation.md](synchronisation.md#les-médias).

- Un média garde le même identifiant sur tous les postes, et son contenu, une fois sur le serveur, ne change plus.
- À la publication, les fichiers que cite le service sont déposés **avant** lui (empreinte calculée hors du fil de l'interface, envoi en flux) ; si le serveur a déjà le contenu, rien n'est renvoyé.
- À la réception, les médias absents de la bibliothèque sont repris en flux ; taille et empreinte sont vérifiées, puis le fichier passe **le même test de décodage réel qu'à l'import** avant d'entrer dans la bibliothèque.
- Rien n'est écrasé sur un poste, un nom venu du serveur ne peut pas sortir du dossier des médias, et un média manquant, refusé ou illisible ne bloque jamais le service : il est signalé.
- Une vidéo reçue écran en veille attend son contrôle sans être redemandée.
- **À l'antenne, aucun transfert automatique** (ni réception, ni reprise de dépôt) : la liaison et le disque restent au direct ; seule une publication faite par l'opérateur envoie alors des fichiers.
- Un fichier absent le jour de la publication part de lui-même à son retour ; les nouveaux fichiers d'un service modifié mais non republié ne partent pas.
- Un serveur qui enverrait plus que la taille annoncée est coupé aussitôt : il ne peut pas remplir le disque d'un poste.
- L'API a reçu quatre points d'entrée signés par les postes ; le poste d'un autre organisme n'atteint ni la fiche ni le contenu d'un média.

### Synchronisation de Lyne Studio (après les quatre étapes)

Détails : [synchronisation.md](synchronisation.md).

- **Clé du poste** dans le Trousseau macOS, non exportable ; le serveur n'en reçoit que la partie publique. Sans magasin protégé (toute autre plateforme aujourd'hui), pas de synchronisation.
- **Inscription depuis Lyne Studio** : adresse en HTTPS, compte administrateur ou propriétaire, choix de l'organisation. Le mot de passe n'est ni gardé ni journalisé ; la session est refermée aussitôt.
- **Publier** est un geste de l'opérateur. La publication est figée dans une file de la base locale (schéma 3), survit au redémarrage, et n'est jamais appliquée deux fois par le serveur.
- **Recevoir** est automatique. Un service fermé et non modifié suit le serveur ; **le service ouvert n'est jamais remplacé sans l'opérateur**, et jamais à l'antenne. Appliquer une révision reçue est annulable.
- **Conflit** : rien n'est écrasé. « Garder ma version » la publie au-dessus de celle du serveur ; « Prendre celle du serveur » met d'abord la version du poste de côté.
- **Poste révoqué** : il s'arrête de synchroniser, le dit, et garde son travail.
- **Écran « Lyne Admin »** dans Lyne Studio ; chaque bouton inactif dit pourquoi.
- **Forme canonique JSON** identique côté poste et côté serveur, contrôlée par des vecteurs partagés.

## Vérifications effectuées

Toutes sur le poste de développement, le 10 décembre 2026.

| Vérification | Résultat |
| --- | --- |
| Tests de Lyne Studio, compilation de mise au point | 19 suites, 257 cas, tous réussis, plus un garde-fou sur le code source (62 s) |
| Tests de Lyne Studio, compilation de publication **depuis zéro** | 19 suites et le garde-fou réussis |
| Autotest complet sur la vraie application (deux écrans virtuels, simulateur OBS, débranchement, arrêt et relance du programme) | 30 essais, 0 échec, 1 non essayé (la synchronisation contre une vraie API, faite par le script ci-dessous), aucune erreur QML ; réussi aussi en partant d'un écran en veille |
| Veille des écrans : mesure de cinq minutes sur l'écran intégré (`--check-display-awake 300`) | Écran en veille au départ, rallumé à la demande, resté allumé 300 s sans aucun geste (délai de veille : 2 minutes) |
| Synchronisation de bout en bout : deux postes du vrai moteur contre la **vraie API** sur ce poste (`tools/sync-e2e.sh`) | 13 scénarios réussis, sur les deux compilations, dont deux avec de vrais fichiers PNG et MP4 ; aucune erreur interne côté serveur |
| Synchronisation par la vraie application, écran « Lyne Admin », contre la même API | 5 essais, 0 échec : inscription, publication avec ses deux médias, révision 2, retrait ; une vidéo publiée par un autre poste y est reçue et passe le vrai test de décodage |
| Lyne Remote : vérification de types et compilation | Sans erreur |
| Lyne Remote : client du protocole | 33 essais réussis (vraies clés WebCrypto, signatures vérifiées) |
| Lyne Remote de bout en bout contre le vrai serveur | 2 parcours réussis : sur ce poste, puis en WSS avec une autorité de test et vérification complète |
| Lyne Remote dans un navigateur de bureau, sur ce poste, largeur 375 px | Jumelage par l'adresse du QR code, secret retiré de l'adresse, clé non exportable, commandes appliquées, reconnexion par signature, révocation |
| API : essais sur PostgreSQL 16.13 | 77 essais réussis, dont 4 avec de vraies transactions simultanées |
| Lyne Admin : client et règles d'affichage | 17 essais réussis (faux serveur) |
| Lyne Admin de bout en bout contre la vraie API (`tools/admin-e2e.sh`) | 10 parcours réussis, rôle par rôle ; aucune erreur interne côté serveur |
| Lyne Admin dans un navigateur de bureau, serveur de développement puis version compilée | Connexion, services et historique, invitation, refus du dernier propriétaire, révocation, téléversement, version périmée refusée, vue d'un lecteur et d'un éditeur, largeur de 375 px ; aucune erreur de script |
| API : contrat OpenAPI | Généré et validé sans avertissement |
| API : migrations | Appliquées sur une base neuve et sur la base de développement existante |

Deux précisions sur la portée de ces essais :

- Les essais chiffrés utilisent une **autorité de certification de test** créée par `openssl`, à laquelle le client fait confiance explicitement. Ils prouvent que le logiciel refuse ce qu'il doit refuser ; ils ne prouvent rien sur un téléphone.
- La synchronisation est essayée contre l'API **lancée sur ce poste** (serveur de développement de Django, `http://127.0.0.1`, base jetable). La clé du poste y est gardée dans un vrai trousseau macOS, mais **à part** : les essais n'écrivent jamais dans le Trousseau de votre session. Rien n'est établi sur un serveur hébergé, un certificat public ou une latence réelle.
- L'essai « un lecteur du fil ne manque rien pendant que des postes écrivent » est un contrôle de non-régression sous charge légère. Ce qui garantit l'ordre du fil est le verrou par organisation, vérifié par un essai déterministe (en neutralisant le verrou, cet essai échoue).

## Critères d'acceptation du jalon

| # | Critère | État | Preuve et réserve |
| --- | --- | --- | --- |
| 1 | Aucune commande en clair ; aucun certificat invalide accepté | **Vérifié sur le poste** | Le réseau local ne s'ouvre qu'en TLS ; certificats invalides refusés ; client en clair sans réponse ; pas de repli. Réserve : le mode « ce poste » est en clair, mais limité à la boucle locale |
| 2 | La PWA se connecte sur les navigateurs mobiles ciblés ; sinon mode indisponible clair | **Non atteint** | Seconde moitié vérifiée (poste et télécommande disent pourquoi). Première moitié **non vérifiée** : aucun téléphone, aucun certificat public |
| 3 | Approbation sur le poste avant toute session ; jumelage qui expire et résiste aux essais répétés | **Vérifié** | Essais du serveur de contrôle (approbation, expiration, verrouillage après cinq erreurs, limite de débit) et autotest |
| 4 | Appareils conservés après redémarrage ; révocation immédiate | **Vérifié** | Essais du serveur, et autotest qui arrête puis relance le vrai programme |
| 5 | Permissions contrôlées côté serveur | **Vérifié** | Une commande hors capacités est refusée par le poste, même envoyée à la main |
| 6 | Commandes dupliquées appliquées une fois ; issue toujours connue | **Vérifié** | Essais du serveur et de bout en bout (coupure juste après l'envoi : appliquée une seule fois) |
| 7 | Le hors-ligne ne bloque ni l'affichage ni la navigation locale | **Vérifié sur le poste** | La synchronisation est asynchrone et bornée par des délais : serveur coupé, publication mise en file, poste arrêté puis relancé, tout repart au retour du serveur. L'autotest complet du direct tourne sans API. Réserve : l'essai coupe la liaison, il ne mesure pas la fluidité de l'affichage pendant la coupure |
| 8 | Deux organisations ne peuvent ni se lire ni se modifier, même en changeant un UUID | **Vérifié côté API** | Essais de cloisonnement (membres et postes), identifiants échangés dans l'adresse et dans le corps |
| 9 | Synchronisation conflictuelle : `409` explicite, contenu local préservé | **Vérifié de bout en bout sur le poste** | Deux postes réels du moteur contre la vraie API : le second reçoit le 409, garde son contenu, et les deux issues (garder la mienne, prendre celle du serveur en gardant la mienne en copie) sont essayées |
| 10 | Aucun secret dans les journaux, exports ou diagnostics | **Vérifié** | Journal technique, journal de contrôle, base locale et audit de l'API contrôlés par essais. Il n'existe pas encore d'export de diagnostic propre à la liaison |

## Ce qui n'est pas fait ou pas vérifié

**Jamais essayé :**

- un téléphone ou une tablette (Safari iOS, Chrome Android), un vrai réseau Wi-Fi, un certificat d'une autorité publique, la résolution du nom du poste sur le réseau de la régie ;
- l'installation de Lyne Remote comme application et son service worker (le navigateur d'essai les refuse) ;
- l'écran « Télécommandes » manipulé à la souris par un opérateur (l'autotest appelle les mêmes actions, sans la souris) ;
- Windows : jamais compilé. La vérification des signatures n'existe que pour macOS ; ailleurs, la télécommande est fermée plutôt que mal protégée ;
- l'API hors du poste de développement : aucun hébergement, aucun mandataire TLS, aucune mesure de charge ; la synchronisation n'a donc jamais traversé un vrai réseau ;
- un **gros média** (centaines de Mo) : les essais portent sur une image de 96 Ko et une vidéo de 1,5 Mo ; ni la durée d'un dépôt réel, ni une coupure en cours de transfert sur un vrai réseau n'ont été éprouvées ;
- la clé du poste dans le Trousseau de **votre session** (les essais utilisent un trousseau à part), et le comportement du Trousseau après recompilation d'une application non signée ;
- l'écran « Lyne Admin » de Lyne Studio manipulé à la souris par un opérateur ;
- l'interface web Lyne Admin dans un autre navigateur que celui de l'outil de développement (Safari, Firefox, mobiles), et son déploiement réel.

**Pas encore écrit :**

- Lyne Audience ;
- dans Lyne Admin : l'édition des services, l'aperçu et le téléchargement des médias, le changement de mot de passe, l'envoi des invitations par e-mail ;
- la synchronisation des chants, des traductions et des thèmes personnels de la bibliothèque ;
- pour les médias : la reprise d'un transfert interrompu, le dédoublonnage par contenu, la suppression d'un média du serveur ;
- le maintien des écrans allumés sous Windows (fait pour macOS, voir plus bas) ;
- le magasin de la clé du poste pour Windows ;
- l'import de la clé TLS dans le Trousseau (seul le chemin du fichier est retenu ; le poste avertit si le fichier est lisible par d'autres comptes) ;
- la purge configurable du journal de contrôle ;
- le stockage objet des médias, leur téléchargement par les postes, l'envoi des invitations par e-mail ;
- les adaptateurs audio, vidéo et de diffusion.

## Écarts et décisions prises en cours de route

- **Points d'entrée ajoutés** au tableau de la préparation technique, pour que les parcours soient complets : session (`auth/*`), acceptation d'une invitation, inscription d'un poste, cible du téléversement.
- **Authentification des postes** : requête signée par la clé du poste plutôt qu'un jeton, dans l'esprit de la préparation technique (pas de secret réutilisable côté serveur).
- **Écritures d'une organisation traitées une à une** : choix de sûreté pour l'ordre du fil de synchronisation, au prix d'un débit d'écriture limité par organisation.
- **Une opération de synchronisation en conflit ou rejetée est close** : après fusion, le poste en publie une nouvelle.
- **Rôles de la liaison locale** : les capacités par défaut d'Assistant et de Régisseur sont une proposition (voir le [guide de régie](utilisation.md)) ; elles restent à confirmer.

### Défauts trouvés et corrigés pendant la vérification

- Une commande perdue avant d'être appliquée bloquait son identifiant et ne pouvait plus être représentée.
- Un refus pour débit dépassé prolongeait lui-même le blocage.
- Un certificat auto-émis sans l'attribut d'autorité échappait au contrôle « auto-signé ».
- Synchronisation : une opération en conflit, représentée dans un nouveau lot, était rendue avec un statut 200 ; l'identifiant d'une opération était commun à toutes les organisations ; un corps trop volumineux recevait une page d'erreur au lieu d'un refus structuré ; l'ordre du fil n'était pas garanti sous écritures simultanées.
- Autotest : la vérification « télécommande toujours jumelée après redémarrage » échouait à tort (comparaison d'un nom accentué) ; le produit, lui, conservait bien l'appareil. La même faute s'est reproduite dans un essai de la synchronisation : un garde-fou lancé avec les tests l'interdit désormais.
- Forme canonique : Qt écrit `0.0001` sous la forme `1e-04`, que le serveur réécrit autrement ; une publication contenant une telle valeur aurait été rejetée. Trouvé par les vecteurs partagés avant tout essai réel.
- Serveur : un manifeste contenant un caractère nul provoquait une erreur interne au lieu d'un refus.
- Moteur : le garde-fou « le serveur n'a statué sur rien » se déclenchait à tort quand une seconde publication entrait dans la file pendant le traitement de la première.
- Trousseau : l'attribut « non exportable » placé au mauvais niveau est ignoré sans erreur par macOS ; la clé restait exportable. Trouvé par une sonde, corrigé, et contrôlé après chaque création.
- Script de bout en bout : il échouait avec un dossier de sortie relatif.
- Lyne Admin : une élision fautive dans les motifs de refus (« de ajouter »), des libellés techniques en anglais dans le journal, et un essai de bout en bout qui se heurtait à la limite de connexions du serveur — laquelle fonctionne donc bien, et a désormais son propre essai.

### Constat sur la veille de l'écran

Pendant ces essais, l'import de la vidéo d'exemple a échoué trois fois de suite (« aucune image n'a pu être décodée »), puis est repassé sans changement de code. Le journal d'alimentation du Mac montre que **l'écran était éteint** pendant ces essais, et rallumé ensuite : écran en veille, macOS ne livre plus les images vidéo décodées.

Le constat dépassait les essais : Lyne Studio ne demandait pas au système de garder les écrans allumés pendant un direct. **C'est corrigé** :

- tant qu'une sortie (Assemblée, retour scène, écran de test) est ouverte ou qu'un service est à l'antenne, Lyne demande à macOS de ne pas éteindre les écrans, et rend cette demande dès que ce n'est plus le cas ;
- si les écrans sont déjà en veille à ce moment-là (direct lancé depuis une télécommande, par exemple), ils sont rallumés ;
- la barre d'état l'indique (« veille empêchée ») ; si le système refuse, ou sur une plateforme où rien n'est écrit, un bandeau le dit au lieu de laisser croire que la veille est empêchée.

**Mesuré sur ce Mac** avec `lyne-studio --check-display-awake 300` : écran du MacBook en veille au départ, rallumé à la demande (confirmé par le journal d'alimentation du système), puis resté allumé cinq minutes sans aucun geste, alors que son délai de veille est de deux minutes. La première mesure avait donné l'inverse : l'écran s'était éteint 33 secondes avant son début, et la demande de maintien ne rallume pas un écran déjà éteint. C'est ce qui a fait ajouter le rallumage, et corriger le diagnostic, qui rendait alors un verdict trompeur.

Deux autres défauts ont été trouvés au passage : mon script d'essai rallumait l'écran *avant* de demander son maintien, et l'écran se rendormait dans l'intervalle ; et l'autotest s'arrêtait brutalement, sans rapport, quand le service d'essai n'avait pas pu être construit. Les deux sont corrigés ; l'autotest garde désormais lui-même l'écran allumé. Un rapport d'arrêt brutal de cet autotest a été écrit par macOS dans `~/Library/Logs/DiagnosticReports/`.

**Non vérifié** : un écran externe réel, l'économiseur d'écran, le verrouillage de session, le capot fermé, un direct de plusieurs heures. Par prudence, la veille de l'écran reste à régler sur « Jamais » sur un Mac de régie.

## Ce qui a été installé ou créé sur ce poste

- Avec votre accord : les paquets Python de l'API dans `services/api/.venv` (Django, Django REST Framework, psycopg, drf-spectacular, cryptography et leurs dépendances) et trois paquets de types dans `apps/remote`.
- Une base PostgreSQL de développement privée au dépôt (`build/pg/`, sans écoute réseau), **arrêtée** à la fin du travail, et une clé secrète de développement dans `build/`. Rien de cela n'est dans Git. Les essais de synchronisation y créent une base jetable, supprimée à la fin.
- Des trousseaux d'essai, dans des dossiers temporaires et dans `out/` : **rien n'a été écrit dans le Trousseau de votre session**, et la liste de vos trousseaux n'a pas changé (un essai le contrôle).
- Pendant les essais, l'écran du Mac est rallumé et maintenu allumé (`caffeinate`), le temps du script.
- Votre document de préparation, copié tel quel dans `docs/phase-2/`.
- Rien n'a été poussé : la branche `phase-2` n'existe que sur ce Mac.

## Points à trancher

Ceux de la préparation technique (section 9), avec ce que le travail a appris :

1. **Domaine, certificats et résolution de nom sur un réseau isolé** — c'est le point dur de la décision 0001. Les essais sur téléphones diront si l'option WSS suffit ou s'il faut un client natif.
2. **Identité cloud** — comptes Django locaux aujourd'hui ; un fournisseur OIDC reste possible sans toucher au protocole local.
3. **Limites de stockage, durée de conservation de l'audit, suppression d'une organisation** — rien n'est supprimable pour l'instant ; les déclencheurs prévoient une purge encadrée, à définir.
4. **Rôles et commandes d'Assistant et de Régisseur** — à confirmer à partir de la proposition livrée.
5. **Matériel pilote** — inchangé.

S'y ajoutent les licences (psycopg est sous LGPL ; l'inventaire complet reste à faire, voir [installation](installation.md)).

## Reproduire

```bash
cmake --build --preset macos-debug && ctest --preset macos-debug
```

```bash
tools/selftest-macos.sh
```

```bash
cd apps/remote && pnpm build && pnpm test && pnpm e2e
```

```bash
tools/dev-postgres.sh start
```

```bash
cd services/api && LYNE_ALLOW_DEV_KEY=1 .venv/bin/python manage.py test core
```

```bash
tools/sync-e2e.sh
```

```bash
tools/dev-postgres.sh stop
```

## Prochaine étape

1. **Vos essais sur téléphones**, avec un vrai nom de domaine et un certificat public, en suivant le [protocole d'essai](phase-2/essai-telephones.md) ; puis la décision 0001.
2. Votre validation des modèles et des rôles de l'API.
3. Vérifier le maintien des écrans sur un vrai écran externe, pendant la durée d'un culte.
4. Un premier essai de la synchronisation contre une API hébergée en HTTPS, avec la clé dans le Trousseau de votre session.
5. Essayer l'interface Lyne Admin dans les navigateurs de votre équipe, puis décider de sa forme de déploiement.
6. Essayer la synchronisation avec vos vrais médias de culte (vidéos de plusieurs centaines de Mo) sur votre réseau.
7. Ensuite : l'édition des services dans Lyne Admin, ou la suite de la Phase 2 (adaptateurs audio, vidéo et diffusion).
