# Lyne Presenter — préparation technique de la Phase 2

**Version :** 1.0  
**Date :** 10 décembre 2026  
**Base :** compte rendu de fin de Phase 1 transmis par le propriétaire du projet et cahier des charges Lyne Presenter v1.0.  
**État du dépôt :** les sources de Lyne Presenter ne sont pas montées dans l’espace de travail de cette session. Ce document prépare l’implémentation; il ne prétend pas que les changements sont déjà réalisés.

## 1. Décisions de conception

1. **Lyne Studio reste l’autorité pour le direct.** Lyne Remote envoie des commandes au poste local; Lyne Admin gère les organisations, utilisateurs, contenus et synchronisation. L’API cloud ne pilote jamais directement une sortie de scène.
2. **Le canal local ne doit pas être dégradé en clair.** Le transport WebSocket existant devient WSS avec vérification TLS complète. Ne pas accepter un certificat invalide, ne pas désactiver la validation et ne pas présenter un message chiffré sur `ws://` comme une connexion sécurisée.
3. **Les jumelages sont conservés dans SQLite sur le poste.** Une session WebSocket est éphémère; l’autorisation d’un appareil demeure après redémarrage jusqu’à révocation.
4. **Une identité cryptographique est créée par appareil jumelé.** La télécommande prouve la possession de sa clé à chaque reconnexion; le serveur ne conserve pas de secret réutilisable en clair.
5. **Les commandes sont limitées par capacités, acquittées après application et idempotentes.** Une coupure ou un délai d’attente ne peut pas être affiché comme une réussite.
6. **L’API Lyne Admin est versionnée, multi-organisation et optimisée pour la synchronisation hors ligne.** Les conflits sont explicites; aucun contenu distant n’écrase silencieusement une version locale.

## 2. Point bloquant à résoudre : WSS depuis une PWA

