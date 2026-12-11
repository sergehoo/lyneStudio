# Protocole de contrôle local

**Version 2** — étapes 2.1 à 2.3 de la Phase 2. Les versions 0 et 1 ne sont plus acceptées : un client qui les parle reçoit un refus explicite (`unsupported_version`).

Lyne Studio expose sur le poste de régie un serveur de contrôle qui permet à une télécommande ([Lyne Remote](../apps/remote/README.md) ou tout client compatible) de suivre et de piloter le direct. Il ne dépend d'aucun service cloud et n'est jamais sur le chemin de la projection : s'il tombe, la régie continue. Lyne Studio reste l'autorité pour le direct ; l'API cloud ne pilote aucune sortie.

| Service | Port par défaut | Rôle |
| --- | --- | --- |
| Contrôle (WebSocket, messages JSON en UTF-8) | 48620 | Jumelage, authentification, commandes, état |
| Page Lyne Remote (fichiers statiques) | 48621 (port de contrôle + 1) | Remet la page au téléphone ; ne reçoit aucune commande |

## Transport

Le protocole de commandes est indépendant du transport ([décision 0001](decisions/0001-transport-liaison-locale.md)).

| Mode | Écoute | Liaison | Usage |
| --- | --- | --- | --- |
| Ce poste | `127.0.0.1` | `ws://` et `http://` | Navigateur du poste et essais. Rien ne circule sur le réseau |
| Réseau local | Interfaces du réseau | **`wss://` et `https://` uniquement** | Téléphones et tablettes |

Le mode réseau exige l'identité TLS du poste : un certificat émis par une autorité reconnue pour le nom DNS du poste, fourni par l'organisation.

- TLS 1.2 au minimum, 1.3 quand il est disponible ; suites à confidentialité persistante et chiffrement authentifié.
- Refusés au chargement : certificat auto-signé ou auto-émis, expiré, pas encore valable, nom non couvert, clé chiffrée par mot de passe ou d'un autre type que celle du certificat.
- Avant d'accepter quiconque, le poste se connecte à lui-même avec la vérification complète d'un client. En cas d'échec, le réseau local reste fermé.
- **Il n'existe aucun repli en clair** : sans identité valide, le mode réseau est indisponible et l'interface en donne la raison.
- L'en-tête `Origin` doit être celui de la page servie par le poste (une origine `null` ou inconnue est refusée ; un client qui n'est pas un navigateur n'envoie pas d'origine et devra de toute façon prouver sa clé). L'en-tête `Host` doit désigner le poste sous son nom attendu.
- Limites : 32 connexions, 8 par adresse, 60 nouvelles connexions par minute et par adresse, messages de 16 Kio.

TLS protège le canal ; il ne dit pas que le téléphone a été approuvé. L'authentification applicative ci-dessous est toujours exigée.

## Identité d'un appareil

Chaque télécommande crée sa propre paire de clés **ECDSA P-256**. Dans Lyne Remote, la clé privée est non exportable (WebCrypto) et rangée dans IndexedDB ; rien de sensible ne va dans `localStorage`. Le poste ne reçoit et ne conserve que la clé **publique**.

| Donnée | Format |
| --- | --- |
| Clé publique | Point non compressé X9.63 (65 octets), en base64url |
| Signature | ECDSA avec SHA-256, `r ‖ s` sur 64 octets (IEEE P1363, format WebCrypto), en base64url |
| Message signé | Texte UTF-8, lignes séparées par `\n` |

Il n'existe **aucun jeton** : ni remis au jumelage, ni gardé par le poste, ni placé dans une adresse.

## Déroulement

```
télécommande                                   poste de régie
    │  ── connexion ───────────────────────────►  │
    │  ◄── hello { nonce, connection_id, … } ───  │
    │                                             │
    │  première fois :                            │
    │  ── pair.request { secret | code, clé publique, signature } ─►
    │  ◄── pair.pending ────────────────────────  │  la demande s'affiche ; l'opérateur approuve
    │  ◄── pair.approved { device_id, role, scopes }
    │                                             │
    │  ensuite, à chaque connexion :              │
    │  ── auth { device_id, timestamp, signature } ─►
    │  ◄── auth.ok { role, scopes } ────────────  │
    │                                             │
    │  ◄── state.snapshot { state_revision, state }
    │  ── command { command_id, sequence, … } ──► │
    │  ◄── command.result { status: accepted } ─  │  mise en file
    │  ◄── state.changed { state_revision, state }│
    │  ◄── command.result { status: applied } ──  │  appliquée
```

## Salut

À la connexion, le poste envoie :

