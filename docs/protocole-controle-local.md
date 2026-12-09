# Protocole de contrôle local — version 0

Protocole parlé par le serveur de contrôle de Lyne Studio (`LocalControlServer`). Il servira de base à Lyne Remote. Version 0 : susceptible de changer avant la Phase 1.

## Transport

- WebSocket non chiffré, messages texte JSON (UTF-8), 16 Kio au plus par message.
- Port par défaut : `48620`.
- Le serveur ne démarre pas tout seul : l'opérateur le lance depuis l'onglet **Contrôle**.
- Par défaut il n'écoute que sur `127.0.0.1`. L'ouverture au réseau local est un choix explicite de l'opérateur.
- 16 connexions simultanées au plus.
- Une connexion venant d'une page web n'est acceptée que si son en-tête `Origin` désigne ce poste (`localhost`, `127.0.0.1` ou une adresse IPv4 du poste).

## Jumelage

À la connexion, le serveur envoie :

```json
{ "type": "hello", "protocol": "lyne-control", "version": 0, "station": "nom-du-poste", "pairingRequired": true }
```

Le client se jumelle avec le code à six chiffres affiché dans Lyne Studio :

```json
{ "type": "pair", "code": "414461", "name": "Tablette régie" }
```

Réponse en cas de succès :

```json
{ "type": "paired", "sessionId": "…", "token": "…", "state": { } }
```

Règles :

- le code est valable 120 secondes et ne sert qu'une fois ;
- 5 échecs sur une même connexion la ferment ;
- 10 échecs cumulés suspendent le jumelage 60 secondes (`pairing_locked`) ;
- le jeton permet de se reconnecter sans nouveau code tant que la session n'est pas révoquée :

```json
{ "type": "auth", "token": "…" }
```

```json
{ "type": "authenticated", "sessionId": "…", "state": { } }
```

Les jetons ne vivent qu'en mémoire : arrêter le serveur ou quitter Lyne Studio les révoque tous. L'opérateur peut révoquer une session ou toutes depuis l'interface ; le client reçoit `{ "type": "revoked" }` puis la connexion est fermée.

## Commandes

Aucune commande n'est acceptée avant jumelage.

```json
{ "type": "command", "id": "42", "name": "slide.next", "args": { } }
```

Succès — l'état renvoyé est l'état réel après exécution :

```json
{ "type": "result", "id": "42", "ok": true, "state": { } }
```

Refus — rien n'a été modifié :

```json
{ "type": "result", "id": "42", "ok": false, "error": { "code": "at_end", "message": "dernière diapositive déjà affichée" } }
```

| Commande | Arguments | Refus possibles |
| --- | --- | --- |
| `state.get` | — | — |
| `slide.next` | — | `at_end` |
| `slide.previous` | — | `at_start` |
| `slide.goto` | `index` (entier, à partir de 0) | `bad_arguments`, `out_of_range` |
| `output.black` | `on` (booléen, facultatif : absent = bascule) | — |
| `output.safety` | `on` (facultatif) | — |
| `output.clearText` | `on` (facultatif) | — |
| `output.clearAll` | — | — |

Autres codes d'erreur : `not_paired`, `unknown_command`, `unknown_type`, `bad_message`, `pairing_failed`, `pairing_locked`, `already_paired`, `auth_failed`.

`{ "type": "ping" }` reçoit `{ "type": "pong" }`, même sans jumelage.

## Diffusion d'état

À chaque changement du direct, quelle qu'en soit l'origine (interface, clavier, autre télécommande), chaque client jumelé reçoit :

```json
{ "type": "state", "state": { } }
```

Contenu de `state` :

| Champ | Type | Sens |
| --- | --- | --- |
| `slideIndex`, `slideCount` | entiers | Position dans les diapositives |
| `slideTitle`, `slideBody`, `nextTitle` | chaînes | Texte en direct et titre suivant |
| `hasNext`, `hasPrevious` | booléens | Navigation possible |
| `contentMode` | `slide`, `pattern` ou `video` | Nature du contenu affiché |
| `black`, `safety`, `textCleared` | booléens | Sécurités d'affichage actives |

Une télécommande ne doit afficher une commande comme réussie qu'à réception d'un `result` avec `ok: true` ; en cas de coupure, elle affiche l'état déconnecté et se resynchronise par `auth` à la reconnexion.

## Ce qui manque avant un usage réel (Phase 1)

- QR code de jumelage et **confirmation sur le poste de régie** exigée par le cahier des charges.
- Rôles et limitation des commandes par rôle.
- Chiffrement sur le réseau local : aujourd'hui tout circule en clair, jeton compris. À réserver à un réseau de régie de confiance tant que ce point n'est pas traité.
- Persistance et expiration des sessions, journal d'audit exportable.
- Commandes média, caméra, audio et diffusion.
