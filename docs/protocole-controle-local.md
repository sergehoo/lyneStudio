# Protocole de contrôle local

**Version 1** — celle de la Phase 1. La version 0 de la Phase 0 (sans confirmation sur le poste, sans rôles) n'est plus acceptée.

Lyne Studio expose sur le poste de régie un serveur de contrôle qui permet à une télécommande ([Lyne Remote](../apps/remote/README.md) ou tout client compatible) de suivre et de piloter le direct. Il ne dépend d'aucun service cloud et n'est jamais sur le chemin de la projection : s'il tombe, la régie continue.

| Service | Transport | Port par défaut | Rôle |
| --- | --- | --- | --- |
| Contrôle | WebSocket, messages JSON (texte, UTF-8) | 48620 | Jumelage, commandes, état du direct |
| Page Lyne Remote | HTTP, fichiers statiques | 48621 (port de contrôle + 1) | Remet la PWA au téléphone ; ne reçoit aucune commande |

Les deux démarrent et s'arrêtent ensemble, depuis la fenêtre **Télécommande** de Lyne Studio. Par défaut ils n'écoutent que sur le poste (`127.0.0.1`) ; l'ouverture au réseau local est un choix explicite de l'opérateur.

## Sécurité

- **Jumelage en deux temps.** L'appareil donne le code à six chiffres affiché par le poste (valable 120 s, à usage unique). Le bon code ne suffit pas : la demande apparaît sur le poste, et l'opérateur l'**accepte en attribuant un rôle**, ou la refuse. Sans réponse en 60 s, la demande expire. L'opérateur peut désactiver cette confirmation ; le code seul donne alors le rôle Régisseur, et l'interface le signale.
- **Rôles** — chaque commande est filtrée par le rôle de la session :

  | Rôle | Identifiant | Commandes permises |
  | --- | --- | --- |
  | Régisseur | `operator` | Toutes |
  | Assistant | `assistant` | `state.get`, `slide.next`, `slide.previous` |
  | Lecture seule | `viewer` | `state.get` |

- **Jeton de session** (256 bits aléatoires) remis au jumelage, gardé en mémoire par le poste et lié au rôle. Il permet de se reconnecter sans nouveau code tant que le serveur tourne. Arrêter le serveur ou quitter Lyne Studio révoque tous les jetons.
- **Révocation** d'un appareil ou de tous, à tout moment, depuis le poste ; les sessions actives y sont listées avec leur rôle et leur adresse.
- **Essais répétés** : cinq échecs de jumelage ferment la connexion ; dix échecs cumulés suspendent le jumelage 60 s et annulent le code courant.
- **Origine web** : une page de navigateur n'est acceptée que si elle est servie par le poste lui-même (ou par `localhost`). Une page d'un autre site ouverte sur le réseau ne peut pas piloter la régie.
- **Limites** : 16 connexions simultanées, messages de 16 Kio au plus.
- **Journal** : jumelages, refus, commandes exécutées et refusées sont journalisés avec le nom de l'appareil. Ni code ni jeton n'y figurent.

**Limite connue : la liaison n'est pas chiffrée** (ni TLS ni WSS). Sur le réseau local, quiconque écoute le trafic peut lire l'état du direct et capter un jeton. À réserver à un réseau de régie de confiance, jamais à un Wi-Fi ouvert au public.

## QR code de jumelage

Le poste affiche un QR code qui contient l'adresse de la page avec le code dans le **fragment** :

```
http://192.168.1.20:48621/#c=123456
```

Le fragment n'est pas envoyé au serveur HTTP : le code ne transite que par la liaison de contrôle. La page le lit, le retire de l'adresse et envoie la demande de jumelage ; la confirmation sur le poste reste nécessaire. Le QR code est calculé par Lyne Studio (ISO/IEC 18004, niveau de correction M), sans service extérieur.

La page apprend le port du serveur de contrôle par `GET /config.json` :

```json
{ "app": "lyne-remote", "protocol": "lyne-control", "version": 1, "wsPort": 48620, "station": "Régie" }
```

## Déroulement d'une session

```
télécommande                               poste de régie
    │  ── connexion WebSocket ──────────────►  │
    │  ◄── hello ────────────────────────────  │
    │  ── pair { code, name } ──────────────►  │
    │  ◄── pairing_pending ──────────────────  │  la demande s'affiche ; l'opérateur choisit un rôle
    │  ◄── paired { token, role, state } ────  │
    │  ── command { id, name, args } ───────►  │
    │  ◄── result { id, ok, state | error } ─  │
    │  ◄── state (à chaque changement) ──────  │
```

Reconnexion : après `hello`, envoyer `auth { token }` au lieu de `pair`.

## Messages du poste

| `type` | Champs | Quand |
| --- | --- | --- |
| `hello` | `protocol` (`lyne-control`), `version`, `station`, `pairingRequired`, `approvalRequired` | À la connexion |
| `pairing_pending` | — | Bon code reçu, confirmation de l'opérateur attendue |
| `paired` | `sessionId`, `token`, `role`, `state` | Jumelage accepté |
| `authenticated` | `sessionId`, `role`, `state` | Jeton reconnu |
| `state` | `state` | L'état publié a changé (commande d'une autre télécommande, action sur le poste) |
| `result` | `id`, `ok`, puis `state` si `ok` est vrai, sinon `error` | Réponse à une commande |
| `error` | `error` : `{ code, message }` | Refus hors commande (jumelage, jeton, message invalide) |
| `revoked` | — | L'opérateur a retiré cette session ; la connexion est fermée |
| `pong` | — | Réponse à `ping` |