```json
{
  "type": "hello",
  "protocol": "lyne-control",
  "protocol_version": 2,
  "installation_id": "3cb9ba3f-54eb-4a4d-9d97-8451d28a62a0",
  "station": "Régie",
  "connection_id": "7d2f…",
  "nonce": "base64url de 32 octets aléatoires",
  "server_time": "2026-12-11T09:30:00.000Z",
  "secure": true
}
```

`nonce` est un défi à usage unique, propre à cette connexion et valable 60 s. Un client d'une autre version de protocole doit s'arrêter et le dire à son utilisateur.

## Jumelage

Le poste propose en permanence un jumelage, renouvelé toutes les 120 s et après chaque usage :

- un **secret** aléatoire de 128 bits, porté par le QR code — la voie normale ;
- un **code court** de six chiffres, à saisir — la voie de secours.

Le QR code contient l'adresse de la page et, dans son **fragment**, la version, l'identifiant d'installation, l'identifiant du jumelage et le secret :

```
https://regie.mon-eglise.org:48621/#v=2&i=<installation>&p=<jumelage>&s=<secret>
```

Le fragment n'est envoyé ni au serveur HTTP ni dans un référent. La page le lit puis le retire de l'adresse. Le poste ne garde du secret et du code que leur empreinte.

Demande :

```json
{
  "type": "pair.request",
  "pairing_id": "<jumelage>",
  "secret": "<secret>",
  "name": "Téléphone de Marc",
  "platform": "iPhone",
  "public_key": "<clé publique>",
  "signature": "<signature>"
}
```

Par la voie de secours, `code` remplace `pairing_id` et `secret`. La signature prouve que l'appareil détient la clé privée ; elle porte sur :

```
lyne-pair-v2
<installation_id>
<connection_id>
<nonce>
<public_key>
```

Règles :

