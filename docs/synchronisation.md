# Synchronisation de Lyne Studio avec Lyne Admin

Ce document décrit ce que fait le client de synchronisation de Lyne Studio (`apps/studio/src/cloud`), ses règles et ses limites. Le côté serveur est décrit dans le [README de l'API](../services/api/README.md) ; le mode d'emploi pour l'opérateur est dans le [guide de régie](utilisation.md#lyne-admin).

État : écrit et essayé sur le poste de développement, contre la vraie API lancée sur ce même poste. **Jamais essayé contre un serveur hébergé, ni avec la clé dans le Trousseau de session d'un utilisateur** (voir [Limites](#limites-connues)).

## Principes

1. **Le poste reste maître de son direct.** Rien de ce qui vient du serveur ne remplace le service ouvert sans un geste de l'opérateur, et jamais pendant qu'il est à l'antenne.
2. **Rien ne bloque.** Tous les échanges sont asynchrones et bornés par un délai. Serveur lent, absent ou en erreur : la régie continue, et l'état de la liaison le dit.
3. **Publier est un geste de l'opérateur.** Rien ne part tout seul. La réception, elle, est automatique.
4. **Une publication n'est jamais perdue ni doublée.** Elle est figée dans une file de la base locale avec un identifiant stable, y reste jusqu'à la réponse du serveur — redémarrage compris — et le serveur ne l'applique qu'une fois.
5. **Un conflit ne détruit rien.** Le contenu local reste en place, la révision du serveur est gardée à côté, et l'opérateur choisit.
6. **La clé du poste ne quitte pas son magasin protégé.** Le serveur n'en connaît que la partie publique. Le mot de passe du compte qui inscrit le poste n'est ni gardé ni journalisé.
7. **Les médias suivent leur service, sans jamais rien écraser.** Un fichier reçu est vérifié (taille, empreinte, puis lecture réelle) avant d'entrer dans la bibliothèque ; un média publié ne change plus.

## Ce qui est synchronisé

Le **contenu des services** : nom, date, thème, notes, déroulé et diapositives — le document décrit dans [formats/diapositive.md](formats/diapositive.md), sans son état de direct (« en préparation », « en direct », « terminé »), qui reste propre à chaque poste.

Et les **fichiers médias que ce contenu cite** (fonds, images, vidéos, éléments média) : voir [Les médias](#les-médias).

Ne sont **pas** synchronisés : les chants et les traductions bibliques de la bibliothèque, les thèmes personnels (et les médias qu'eux seuls citent), les médias qu'aucun service synchronisé ne cite, les réglages, les télécommandes jumelées. Le paquet [.lyne-show](formats/lyne-show.md) reste le moyen d'emporter un service avec ses thèmes.

Un service garde le même identifiant sur tous les postes : c'est aussi son identifiant sur le serveur.

## Relier un poste

| Étape | Ce qui se passe |
| --- | --- |
| Connexion | Session d'un membre de l'organisation (administrateur ou propriétaire), avec la protection anti-CSRF du serveur. Elle ne sert qu'à l'inscription. |
| Clé | Le poste crée une clé ECDSA P-256 dans son magasin protégé (Trousseau macOS), **non exportable**. |
| Inscription | Le poste envoie sa clé **publique** et son nom. Le serveur répond par l'identifiant du poste. |
| Fin | La session est fermée et ses cookies détruits. Le poste retient : adresse du serveur, organisation, identifiant du poste, étiquette de la clé. |

Seul HTTPS est accepté, sauf vers ce poste même (boucle locale), où rien ne circule sur le réseau. Aucune redirection n'est suivie ; aucune erreur de certificat n'est ignorée.

Sur une plateforme sans magasin de clés protégé écrit pour Lyne (tout sauf macOS aujourd'hui), la synchronisation est indisponible : la clé n'est pas posée en clair sur le disque.

**Délier** oublie le lien, détruit la clé et abandonne la file ; les services restent sur le poste. Le poste doit aussi être révoqué dans Lyne Admin (il ne peut pas se révoquer lui-même).

## États d'un service

| État | Sens | Ce que l'opérateur peut faire |
| --- | --- | --- |
| Sur ce poste seulement | Jamais publié | Publier |
| Publié — révision N | Identique à la révision N du serveur | — |
| Modifié depuis la révision N | Le contenu local a changé | Publier |
| En attente d'envoi | Publication dans la file ; le serveur n'a pas encore répondu | Attendre ; rien n'est perdu |
| Révision N reçue | Le service est **ouvert** : la révision reçue attend | Appliquer (annulable) ; impossible à l'antenne |
| Conflit avec la révision N | Changé ici **et** sur le serveur | Garder ma version, ou prendre celle du serveur |
| Publication refusée | Le serveur a refusé (motif affiché) | Réessayer, ou en prendre acte |

Un service fermé et non modifié suit le serveur de lui-même : son contenu était celui d'une révision que le serveur garde, le remplacer ne perd rien.

Un service supprimé d'un poste n'y revient pas quand le serveur en reçoit une nouvelle révision. Il reste dans Lyne Admin.

### Les deux issues d'un conflit

- **Garder ma version** : elle est publiée comme nouvelle révision *au-dessus* de celle du serveur, qui reste dans l'historique.
- **Prendre celle du serveur** : la version du poste est d'abord enregistrée comme un service à part (« … (ma version du …) »), puis celle du serveur prend sa place.

## Les médias

Un média garde **le même identifiant sur tous les postes** : c'est celui que les services citent. Son contenu, une fois sur le serveur, **ne change plus**, comme une révision publiée.

**À la publication.** Les médias que cite le service sont déposés *avant* lui, pour qu'un poste qui le reçoit trouve ses fichiers :

1. le poste calcule l'empreinte SHA-256 du fichier (hors du fil de l'interface) et l'annonce au serveur ;
2. si le serveur a déjà ce contenu, rien n'est envoyé ; sinon le fichier part en flux vers une adresse temporaire, puis le serveur vérifie sa taille et son empreinte ;
3. le service est publié ensuite. Si la liaison tombe pendant un dépôt, le service attend dans la file : il ne part pas sans son média.

**À la réception.** Après les services, le poste reprend les médias qu'ils citent et qu'il n'a pas dans sa bibliothèque :

1. le fichier arrive en flux dans un dossier de réception, son empreinte calculée au fil de l'eau ;
2. taille ou empreinte différentes de celles annoncées : le fichier est écarté, et la réception retentée plus tard ;
3. il passe ensuite **le même test de décodage réel qu'à l'import**. Réussi : il entre dans la bibliothèque sous son identifiant d'origine, avec la provenance déclarée par le poste qui l'a publié. Échoué : il n'entre pas, et le service le signale comme manquant.

| Situation | Ce qui se passe |
| --- | --- |
| Fichier absent du poste qui publie (disque débranché…) | Rien n'est envoyé pour lui ; le service est publié, les autres postes le voient manquant. Dès que le fichier est de retour, il part de lui-même au cycle suivant, sans nouvelle publication |
| Service modifié sur le poste mais pas republié | Ses nouveaux fichiers ne partent pas : seuls voyagent les médias d'un contenu que l'opérateur a publié |
| Dépôt que le serveur n'a pas gardé (contenu arrivé abîmé, adresse expirée) | Le service est publié ; le dépôt est repris de lui-même : après une minute, puis en doublant jusqu'à une heure |
| Poste à l'antenne | Aucun transfert automatique : ni reprise de dépôt, ni réception, ni contrôle de lecture — la liaison, le disque et le décodeur restent au direct. Les services, légers, continuent d'arriver ; leurs fichiers suivent une fois l'antenne rendue. Une publication faite par l'opérateur à l'antenne envoie ses médias : c'est son geste |
| Fichier remplacé sous la même fiche après une première publication | Le serveur refuse de changer un média publié ; le poste le dit. Pour diffuser le nouveau fichier, l'importer comme un nouveau média |
| Média refusé par le serveur (trop volumineux…) | Signalé à l'opérateur ; le service est publié sans lui |
| Média pas encore sur le serveur | Redemandé plus tard : après une minute, puis en doublant jusqu'à une heure |
| Média illisible sur le poste qui reçoit | Non ajouté ; signalé. Un média publié ne changeant plus, il n'est pas redemandé avant trente jours |
| Vidéo reçue alors que l'écran est en veille | Gardée, intègre, en attente de son contrôle : écran éteint, le système ne livre aucune image. Contrôle fait dès que l'écran est allumé, sans nouvelle réception |
| Place insuffisante sur le disque | Réception reportée, opérateur averti (256 Mo sont gardés libres) |
| Le serveur envoie plus que la taille annoncée | Réception coupée aussitôt, rien n'est gardé : la place libre a été vérifiée pour la taille annoncée, pas au-delà |
| Poste délié, ou service qui ne cite plus le média | Un fichier reçu qui attendait encore son contrôle est supprimé ; un média déjà entré dans la bibliothèque y reste, comme les services |
| Fichier du même nom déjà présent | Jamais écrasé : le fichier reçu prend un autre nom |
| Média déjà dans la bibliothèque mais dont le fichier manque | Laissé tel quel : c'est à l'opérateur de le relier |

Le nom donné par le serveur ne sert qu'à nommer le fichier, après nettoyage : il ne peut ni désigner un autre dossier, ni choisir une extension inattendue.

## Le cycle

Un cycle = **dépôt des médias** des publications en attente, **envoi** de la file, **réception** des changements, puis **reprise des médias** manquants.

- Déclenché par une publication, par « Synchroniser maintenant », au démarrage (s'il y a un lien), puis toutes les 60 secondes.
- Serveur injoignable : nouvel essai après 15 s, puis en doublant jusqu'à 5 minutes.
- **Envoi** : lots de 50 opérations et 3 Mio au plus. Avant de partir, chaque opération est marquée comme envoyée : dès lors, son contenu ne change plus (le serveur l'a peut-être déjà appliquée). Une publication qui n'est jamais partie peut être remplacée par une version plus récente.
- **Réponse par opération** : `applied` (ou `duplicate` d'une opération appliquée) aligne le service ; `conflict` le met en conflit sans toucher au contenu local ; `rejected` l'affiche comme refusé. Les trois retirent l'opération de la file. Sans réponse, elle y reste.
- **Réception** : par curseur, 50 changements à la fois. Une page et son curseur sont enregistrés d'un seul tenant : appliquée en entier, ou pas du tout.
- Poste révoqué (`installation_revoked`) : la synchronisation s'arrête, le poste garde son travail et sa file, et le dit.

## Sur le fil

| Élément | Règle |
| --- | --- |
| Signature | ECDSA P-256 / SHA-256 de : `lyne-sync-v1`, identifiant du poste, méthode, chemin avec sa chaîne de requête, date UTC, aléa, SHA-256 du corps — une ligne chacun |
| En-têtes | `X-Lyne-Installation`, `X-Lyne-Timestamp`, `X-Lyne-Nonce`, `X-Lyne-Signature` ; aucun cookie |
| Idempotence | Chaque opération a son identifiant ; le lot porte un `Idempotency-Key` dérivé des identifiants qu'il contient |
| Empreinte | SHA-256 de la **forme canonique** du service, recalculée et exigée par le serveur |

### Forme canonique JSON

Le serveur recalcule l'empreinte de chaque service envoyé ; elle doit être celle qu'a calculée le poste. Les deux côtés écrivent donc le JSON de la même façon, à l'octet près : clés triées par points de code, aucun espace, UTF-8, entiers en chiffres, autres nombres dans leur plus courte écriture exacte (notation scientifique en dessous de 0,0001 seulement).

`docs/api/canonical-json-vectors.json` contient des cas produits par le client C++ (dont 600 décimaux tirés au hasard) et relus par les essais des deux côtés. Qt écrit par exemple `0.0001` sous la forme `1e-04`, que le serveur réécrit `0.0001` : sans mise en forme propre, une telle valeur aurait fait rejeter la publication.

## Données locales (schémas 3 et 4)

| Table | Contenu |
| --- | --- |
| `sync_link` | Zéro ou une ligne : serveur, organisation, identifiant et nom du poste, étiquette et empreinte de la clé, curseur, état (`active`, `revoked`), dernière synchronisation |
| `sync_services` | Par service : révision de base, empreintes, état, et la révision reçue mais pas encore appliquée |
| `sync_outbox` | File d'envoi : opérations figées, dans l'ordre, avec le nombre d'envois |
| `sync_media` (schéma 4) | Par média : empreinte et date du fichier, état (déposé, reçu, en attente de contrôle, absent du serveur, différent, refusé, illisible), prochain essai |

La clé privée n'y figure pas. Ni mot de passe, ni cookie, ni signature n'y sont écrits.

## Essais

| Essai | Portée |
| --- | --- |
| `tst_canonical_json`, `core.tests.test_canonical` | Forme canonique identique des deux côtés |
| `tst_installation_key` | Clé créée, relue après fermeture, non exportable, dans un **trousseau à part** |
| `tst_sync_store` | Migration d'une base en schéma 2, lien, états, file |
| `tst_cloud_http` | Vraies requêtes HTTP vers un petit serveur local : signature vérifiée avec la clé publique, corps comparé octet pour octet, session d'inscription, refus ; dépôt et reprise d'un fichier en flux, réponse coupée en route |
| `tst_cloud_sync` | Moteur contre un faux serveur : hors ligne, réponse perdue, conflits, service ouvert, à l'antenne, révocation, suppression, retrait du lien ; médias déposés avant le service, reçus, abîmés, illisibles, écran en veille, jamais écrasés |
| `tools/sync-e2e.sh` | Deux postes du vrai moteur, puis la vraie application, contre la **vraie API** (Django, PostgreSQL) sur ce poste ; de vrais fichiers PNG et MP4 y voyagent, et la vraie application fait passer à la vidéo reçue son test de décodage |

## Limites connues

- **Trousseau de session jamais sollicité par les essais.** Le code est le même, mais les essais écrivent dans un trousseau à part pour ne pas toucher au vôtre. La première inscription réelle d'un poste sera aussi le premier essai dans le Trousseau de la session.
- **Application non signée.** Recompilée, Lyne Studio change de signature ; macOS peut alors demander d'autoriser l'accès à la clé du poste. À revoir quand l'application sera signée.
- **Serveur hébergé jamais essayé** : ni certificat public, ni mandataire TLS, ni latence réelle. Les essais passent par `http://127.0.0.1`.
- **Médias** : pas de reprise d'un transfert interrompu (il recommence au début) ; un seul transfert à la fois ; pas de dédoublonnage — le même fichier importé séparément sur deux postes y a deux identifiants, donc deux copies sur le serveur ; les essais portent sur des fichiers de quelques mégaoctets, **aucun gros fichier (plusieurs centaines de Mo) n'a été transféré** ; rien n'est jamais supprimé du serveur.
- **Vidéos reçues** : dans les essais automatiques sans écran, seul leur transport est vérifié ; leur test de décodage après réception l'est par la vraie application, sur une vidéo H.264 de 1,5 Mo.
- **Pas de fusion** : un conflit se règle en choisissant une version entière.
- **Publication manuelle**, service par service. Une seconde publication demandée pendant qu'une première est en vol part automatiquement ensuite — sauf si le poste redémarre entre-temps : le service apparaît alors « modifié », à republier.
- **Un service ne change pas d'organisation** : son identifiant est unique sur le serveur. Pour le publier ailleurs, « Enregistrer sous » en fait une copie.
- **Un poste ne se révoque pas lui-même** : délier est local ; la révocation se fait dans Lyne Admin.
- **Windows** : pas de magasin de clés écrit, donc pas de synchronisation.