Un client ne doit tenir une commande pour réussie **que** sur un `result` dont `ok` vaut `true`. Absence de réponse, coupure ou `ok` faux valent échec.

## Messages de la télécommande

| `type` | Champs | Effet |
| --- | --- | --- |
| `pair` | `code`, `name` (40 caractères au plus) | Demande de jumelage |
| `auth` | `token` | Reprise d'une session |
| `command` | `id`, `name`, `args` (facultatif) | Commande |
| `ping` | — | Vérifie que la liaison vit |

## Commandes

| `name` | `args` | Effet | Refus possibles |
| --- | --- | --- | --- |
| `state.get` | — | Renvoie l'état | — |
| `service.start` | — | Met la première diapositive à l'antenne | `no_service`, `empty_rundown` |
| `slide.next` | — | Diapositive suivante | `no_service`, `at_end` |
| `slide.previous` | — | Diapositive précédente | `no_service`, `at_start` |
| `slide.goto` | `item` (index), `slide` (index, 0 par défaut) | Va à une diapositive précise | `no_service`, `bad_arguments`, `out_of_range` |
| `output.black` | `on` (booléen ; absent : bascule) | Écran noir | `no_service` |
| `output.safety` | `on` | Diapositive de sécurité | `no_service` |
| `output.clearText` | `on` | Efface le calque texte | `no_service` |
| `output.clearMedia` | `on` | Efface le média | `no_service` |
| `output.clearAll` | — | Efface texte et média, lève noir et sécurité ; le déroulé et la position ne changent pas | `no_service` |
| `media.play` | — | Lecture du média à l'antenne | `no_media` |
| `media.pause` | — | Pause | `no_media` |
| `media.stop` | — | Arrêt | `no_media` |

En mode répétition, les commandes agissent comme sur le poste : les diapositives défilent sans atteindre la sortie publique.

## Codes d'erreur

| Code | Sens |
| --- | --- |
| `bad_message`, `unknown_type` | Message illisible ou de type inconnu |
| `not_paired` | Commande reçue d'une connexion non jumelée (ou en attente de confirmation) |
| `forbidden` | Commande interdite au rôle de la session |
| `unknown_command`, `bad_arguments`, `out_of_range` | Commande inconnue ou mal formée |
| `no_service`, `empty_rundown`, `at_start`, `at_end`, `no_media` | La commande est comprise mais ne peut pas s'appliquer |
| `pairing_failed` | Code incorrect ou expiré |
| `pairing_locked` | Jumelage suspendu après trop d'échecs |
| `pairing_refused`, `pairing_expired` | L'opérateur a refusé, ou n'a pas répondu ; la connexion est fermée |
| `already_paired` | La connexion est déjà jumelée |
| `auth_failed` | Jeton inconnu ou révoqué |

`message` est un texte en français destiné à l'opérateur ; un programme se fie à `code`.

## État publié (`state`)

```json
{
  "serviceOpen": true,
  "serviceName": "Culte du 20 décembre",
  "serviceStatus": "live",
  "onAir": true,
  "rehearsal": false,
  "itemIndex": 3,
  "slideIndex": 1,
  "itemTitle": "Chant d'exemple",
  "slideLabel": "Refrain",
  "slideText": "Première ligne\nDeuxième ligne",
  "nextLabel": "Couplet 2",
  "hasNext": true,
  "hasPrevious": true,
  "black": false,
  "safety": false,
  "textCleared": false,
  "mediaCleared": false,
  "rundown": [ { "title": "Accueil", "kind": "section", "slideCount": 0, "hidden": false } ],
  "media": { "loaded": false, "state": "stopped", "name": "" }
}
```

`itemIndex` et `slideIndex` valent -1 quand rien n'est à l'antenne. `media.state` vaut `playing`, `paused` ou `stopped`. L'état n'est rediffusé que s'il a réellement changé.

## Serveur HTTP de la page

Volontairement minimal : requêtes `GET` et `HEAD`, fichiers d'un seul dossier (la PWA compilée, livrée dans l'application), plus `/config.json`. Tout chemin qui sortirait du dossier (`..`, lien symbolique, fichier caché) répond 404. Une requête par connexion, en-têtes limités à 8 Kio, `Cache-Control: no-cache`, politique de sécurité de contenu qui n'autorise que les fichiers de la page et la liaison de contrôle. Si la PWA n'est pas présente dans l'installation, le serveur de contrôle fonctionne quand même et l'interface l'indique.

## Vérifications

- `tst_control_server` (19 cas) : jumelage, confirmation, refus, expiration, rôles, reprise par jeton, révocation, verrouillage, origines, messages mal formés.
- `tst_remote_http` (9 cas) : fichiers servis, chemins refusés, méthodes, couplage avec le serveur de contrôle.
- `apps/remote` : 26 essais du client, et un essai de bout en bout du client réel contre le serveur réel.
- Autotest de Lyne Studio : jumelage confirmé sur le poste, rôles, commandes média, coupure, page servie, QR code affiché.

Non vérifié : aucun téléphone ni tablette réels, aucun réseau Wi-Fi réel (tous les essais passent par la boucle locale du poste).

## Évolutions prévues

Chiffrement de la liaison locale, persistance des appareils jumelés entre deux lancements, commandes audiovisuelles (Phase 2), rôles définis par l'organisation (Lyne Admin, Phase 2).