Un navigateur bloque une connexion WebSocket non sécurisée depuis une page HTTPS. Une PWA ne peut pas demander à JavaScript de contourner la vérification d’un certificat auto-signé ou invalide. Il faut donc valider le transport sur les navigateurs mobiles réellement visés avant de déclarer la liaison locale chiffrée ([MDN : WebSocket](https://developer.mozilla.org/en-US/docs/Web/API/WebSockets_API/Writing_WebSocket_client_applications), [MDN : contenu mixte](https://developer.mozilla.org/en-US/docs/Web/Security/Defenses/Mixed_content)).

### Décision pour le premier jalon

- Garder une interface `LocalTransport` séparée du protocole de commandes.
- Tester WSS avec un certificat reconnu par défaut sur iOS Safari, Android Chrome et les navigateurs desktop visés. Le certificat, le nom d’hôte et la découverte du poste doivent fonctionner sur le LAN, y compris lorsque l’accès Internet est indisponible.
- **Ne pas livrer** un certificat auto-signé avec une consigne « ignorer l’avertissement », ni un retour silencieux à `ws://`.
- Si WSS ne satisfait pas les conditions LAN/hors ligne, conserver exactement le même protocole d’application et basculer vers une autre couche : soit un client natif capable d’épingler la clé du poste, soit un canal WebRTC DataChannel établi par échange de QR/signaux authentifiés. WebRTC chiffre obligatoirement son canal de données avec DTLS, mais le signal d’établissement doit lui-même être authentifié. genui{"citation":{"ref":"turn299798213search0"}}

Le premier livrable est donc une décision écrite après un essai sur téléphones réels. L’essai de Phase 1 dans un navigateur intégré n’établit ni la faisabilité TLS de la PWA ni la compatibilité PWA/service worker.

## 3. Liaison locale sécurisée

### 3.1 Configuration de transport

- WSS avec TLS 1.2 minimum et TLS 1.3 préféré lorsque disponible.
- Vérification stricte de la chaîne de certificats, du nom d’hôte, des dates et des usages du certificat.
- Désactiver les suites faibles; ne jamais écrire les clés privées, codes de jumelage, jetons ou messages de commande dans les journaux.
- Écouter seulement sur les interfaces LAN explicitement activées; accès Internet désactivé par défaut.
- Valider `Origin` contre les origines Lyne autorisées et `Host` contre les noms configurés. Refuser les origines `null`, inconnues ou arbitraires; limiter les tentatives de jumelage et les connexions par adresse source.
- Exiger l’authentification applicative après l’établissement TLS; TLS seul ne prouve pas qu’un téléphone a été approuvé par le régisseur.
- La mise à jour du certificat ne doit jamais provoquer une rétrogradation. Si le certificat n’est plus valable, fermer la connexion et afficher une procédure de récupération.

### 3.2 Jumelage par QR et confirmation opérateur

1. Lyne Studio crée un `PendingPairing` avec identifiant aléatoire, secret aléatoire d’au moins 128 bits, expiration de 120 secondes, compteur d’essais et état `pending`.
2. Le QR contient uniquement l’URL/nom du poste, son identifiant d’installation, l’identifiant du jumelage, le secret à usage unique et la version de protocole. Le secret n’est jamais inclus dans une URL de requête, un référent HTTP ou un journal.
3. Lyne Remote génère localement une paire de clés ECDSA P-256 via WebCrypto avec clé privée non exportable, conserve la clé dans IndexedDB et transmet la clé publique avec sa demande de jumelage.
4. Le poste affiche une demande avec le nom de l’appareil, la plateforme, les permissions demandées et le réseau d’origine. Rien n’est autorisé avant l’action explicite **Approuver**.
5. Le régisseur attribue un rôle/capacités. Studio persiste l’appareil et répond avec son `device_id`, les permissions accordées et la version du protocole.
6. Le secret de jumelage est invalidé immédiatement après usage, expiration ou cinq essais échoués.

Le code court saisi manuellement est une solution de secours : limiter sa durée, le nombre d’essais et le débit; le QR avec secret aléatoire est la voie normale.

### 3.3 Authentification à chaque connexion

- Studio envoie un nonce cryptographiquement aléatoire à usage unique.
- Remote signe le nonce, l’identifiant d’installation, l’identifiant de l’appareil, l’horodatage et l’identifiant de connexion avec sa clé privée.
- Studio vérifie la signature et l’état de révocation, puis ouvre la session avec les permissions actuelles. Il n’émet aucun jeton durable dans la chaîne de requête.
- Rejeter un nonce déjà utilisé, expiré, une signature invalide, un mauvais `installation_id` et toute clé rattachée à un appareil révoqué.
- Conserver les clés privées de l’installation dans le Trousseau macOS ou DPAPI Windows. Pour le navigateur, ne pas utiliser `localStorage`; conserver la clé WebCrypto non exportable dans IndexedDB et protéger l’application par CSP stricte, dépendances minimales et absence de scripts tiers.

### 3.4 Protocole de commandes

Chaque commande contient : `protocol_version`, `command_id` UUID, `idempotency_key`, `sequence`, `command`, `arguments`, `expected_state_revision` et horodatage. Chaque résultat contient `command_id`, `status`, `applied_state_revision`, `result` ou erreur stable.

- Répondre `accepted` uniquement à la mise en file; n’afficher **Réussi** que lorsque l’action a été appliquée par Lyne Studio.
- Une répétition avec la même clé d’idempotence renvoie le résultat d’origine sans rejouer l’action.
- Refuser une séquence ancienne ou répétée et les commandes incompatibles avec `expected_state_revision`.
- Inclure une synchronisation d’état après connexion (`state.snapshot`, `state_revision`) et un flux ordonné des changements suivants.
- Fermer ou invalider la session lorsque l’appareil est révoqué; les commandes en attente de cet appareil sont supprimées.

Exemple de commande :

```json
{
  "type": "command",
  "protocol_version": 1,
  "command_id": "4dd974a1-2499-4f0a-b195-e87c20d2a2ab",
  "idempotency_key": "4dd974a1-2499-4f0a-b195-e87c20d2a2ab",
  "sequence": 42,
  "command": "show.next",
  "arguments": {},
  "expected_state_revision": 183
}
```

## 4. Persistance et révocation des appareils jumelés

### 4.1 Modèle SQLite local

| Table | Champs principaux | Règles |
|---|---|---|
| `paired_devices` | `id`, `installation_id`, `name`, `platform`, `public_key`, `key_fingerprint`, `role`, `scopes_json`, `status`, `paired_at`, `last_seen_at`, `revoked_at`, `auth_epoch` | `id` UUID; clé publique unique par installation; statut `active/revoked`; aucune clé privée distante ni jeton en clair. |
| `pending_pairings` | `id`, `secret_hash`, `requested_name`, `requested_platform`, `requested_public_key`, `created_at`, `expires_at`, `attempt_count`, `status` | Secret haché seulement; supprimer/expurger les jumelages expirés; un seul usage. |
| `remote_sessions` | `id`, `device_id`, `connected_at`, `last_seen_at`, `closed_at`, `close_reason` | Métadonnées de session, sans secret; sessions actives en mémoire et état d’audit local. |
| `control_audit_events` | `id`, `device_id`, `event_type`, `command_id`, `outcome`, `created_at`, `metadata_json` | Append-only; exclure contenu sensible, clés, jetons et payloads non nécessaires. |
| `schema_migrations` | `version`, `applied_at` | Migrations incrémentales, sauvegarde avant migration et reprise après échec. |

Index : `(installation_id, status)`, `(device_id, created_at)`, `pending_pairings(expires_at)`, unicité sur `key_fingerprint` et `command_id` selon la portée. Suppression d’un appareil par révocation logique, avec purge configurable des métadonnées anciennes.

### 4.2 Rôles et capacités

Utiliser des capacités explicites plutôt qu’un rôle qui donne implicitement tout accès :

| Rôle par défaut | Capacités proposées |
|---|---|
| Lecture seule | `show.read`, `state.read`, `outputs.read` |
| Assistant | lecture + `show.navigate`, `output.black`, `output.safety`, selon configuration de l’église |
| Régisseur | capacités de contrôle accordées, hors changements d’administration du poste |

Chaque commande possède une permission requise. Les contrôles Audio, Caméras et Diffusion n’apparaissent que si une permission et un adaptateur compatible sont actifs. L’arrêt d’un direct ou une commande audio majeure peut exiger confirmation sur le poste.

### 4.3 Gestion dans l’interface Studio

Écran **Télécommandes jumelées** : nom, plateforme, rôle, dernier accès, état, permissions et bouton **Révoquer**. Une révocation confirme le nom choisi, met à jour `auth_epoch`, ferme la session et journalise l’événement. Fonctions **Renommer**, **Changer le rôle**, **Révoquer toutes les sessions** et **Effacer les appareils révoqués**.

## 5. Modèle de données Lyne Admin

L’API cloud gère l’organisation et la synchronisation. Les appareils de la télécommande locale sont stockés dans la base du poste; les installations Lyne Studio synchronisées au cloud sont des `StudioInstallations` distinctes.

| Entité | Données principales |
|---|---|
| `User` | identité du compte, e-mail normalisé, état, paramètres régionaux |
| `Organization` | UUID, nom, slug, fuseau horaire, langue, paramètres, statut |
| `Membership` | utilisateur, organisation, rôle, statut, invitations et dates |
| `StudioInstallation` | UUID, organisation, nom du poste, plateforme/version, clé publique d’installation, dernière synchronisation, état de révocation |
| `LibraryAsset` | UUID, organisation, type, nom, MIME, taille, SHA-256, stockage, provenance/licence, créateur, révision |
| `Show` | UUID, organisation, titre, statut, créateur, dernière révision |
| `ShowRevision` | UUID, service, numéro de révision, manifeste JSON, checksum, auteur, date, révision parente |
| `SyncOperation` | identifiant idempotent, installation, ressource, action, base_revision, payload/checksum, résultat |
| `AuditEvent` | organisation, acteur, action, ressource, horodatage, résultat, métadonnées minimales append-only |

Rôles organisation : `owner`, `admin`, `editor`, `operator`, `viewer`. Le contrôle fin découle de permissions nommées. Toute requête est filtrée par organisations accessibles au membre authentifié; un `organization_id` reçu du client n’accorde jamais d’accès.

## 6. Contrat d’API Lyne Admin v1

### 6.1 Principes

- Racine `/api/v1/`; JSON UTF-8; UUID pour les identifiants; dates ISO 8601 UTC.
- REST pour les contenus et droits; pagination par curseur; `ETag`/`If-Match` pour les modifications concurrentes.
- `Idempotency-Key` obligatoire pour création de révision, opération de synchronisation et finalisation d’upload.
- Erreurs au format `application/problem+json` avec `type`, `title`, `status`, `detail`, `instance` et `code` stable. Un conflit de révision renvoie `409` avec l’identifiant et la version actuelle.
- TLS obligatoire; cookies `Secure`, `HttpOnly`, `SameSite` et protection CSRF pour une session web; CORS limité aux origines Lyne Admin connues. L’authentification fédérée n’est pas imposée avant le choix du fournisseur d’identité.
- Aucun endpoint cloud ne renvoie une commande live à exécuter sans intervention locale.

### 6.2 Endpoints proposés

| Méthode et chemin | Usage | Permission minimale |
|---|---|---|
| `GET /me` | Profil, organisations et capacités courantes | utilisateur connecté |
| `GET, POST /organizations` | Lister/créer une organisation | utilisateur connecté / compte autorisé |
| `GET, PATCH /organizations/{org_id}` | Lire/modifier les paramètres | `org.settings.read/write` |
| `GET, POST /organizations/{org_id}/members` | Liste et invitation de membres | `members.read/invite` |
| `PATCH, DELETE /organizations/{org_id}/members/{member_id}` | Rôle, suspension, retrait | `members.manage` |
| `GET, POST /organizations/{org_id}/shows` | Liste paginée et création de services | `shows.read/write` |
| `GET /organizations/{org_id}/shows/{show_id}` | Manifeste et révision courante | `shows.read` |
| `POST /organizations/{org_id}/shows/{show_id}/revisions` | Publier une nouvelle révision | `shows.write` |
| `GET /organizations/{org_id}/assets` | Bibliothèque paginée | `assets.read` |
| `POST /organizations/{org_id}/assets/uploads` | Créer une intention et URL temporaire de téléversement | `assets.write` |
| `POST /organizations/{org_id}/assets/{asset_id}/complete` | Vérifier checksum et finaliser | `assets.write` |
| `GET /organizations/{org_id}/sync/changes?cursor=` | Obtenir les changements depuis un curseur | installation inscrite |
| `POST /organizations/{org_id}/sync/operations` | Envoyer un lot d’opérations idempotentes | installation inscrite |
| `GET /organizations/{org_id}/installations` | Voir les postes Studio connus | `devices.read` |
| `DELETE /organizations/{org_id}/installations/{id}` | Révoquer une installation cloud | `devices.revoke` |
| `GET /organizations/{org_id}/audit?cursor=` | Journal d’audit paginé | `audit.read` |

Les contrôles live (`show.next`, `output.black`, etc.) restent exclusivement sur l’API locale sécurisée de Lyne Studio.

### 6.3 Concurrence et synchronisation

- Une révision publiée est immuable; modifier un service crée une nouvelle révision rattachée à sa révision parente.
- Le client envoie `If-Match: <etag>` et `base_revision`. Si la base n’est plus courante, répondre `409 revision_conflict`; conserver les deux branches ou proposer une résolution explicite.
- Les opérations hors ligne sont mises en file localement et rejouées avec une clé d’idempotence stable. Le serveur peut répondre `applied`, `duplicate`, `conflict` ou `rejected`; le client conserve l’état local en cas de conflit.
- Les médias sont envoyés par URL temporaire signée, contrôlés par taille/type/checksum, puis liés à l’organisation. Un export `.lyne-show` ne contient ni secret ni clé d’API.

Exemple de conflit :

```json
{
  "type": "https://api.lyne.example/problems/revision-conflict",
  "title": "La révision du service a changé",
  "status": 409,
  "code": "revision_conflict",
  "current_revision": 12,
  "submitted_base_revision": 10,
  "detail": "Conservez vos changements locaux puis choisissez comment les fusionner."
}
```

## 7. Ordre d’implémentation

### Étape 2.1 — décision et preuve transport

- Tester WSS avec chaîne de confiance réelle sur iOS Safari et Android Chrome.
- Tester découverte du poste, réseau sans Internet, adresse qui change, DNS/nom local, expiration et renouvellement du certificat.
- Décider : WSS/PWA viable ou transport alternatif; documenter les limites avant tout changement de protocole.

### Étape 2.2 — jumelage persistant local

- Ajouter migration SQLite, modèles `PendingPairing` et `PairedDevice`, écran de liste/révocation et audit.
- Implémenter le challenge signé, les permissions par capacités, les limites d’essais et l’expiration.
- Conserver la compatibilité avec le protocole de commandes Phase 1 via versionnement explicite; rejeter les clients incompatibles avec message clair.

### Étape 2.3 — commandes fiables et durcissement

- Ajouter séquence/idempotence, synchronisation d’état, fermeture après révocation, validation Origin/Host, limites de débit et diagnostics.
- Contrôler que l’interface Remote n’annonce jamais une commande réussie avant confirmation du poste.

### Étape 2.4 — API de Lyne Admin

- Créer les schémas Django/PostgreSQL, les permissions par organisation, l’API v1, les révisions immuables, le curseur de synchronisation et les uploads signés.
- Livrer d’abord API et documentation OpenAPI; l’interface d’administration viendra après validation des modèles et des parcours de rôle.

## 8. Critères d’acceptation du jalon

1. Aucune commande de contrôle ne transite en clair; aucun certificat invalide n’est accepté.
2. La PWA se connecte sur les navigateurs mobiles ciblés dans le parcours documenté. Le service fonctionne ou affiche clairement son mode indisponible lorsque la condition TLS n’est pas satisfaite.
3. Un appareil doit être approuvé sur Studio avant d’obtenir une session; le jumelage expire et résiste aux tentatives répétées.
4. Les appareils restent présents après fermeture/redémarrage de Studio; une révocation bloque immédiatement une nouvelle commande et ferme la session active.
5. Les permissions sont contrôlées côté serveur, même si la télécommande modifie son interface.
6. Les commandes dupliquées ne sont appliquées qu’une fois; toutes les commandes donnent un état confirmé, refusé, échoué ou expiré.
7. Le mode hors ligne ne bloque jamais l’affichage du service ni la navigation locale dans le déroulé.
8. Deux utilisateurs de deux organisations ne peuvent ni lire ni modifier les données de l’autre, y compris par changement manuel d’UUID.
9. Une synchronisation conflictuelle produit un `409` explicite et préserve le contenu local.
10. Les secrets, mots de passe, signatures, QR d’appairage et clés privées n’apparaissent pas dans les journaux, exports ou rapports de diagnostic.

## 9. Points à décider avant le serveur complet

- Domaine/certificats et mécanisme réaliste de découverte TLS sur un LAN isolé.
- Identité cloud : authentification Django locale ou fournisseur OIDC; le choix n’affecte pas le protocole de commande local.
- Limite de stockage cloud, durée de conservation de l’audit et règles de suppression d’organisation.
- Rôles et liste exacte de commandes attribuables à Assistant et Régisseur.
- Références de matériel pilote Phase 2; elles restent indépendantes du modèle d’API général.

## Références techniques

- MDN, [WebSocket et sécurité des connexions](https://developer.mozilla.org/en-US/docs/Web/API/WebSockets_API/Writing_WebSocket_client_applications).
- MDN, [Contenu mixte](https://developer.mozilla.org/en-US/docs/Web/Security/Defenses/Mixed_content).
- MDN, [WebRTC DataChannel et chiffrement DTLS](https://developer.mozilla.org/en-US/docs/Web/API/WebRTC_API/Using_data_channels).
- IETF, [RFC 9449 — OAuth 2.0 DPoP](https://datatracker.ietf.org/doc/html/rfc9449), référence utile pour le principe d’attacher les autorisations à une clé et réduire le rejeu de jetons.
- Django 5.2, [Sécurité](https://docs.djangoproject.com/en/5.2/topics/security/) et [authentification](https://docs.djangoproject.com/en/5.2/topics/auth/).
