# Compte rendu de la Phase 2 — étapes 2.1 à 2.4

**Date : 10 décembre 2026.** Poste d'essai : MacBook Air M4, macOS 27.2.1, Qt 6.12.1, PostgreSQL 16.13 (détails dans la [matrice de compatibilité](compatibilite/matrice.md)). Ordre de travail suivi : la [préparation technique de la Phase 2](phase-2/preparation-technique.md).

## En bref

Les quatre étapes de la préparation technique sont construites et essayées sur le poste de développement :

- la télécommande parle le **protocole 2** : chaque appareil a sa propre clé, est approuvé sur le poste, reste jumelé après un redémarrage, peut être révoqué à tout moment, et ses commandes sont limitées par des capacités, confirmées après application et jamais appliquées deux fois ;
- sur le réseau, la liaison n'existe **qu'en WSS/HTTPS avec un certificat valide** ; sans lui, elle est indisponible et l'interface dit pourquoi ;
- l'**API Lyne Admin v1** (Django, PostgreSQL) est livrée avec son contrat OpenAPI : comptes, organisations cloisonnées, rôles, services à révisions immuables, médias, postes inscrits, synchronisation, audit.

**Le jalon n'est pas atteint en entier.** Le critère 2 (« la PWA se connecte sur les navigateurs mobiles ciblés ») n'a pas pu être vérifié : aucun téléphone réel, aucun certificat d'une autorité publique, aucun vrai réseau Wi-Fi n'a été essayé. La [décision sur le transport](decisions/0001-transport-liaison-locale.md) reste donc **en attente** de vos essais ([protocole d'essai](phase-2/essai-telephones.md)). Trois autres réserves : l'API n'a jamais été déployée, Lyne Studio ne se synchronise pas encore avec elle, et Windows n'a toujours pas été compilé.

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

## Vérifications effectuées

Toutes sur le poste de développement, le 10 décembre 2026.

| Vérification | Résultat |
| --- | --- |
| Tests de Lyne Studio, compilation de mise au point | 13 suites, 185 cas, tous réussis (41 s) |
| Tests de Lyne Studio, compilation de publication **depuis zéro** | 13 suites réussies |
| Autotest complet sur la vraie application (deux écrans virtuels, simulateur OBS, débranchement, arrêt et relance du programme) | 28 essais, 0 échec, 0 non essayé, aucune erreur QML |
| Lyne Remote : vérification de types et compilation | Sans erreur |
| Lyne Remote : client du protocole | 33 essais réussis (vraies clés WebCrypto, signatures vérifiées) |
| Lyne Remote de bout en bout contre le vrai serveur | 2 parcours réussis : sur ce poste, puis en WSS avec une autorité de test et vérification complète |
| Lyne Remote dans un navigateur de bureau, sur ce poste, largeur 375 px | Jumelage par l'adresse du QR code, secret retiré de l'adresse, clé non exportable, commandes appliquées, reconnexion par signature, révocation |
| API : essais sur PostgreSQL 16.13 | 61 essais réussis, dont 4 avec de vraies transactions simultanées |
| API : contrat OpenAPI | Généré et validé sans avertissement |
| API : migrations | Appliquées sur une base neuve et sur la base de développement existante |

Deux précisions sur la portée de ces essais :

- Les essais chiffrés utilisent une **autorité de certification de test** créée par `openssl`, à laquelle le client fait confiance explicitement. Ils prouvent que le logiciel refuse ce qu'il doit refuser ; ils ne prouvent rien sur un téléphone.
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
| 7 | Le hors-ligne ne bloque ni l'affichage ni la navigation locale | **Tenu par construction** | Lyne Studio n'appelle aucun service distant : tout l'autotest tourne sans API. Le client de synchronisation n'existant pas encore, ce critère sera à revérifier quand il sera écrit |
| 8 | Deux organisations ne peuvent ni se lire ni se modifier, même en changeant un UUID | **Vérifié côté API** | Essais de cloisonnement (membres et postes), identifiants échangés dans l'adresse et dans le corps |
| 9 | Synchronisation conflictuelle : `409` explicite, contenu local préservé | **Vérifié côté serveur** | Rien n'est écrasé, y compris à deux postes en même temps. La conservation du contenu **sur le poste** dépend du client de synchronisation, pas encore écrit |
| 10 | Aucun secret dans les journaux, exports ou diagnostics | **Vérifié** | Journal technique, journal de contrôle, base locale et audit de l'API contrôlés par essais. Il n'existe pas encore d'export de diagnostic propre à la liaison |

## Ce qui n'est pas fait ou pas vérifié

**Jamais essayé :**

- un téléphone ou une tablette (Safari iOS, Chrome Android), un vrai réseau Wi-Fi, un certificat d'une autorité publique, la résolution du nom du poste sur le réseau de la régie ;
- l'installation de Lyne Remote comme application et son service worker (le navigateur d'essai les refuse) ;
- l'écran « Télécommandes » manipulé à la souris par un opérateur (l'autotest appelle les mêmes actions, sans la souris) ;
- Windows : jamais compilé. La vérification des signatures n'existe que pour macOS ; ailleurs, la télécommande est fermée plutôt que mal protégée ;
- l'API hors du poste de développement : aucun hébergement, aucun mandataire TLS, aucune mesure de charge.

**Pas encore écrit :**

- le client de synchronisation de Lyne Studio (file hors ligne, clé d'installation dans le Trousseau, inscription du poste) ;
- l'interface Lyne Admin et Lyne Audience ;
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
- Autotest : la vérification « télécommande toujours jumelée après redémarrage » échouait à tort (comparaison d'un nom accentué) ; le produit, lui, conservait bien l'appareil.

## Ce qui a été installé ou créé sur ce poste

- Avec votre accord : les paquets Python de l'API dans `services/api/.venv` (Django, Django REST Framework, psycopg, drf-spectacular, cryptography et leurs dépendances) et trois paquets de types dans `apps/remote`.
- Une base PostgreSQL de développement privée au dépôt (`build/pg/`, sans écoute réseau), **arrêtée** à la fin du travail, et une clé secrète de développement dans `build/`. Rien de cela n'est dans Git.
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
tools/dev-postgres.sh stop
```

## Prochaine étape

1. **Vos essais sur téléphones**, avec un vrai nom de domaine et un certificat public, en suivant le [protocole d'essai](phase-2/essai-telephones.md) ; puis la décision 0001.
2. Votre validation des modèles et des rôles de l'API.
3. Ensuite seulement : le client de synchronisation de Lyne Studio, puis l'interface Lyne Admin.