- le secret ou le code ne sert qu'**une fois** : dès qu'il est reconnu, ce jumelage est consommé et un autre est proposé ;
- **cinq** essais refusés verrouillent le jumelage en cours, qui est remplacé ;
- dix demandes par adresse en cinq minutes, pas une de plus (`rate_limited`) ;
- le bon secret ne donne aucun droit : le poste répond `pair.pending` et affiche la demande (nom, type d'appareil, adresse). **Rien n'est permis avant que l'opérateur approuve**, en choisissant un rôle. Sans réponse en 60 s, la demande expire ;
- une clé déjà jumelée reçoit `already_registered` avec son `device_id` ; une clé dont l'accès a été retiré reçoit `key_revoked` et doit être remplacée.

## Authentification à chaque connexion

```json
{ "type": "auth", "device_id": "<appareil>", "timestamp": "2026-12-11T09:30:01.120Z", "signature": "<signature>" }
```

La signature porte sur :

```
lyne-auth-v2
<installation_id>
<device_id>
<connection_id>
<nonce>
<timestamp>
```

Le poste refuse et ferme la connexion si le défi a déjà servi ou a plus de 60 s (`nonce_expired`), si l'appareil est inconnu, d'une autre installation ou si la signature est invalide (`auth_failed`), si l'accès a été retiré (`device_revoked`), ou si l'horloge de l'appareil s'écarte de plus de dix minutes (`clock_skew`). Dix échecs par adresse en cinq minutes suspendent les essais (`rate_limited`). Une signature valable pour une connexion ne vaut rien sur une autre : le rejeu est sans effet.

## Rôles et capacités

Chaque commande exige une capacité. Un rôle n'est qu'un jeu de capacités par défaut ; l'opérateur peut les accorder ou les retirer une à une, avec effet immédiat sur la session ouverte (`session.updated`).

| Capacité | Permet | Lecture seule | Assistant | Régisseur |
| --- | --- | --- | --- | --- |
| `state.read` | Recevoir l'état du direct | oui | oui | oui |
| `show.read` | Voir le déroulé et le texte des diapositives | oui | oui | oui |
| `outputs.read` | Voir l'état des sorties et du média | oui | oui | oui |
| `show.navigate` | `show.next`, `show.previous` | | oui | oui |
| `output.black` | `output.black` | | oui | oui |
| `output.safety` | `output.safety` | | oui | oui |
| `show.jump` | `show.start`, `show.goto` | | | oui |
| `output.clear` | `output.clear_text`, `output.clear_media`, `output.clear_announcements`, `output.clear_all` | | | oui |
| `media.control` | `media.play`, `media.pause`, `media.stop` | | | oui |

Aucune capacité ne touche à l'administration du poste (écrans, certificat, appareils jumelés). Le contrôle est fait par le poste, quoi qu'affiche la télécommande. Sans `show.read` ou `outputs.read`, les champs correspondants ne sont pas envoyés.

## Commandes

```json
{
  "type": "command",
  "protocol_version": 2,
  "command_id": "4dd974a1-2499-4f0a-b195-e87c20d2a2ab",
  "idempotency_key": "4dd974a1-2499-4f0a-b195-e87c20d2a2ab",
  "sequence": 42,
  "command": "show.next",
  "arguments": {},
  "expected_state_revision": 183,
  "age_ms": 0
}
```

| Champ | Règle |
| --- | --- |
| `command_id` | Identifiant de la commande ; consigné au journal de contrôle |
| `idempotency_key` | Une répétition avec la même clé reçoit le résultat d'origine (`duplicate: true`) **sans rejouer l'action**, y compris après une reconnexion |
| `sequence` | Entier strictement croissant dans la session ; une séquence ancienne ou répétée est refusée (`stale_sequence`) |
| `expected_state_revision` | Facultatif. Si l'état du poste n'est plus à cette révision, la commande est refusée (`state_conflict`) : on n'agit pas sur une vue périmée |
| `age_ms` | Âge de la commande, mesuré sur l'horloge de l'appareil. Au-delà de 5 s, elle n'est pas appliquée (`expired`) |

Résultats (`command.result`) :

| `status` | Sens | Champs |
| --- | --- | --- |
| `accepted` | Reçue et mise en file. **Ce n'est pas un succès** | — |
| `applied` | Appliquée par Lyne Studio | `applied_state_revision` |
| `rejected` | Refusée : capacité, séquence, état changé, fin de déroulé… | `error`, `current_state_revision` |
| `failed` | Erreur du poste ; rien n'a été appliqué | `error` |
| `expired` | Trop ancienne ; rien n'a été appliqué | `error` |

Un client n'affiche « réussi » que sur `applied`. Sans réponse, le sort de la commande est **inconnu** et doit être présenté ainsi ; le client peut la représenter avec la même clé d'idempotence. Une commande encore en file quand la liaison tombe ou quand l'accès est retiré n'est pas appliquée.

| `command` | `arguments` | Effet | Refus possibles |
| --- | --- | --- | --- |
| `state.get` | — | Renvoie l'état dans `result` | — |
| `show.start` | — | Met la première diapositive à l'antenne | `no_service`, `empty_rundown` |
| `show.next` | — | Diapositive suivante | `no_service`, `at_end` |
| `show.previous` | — | Diapositive précédente | `no_service`, `at_start` |
| `show.goto` | `item`, `slide` (0 par défaut) | Va à une diapositive précise | `no_service`, `bad_arguments`, `out_of_range` |
| `output.black` | `on` (absent : bascule) | Écran noir | `no_service` |
| `output.safety` | `on` | Diapositive de sécurité | `no_service` |
| `output.clear_text` | `on` | Efface le calque texte | `no_service` |
| `output.clear_media` | `on` | Efface le média | `no_service` |
| `output.clear_announcements` | — | Retire le calque des annonces ; le programme revient tel qu'il était | `no_service` |
| `output.clear_all` | — | Efface texte, média et annonces, lève noir et sécurité | `no_service` |
| `media.play`, `media.pause`, `media.stop` | — | Lecture du média à l'antenne | `no_media` |

Les commandes d'audio, de caméras et de diffusion n'existent pas encore ; elles n'apparaîtront que lorsqu'un adaptateur compatible et une capacité seront actifs.

## État

Après l'ouverture de session, le poste envoie `state.snapshot`, puis `state.changed` à chaque changement de l'état publié. `state_revision` est strictement croissante : un client ignore toute révision plus ancienne que celle qu'il affiche.

```json
{
  "type": "state.changed",
  "state_revision": 184,
  "state": {
    "service_open": true,
    "service_name": "Culte du 20 décembre",
    "service_status": "live",
    "on_air": true,
    "program_state": "live",
    "room": "showing",
    "room_screen": "Projecteur",
    "stream": "unlinked",
    "rehearsal": false,
    "item_index": 3,
    "slide_index": 1,
    "has_next": true,
    "has_previous": true,
    "item_title": "Chant d'exemple",
    "slide_label": "Refrain",
    "slide_text": "Première ligne\nDeuxième ligne",
    "next_label": "Couplet 2",
    "rundown": [ { "title": "Accueil", "kind": "section", "slide_count": 0, "hidden": false } ],
    "black": false,
    "safety": false,
    "text_cleared": false,
    "media_cleared": false,
    "announcements": false,
    "media": { "loaded": false, "state": "stopped", "name": "" }
  }
}
```

`item_index` et `slide_index` valent -1 quand rien n'est au programme. Les changements de sélection de l'opérateur ne créent pas de révision.

**Au programme n'est pas en direct.** `on_air` dit seulement qu'une diapositive a été envoyée au programme. C'est `program_state` qui dit si la salle la voit :

| `program_state` | Sens |
| --- | --- |
| `none` | Rien au programme |
| `rehearsal` | Répétition : les sorties publiques ne bougent pas |
| `program` | Au programme, mais la sortie de l'Assemblée ne l'affiche pas (voir `room`) |
| `live` | Au programme **et** affiché : le moteur du poste a confirmé l'image sur l'écran demandé |

`announcements` dit si le calque des annonces passe par-dessus le programme (il est réservé, comme `black`, `safety` et les effacements, aux appareils qui ont la capacité `outputs.read`).

`room` vaut `closed`, `opening` (sortie demandée, image pas encore confirmée), `showing` ou `lost` (écran déconnecté) ; `room_screen` nomme l'écran. `stream` est l'état de la diffusion en ligne lu auprès de l'encodeur (`unlinked`, `failed`, `unknown`, `idle`, `live`), sans rapport avec la projection. `room`, `room_screen` et `stream` ne sont envoyés qu'aux appareils qui ont la capacité `outputs.read`. Un client n'écrit « en direct » que sur `program_state: "live"` ; si le champ est absent ou inconnu, il s'en tient à « au programme ».

## Autres messages

| Message | Sens |
| --- | --- |
| `session.updated { role, scopes }` | L'opérateur a changé les capacités de cet appareil |
| `revoked` | L'accès de cet appareil vient d'être retiré ; la connexion est fermée et la clé ne vaut plus rien |
| `error { error: { code, message } }` | Refus hors commande |
| `ping` → `pong` | Vérifie que la liaison vit |

Codes d'erreur hors commande : `pairing_failed`, `rate_limited`, `invalid_key`, `already_registered`, `key_revoked`, `pairing_refused`, `pairing_expired`, `already_paired`, `auth_failed`, `device_revoked`, `nonce_expired`, `clock_skew`, `unsupported_version`, `bad_message`, `unknown_type`. `message` est un texte en français pour l'utilisateur ; un programme se fie à `code`.

## Persistance et journal

Base locale du poste, schéma version 2 :

| Table | Contenu |
| --- | --- |
| `paired_devices` | Appareils : nom, type, clé publique et son empreinte, rôle, capacités, état `active` ou `revoked`, dates, `auth_epoch` |
| `pending_pairings` | Jumelages proposés : **empreintes** du secret et du code, échéance, nombre d'essais, état |
| `remote_sessions` | Métadonnées des sessions (ouverture, fermeture, motif) |
| `control_audit_events` | Journal en **ajout seul** (modification et suppression refusées par la base) |
| `schema_migrations` | Versions de schéma appliquées |

Un appareil reste autorisé après la fermeture de Lyne Studio, jusqu'à sa révocation. Révoquer met fin à la session en cours, retire ses commandes de la file et empêche toute nouvelle authentification. Aucun secret, code, défi, signature ni argument de commande n'est écrit dans la base, dans le journal technique ou dans le journal de contrôle : des essais automatiques le vérifient sur le disque.

## Serveur HTTP de la page

Volontairement minimal : requêtes `GET` et `HEAD`, fichiers d'un seul dossier (la page compilée, livrée dans l'application), plus `/config.json` :

```json
{ "app": "lyne-remote", "protocol": "lyne-control", "protocol_version": 2, "ws_port": 48620, "secure": true,
  "installation_id": "3cb9ba3f-…", "station": "Régie" }
```

Tout chemin qui sortirait du dossier répond 404 ; un en-tête `Host` inattendu répond 421. Une requête par connexion, en-têtes limités à 8 Kio, `Cache-Control: no-cache`, `Strict-Transport-Security` en mode réseau, politique de contenu qui n'autorise que les fichiers de la page et le serveur de contrôle du poste.

## Vérifications

| Suite | Cas | Objet |
| --- | --- | --- |
| `tst_control_server` | 30 | Jumelage, preuve de clé, approbation, verrouillage, signature du défi, rejeu, révocation, capacités, idempotence, séquence, révision, expiration, origines et noms, liaison chiffrée sans repli, absence de secret |
| `tst_remote_devices` | 12 | Schéma 2, montée de version, appareils, sessions, journal en ajout seul |
| `tst_tls_identity` | 9 | Identité TLS, refus, poignées de main réelles |
| `tst_ecdsa` | 5 | Vecteurs de la RFC 6979, altérations, clés mal formées |
| `tst_remote_http` | 12 | Page, HTTPS, `Host`, politique de contenu |
| `apps/remote` | 33 + 2 | Client de la télécommande ; deux parcours de bout en bout contre le vrai serveur, dont un en WSS |

**Non vérifié : aucun téléphone réel, aucun certificat d'une autorité publique, aucun réseau Wi-Fi réel.** Voir la [décision 0001](decisions/0001-transport-liaison-locale.md) et le [protocole d'essai](phase-2/essai-telephones.md).
